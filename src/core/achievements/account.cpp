// [sa] See core/achievements/account.h and docs/ACHIEVEMENTS.md "Sign-in".
#include "core/achievements/account.h"

#include "rc_api_request.h"
#include "rc_api_user.h"
#include "rc_error.h"

#include "util/file_io.h"
#include "util/kv.h"
#include "util/str.h"

#include <algorithm>
#include <cstring>
#include <system_error>

namespace core::ach
{
    namespace fs = std::filesystem;
    namespace
    {
        void zeroC(const char *s) // wipes a C string the request / response buffers own (they are heap memory, writable)
        {
            if (s)
                std::memset(const_cast<char *>(s), 0, std::strlen(s));
        }
    }

    const char *accountStateName(State s)
    {
        static const char *const kNames[] = {"off", "signed-out", "signing-in", "signed-in", "offline", "locked", "unsupported", "sign-in-again"};
        const size_t i = static_cast<size_t>(s);
        return i < sizeof kNames / sizeof kNames[0] ? kNames[i] : kNames[0];
    }

    Account::Account(Options options) : opt_(std::move(options))
    {
        store_ = std::make_unique<TokenStore>(opt_.dir, opt_.store);
        readSettings();
        hasToken_ = store_->exists();
    }

    Account::~Account()
    {
        {
            std::lock_guard<std::mutex> lk(mutex_);
            ++generation_; // an answer that arrives later finds nothing to do
            signingIn_ = false;
        }
        if (opt_.server)
            opt_.server->cancelPending();
    }

    bool Account::readEnabled(const fs::path &dir)
    {
        std::string text;
        if (!sa_util::readFile(dir / "settings.ini", text))
            return false;
        for (const std::string &line : sa_util::splitParts(text, '\n'))
        {
            std::string k, v;
            if (sa_util::splitLine(line, k, v) && k == "enabled")
                return sa_util::truthy(v);
        }
        return false;
    }

    void Account::readSettings()
    {
        std::string text;
        bool en = false, ref = false;
        std::string user;
        if (sa_util::readFile(opt_.dir / "settings.ini", text))
        {
            for (const std::string &line : sa_util::splitParts(text, '\n'))
            {
                std::string k, v;
                if (!sa_util::splitLine(line, k, v))
                    continue;
                if (k == "enabled")
                    en = sa_util::truthy(v);
                else if (k == "refused")
                    ref = sa_util::truthy(v);
                else if (k == "user" && v.size() < 64 && std::none_of(v.begin(), v.end(), [](unsigned char c) { return c < 0x20; }))
                    user = v;
            }
        }
        std::lock_guard<std::mutex> lk(mutex_);
        enabled_ = en;
        refused_ = ref;
        user_ = user;
    }

    void Account::writeSettings()
    {
        std::string text = "# RetroAchievements: shared by the launcher and the game (no secret in this file)\n";
        {
            std::lock_guard<std::mutex> lk(mutex_);
            text += std::string("enabled=") + (enabled_ ? "1" : "0") + "\n";
            text += std::string("refused=") + (refused_ ? "1" : "0") + "\n";
            if (!user_.empty())
                text += "user=" + user_ + "\n";
        }
        std::error_code ec;
        fs::create_directories(opt_.dir, ec);
        sa_util::writeFileAtomic(opt_.dir / "settings.ini", text);
    }

    void Account::refresh()
    {
        readSettings();
        const bool has = store_->exists();
        std::lock_guard<std::mutex> lk(mutex_);
        hasToken_ = has;
        if (!has)
            refused_ = false;
        changed_ = true;
    }

