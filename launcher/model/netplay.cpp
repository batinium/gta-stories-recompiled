// See netplay.h.
#include "netplay.h"

#include "net/protocol.h"
#include "util/clock.h"
#include "util/crc32.h"
#include "util/env.h"
#include "util/https.h"

#include <chrono>
#include <cstdlib>
#include <mutex>
#include <sstream>
#include <thread>

namespace launcher::netplay
{
    std::string addressList(const std::vector<sa_net::Address> &at)
    {
        std::string t;
        for (const sa_net::Address &a : at)
            t += (t.empty() ? "" : ",") + sa_net::addressText(a);
        return t;
    }

    std::vector<std::pair<std::string, std::string>> startEnv(const Start &s)
    {
        std::vector<std::pair<std::string, std::string>> e;
        if (s.host)
        {
            e.push_back({"SA_NET_HOST", std::to_string(sa_net::kDefaultPort)});
            e.push_back({"SA_NET_PLAYERS", std::to_string(std::clamp(s.players, 2, int(sa_net::kMaxPlayers)))});
        }
        else
            e.push_back({"SA_NET_JOIN", s.at.empty() ? "meet" : addressList(s.at)});
        if (!s.code.empty())
            e.push_back({"SA_NET_CODE", s.code});
        e.push_back({"SA_NET_WAIT", "1"});
        if (s.freeRoam)
            e.push_back({"SA_NET_FREEROAM", "1"});
        if (s.withoutMods)
            e.push_back({"SA_MODS", "0"});
        return e;
    }

    void dropInherited()
    {
        const auto drop = [](const char *name) {
#ifdef _WIN32
            _putenv_s(name, ""); // (an empty value removes it)
#else
            unsetenv(name);
#endif
        };
        if (sa_env::isSet("SA_NET_WAIT")) // only a start from the Multiplayer page has it: its "without mods" goes too
            drop("SA_MODS");
        for (const char *name : {"SA_NET_HOST", "SA_NET_JOIN", "SA_NET_PLAYERS", "SA_NET_CODE", "SA_NET_WAIT", "SA_NET_FREEROAM"})
            drop(name);
    }

    std::vector<sa_net::Address> inviteAddresses()
    {
        std::vector<sa_net::Address> at;
        for (const sa_net::Network &n : sa_net::ownNetworks())
            if (at.size() < sa_net::kInviteAddresses)
                at.push_back({n.ip, sa_net::kDefaultPort});
        return at;
    }

    uint32_t versionNumber(const std::string &version) { return sa_util::crc32(reinterpret_cast<const uint8_t *>(version.data()), version.size()); }

    Search lookForGames(const std::string &version)
    {
        constexpr double kWantedMs = 2000.0, kHintMs = 10000.0, kHintEveryMs = 3000.0;
        struct Shared
        {
            std::mutex mutex;
            Search found;
            double wanted = 0;
            bool runs = false;
        };
        static Shared &s = *new Shared; // the thread may outlive main() by a moment
        std::lock_guard<std::mutex> lock(s.mutex);
        s.wanted = sa_clock::nowMsF();
        if (s.runs)
            return s.found;
        s.runs = true, s.found = {};
        std::thread([number = versionNumber(version)] {
            sa_net::Finder finder(number);
            finder.start();
            const double begin = sa_clock::nowMsF();
            double heard = begin, nextHint = 0;
            for (;;)
            {
                const double now = sa_clock::nowMsF();
                if (!finder.looking()) // no network when the page was opened
                    finder.start();
                finder.poll(now);
                if (!finder.games().empty())
                    heard = now;
                sa_net::Reach hint = sa_net::Reach::Asking;
                const bool silent = now - heard > kHintMs, look = silent && now >= nextHint;
                if (look)
                {
                    const sa_net::Online online = sa_net::ownOnline();
                    hint = online == sa_net::Online::No           ? sa_net::Reach::NoNetwork
                           : online == sa_net::Online::MobileOnly ? sa_net::Reach::MobileOnly
                           : sa_net::localNetworkRefused()        ? sa_net::Reach::NoPermission
                                                                  : sa_net::Reach::Silence;
                    nextHint = now + kHintEveryMs;
                }
                {
                    std::lock_guard<std::mutex> l(s.mutex);
                    if (now - s.wanted > kWantedMs)
                    {
                        s.runs = false;
                        return;
                    }
                    s.found.games = finder.games(), s.found.seconds = (now - begin) / 1000.0;
                    if (look || !silent)
                        s.found.hint = hint;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
            }
        }).detach();
        return s.found;
    }

    Server askServer(bool again)
    {
        constexpr double kEveryMs = 60000.0;
        struct Shared
        {
            std::mutex mutex;
            Server said = Server::Asking;
            double next = 0;
            bool runs = false;
        };
        static Shared &s = *new Shared; // the thread may outlive main() by a moment
        std::lock_guard<std::mutex> lock(s.mutex);
        const double now = sa_clock::nowMsF();
        if (s.runs || (!again && s.next > 0 && now < s.next))
            return s.said;
        if (again)
            s.said = Server::Asking; // (the one a minute later asks quietly: what was said stays until it is known better)
        s.runs = true, s.next = now + kEveryMs;
        std::thread([] {
            sa_https::Request r;
            r.url = sa_net::meetAddress() + "/";
            r.userAgent = "GTASARecompiled-meeting";
            r.timeoutSeconds = 6, r.maxBytes = 1024, r.maxRedirects = 0;
            r.allowLoopbackHttp = r.url.rfind("http://127.0.0.1:", 0) == 0;
            std::string scheme, host, port, path;
            if (sa_https::splitUrl(r.url, r.allowLoopbackHttp, scheme, host, port, path))
                r.allowHosts = {host};
            const sa_https::Response answer = sa_https::perform(r);
            const bool ok = answer.error == sa_https::Error::None && answer.status == 200 && answer.body.rfind("meeting point: ok", 0) == 0;
            std::lock_guard<std::mutex> l(s.mutex);
            s.said = ok ? Server::Ready : Server::Silent, s.runs = false;
        }).detach();
        return s.said;
    }

    std::string shortAddress(const sa_net::Address &a)
    {
        const std::string t = sa_net::addressText(a);
        return a.port == sa_net::kDefaultPort ? t.substr(0, t.find(':')) : t;
    }

    std::string shortText(const sa_net::Invite &i)
    {
        std::string t;
        for (const sa_net::Address &a : i.at)
            t += (t.empty() ? "" : " or ") + shortAddress(a);
        return t + (i.code.empty() ? "" : " " + i.code);
    }

    std::string codeAlone(const std::string &text)
    {
        const std::string code = sa_net::cleanCode(text);
        for (char c : text)
            if (!std::isalnum(static_cast<unsigned char>(c)) && !std::isspace(static_cast<unsigned char>(c)) && c != '-')
                return {};
        return code.size() == sa_net::kOpenCodeLetters && !sa_net::meetAddress().empty() ? code : std::string();
    }

    bool understand(const std::string &text, sa_net::Invite &out)
    {
        if (!sa_net::parseInvite(text, out))
            return false;
        if (!out.code.empty())
            return true;
        // typed without the word "code": what is left behind the last address, when it is one word or two halves and nothing else
        std::istringstream words(text.substr(0, 2000));
        std::vector<std::string> behind;
        for (std::string w; words >> w;)
        {
            sa_net::Invite one;
            if (sa_net::parseInvite(w, one))
                behind.clear();
            else
                behind.push_back(w);
        }
        std::string code;
        for (const std::string &w : behind)
            code += w;
        for (char c : code)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-')
                return true; // a sentence, not a code
        code = sa_net::cleanCode(code);
        if ((behind.size() == 1 && code.size() >= 4) || (behind.size() == 2 && code.size() == 8))
            out.code = code;
        return true;
    }
}