    bool Account::enabled() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return enabled_ || forced_;
    }

    void Account::setForced(bool on)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        forced_ = on;
    }

    void Account::setEnabled(bool on)
    {
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (enabled_ == on)
                return;
            enabled_ = on;
            if (!on)
            {
                ++generation_;
                signingIn_ = false;
            }
            changed_ = true;
        }
        if (!on && opt_.server)
            opt_.server->cancelPending();
        writeSettings();
    }

    bool Account::hasServer() const { return opt_.server || ownServer_; }

    HttpServer &Account::server()
    {
        if (opt_.server)
            return *opt_.server;
        std::lock_guard<std::mutex> lk(mutex_);
        if (!ownServer_)
        {
            HttpServer::Options o;
            o.userAgent = opt_.userAgent;
            o.testOrigin = opt_.testOrigin;
            o.badgeCache = opt_.dir / "badges";
            ownServer_ = std::make_unique<HttpServer>(std::move(o));
        }
        return *ownServer_;
    }

    bool Account::signIn(const std::string &user, std::string &password)
    {
        struct WipeOnExit
        {
            std::string &p;
            ~WipeOnExit() { sa_https::wipe(p); }
        } wipeGuard{password};
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (!(enabled_ || forced_) || signingIn_ || user.empty() || user.size() > 64 || password.empty() || password.size() > 256)
                return false; // off: NOTHING is sent
            signingIn_ = true;
            failure_ = Failure::None;
        }
        rc_api_login_request_t params;
        std::memset(&params, 0, sizeof(params));
        params.username = user.c_str();
        params.password = password.c_str();
        rc_api_host_t host;
        std::memset(&host, 0, sizeof(host));
        host.host = opt_.testOrigin.empty() ? nullptr : opt_.testOrigin.c_str();
        host.media_host = host.host;
        rc_api_request_t req;
        const int rc = rc_api_init_login_request_hosted(&req, &params, &host);
        if (rc != RC_OK)
        {
            std::lock_guard<std::mutex> lk(mutex_);
            signingIn_ = false;
            failure_ = Failure::ServerTrouble;
            changed_ = true;
            return false;
        }
        Request r;
        r.url = req.url ? req.url : "";
        r.postData = req.post_data ? req.post_data : "";
        r.contentType = req.content_type ? req.content_type : "";
        zeroC(req.post_data);
        rc_api_destroy_request(&req);
        sa_https::wipe(password); // the request body is all that holds it now
        uint64_t gen;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            gen = generation_;
        }
        HttpServer &srv = server();
        srv.call(r, [this, gen](const Response &resp) {
            {
                std::lock_guard<std::mutex> lk(mutex_);
                if (gen != generation_) // signed out, or switched off, meanwhile: this answer is not wanted
                    return;
            }
            finishSignIn(resp.httpStatus, resp.body);
        });
        sa_https::wipe(r.postData);
        return true;
    }

    void Account::finishSignIn(int status, const std::string &bodyIn)
    {
        std::string body = bodyIn; // the answer holds the token: this copy is wiped below (the caller's is the server's)
        Failure f = classifyAnswer(status, body, false);
        Credentials creds;
        uint32_t score = 0;
        if (f == Failure::None)
        {
            rc_api_server_response_t sr;
            std::memset(&sr, 0, sizeof(sr));
            sr.body = body.c_str();
            sr.body_length = body.size();
            sr.http_status_code = status;
            rc_api_login_response_t lr;
            const int rc = rc_api_process_login_server_response(&lr, &sr);
            if (rc == RC_OK && lr.response.succeeded && lr.api_token && lr.api_token[0] && ((lr.display_name && lr.display_name[0]) || (lr.username && lr.username[0])))
            {
                creds.user = lr.display_name && lr.display_name[0] ? lr.display_name : lr.username;
                creds.token = lr.api_token;
                score = lr.score_softcore;
            }
            else if (rc == RC_INVALID_CREDENTIALS)
                f = Failure::WrongCredentials;
            else if (rc == RC_ACCESS_DENIED)
                f = Failure::AccountRefused;
            else
                f = Failure::ServerTrouble;
            zeroC(lr.api_token);
            rc_api_destroy_login_response(&lr);
        }
        sa_https::wipe(body);
        if (f == Failure::None && !store_->save(creds))
            f = Failure::CannotKeep; // never kept in a weaker place than the store's own
        wipeCredentials(creds);
        {
            std::lock_guard<std::mutex> lk(mutex_);
            signingIn_ = false;
            failure_ = f;
            changed_ = true;
            if (f == Failure::None)
            {
                refused_ = false;
                hasToken_ = true;
                points_ = score;
            }
        }
        if (f == Failure::None)
        {
            Credentials c;
            if (store_->load(c))
            {
                std::lock_guard<std::mutex> lk(mutex_);
                user_ = c.user;
                wipeCredentials(c);
            }
            writeSettings();
        }
    }

    bool Account::cancelSignIn()
    {
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (!signingIn_)
                return false;
            ++generation_; // the answer of this sign-in finds nothing to do (and a token it held is never kept)
            signingIn_ = false;
            failure_ = Failure::None;
            changed_ = true;
        }
        if (opt_.server)
            opt_.server->cancelPending();
        else if (ownServer_)
            ownServer_->cancelPending();
        return true;
    }

    void Account::signOut()
    {
        store_->erase();
        {
            std::lock_guard<std::mutex> lk(mutex_);
            ++generation_;
            signingIn_ = false;
            hasToken_ = false;
            refused_ = false;
            user_.clear();
            failure_ = Failure::None;
            points_ = 0;
            changed_ = true;
        }
        if (opt_.server)
            opt_.server->cancelPending();
        else if (ownServer_)
            ownServer_->cancelPending();
        writeSettings();
    }

    bool Account::loadToken(Credentials &out) const { return store_->load(out); }

    void Account::markTokenRefused()
    {
        {
            std::lock_guard<std::mutex> lk(mutex_);
            if (refused_)
                return;
            refused_ = true;
            failure_ = Failure::TokenRefused;
            changed_ = true;
        }
        writeSettings();
    }

    void Account::setScore(uint32_t points)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        points_ = points;
    }

    bool Account::poll()
    {
        if (opt_.server)
            opt_.server->poll();
        else if (ownServer_)
            ownServer_->poll();
        std::lock_guard<std::mutex> lk(mutex_);
        const bool c = changed_;
        changed_ = false;
        return c;
    }

    Info Account::info() const
    {
        Info i;
        std::lock_guard<std::mutex> lk(mutex_);
        i.enabled = enabled_ || forced_;
        i.user = user_;
        i.failure = failure_;
        i.message = failureMessage(failure_);
        i.points = points_;
        i.storeKind = storeKindName(store_->kind());
        if (!(enabled_ || forced_))
            i.state = State::Off;
        else if (signingIn_)
            i.state = State::SigningIn;
        else if (refused_)
            i.state = State::SignInAgain;
        else
            i.state = hasToken_ ? State::SignedIn : State::SignedOut;
        return i;
    }
}
