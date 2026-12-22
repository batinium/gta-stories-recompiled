// [sa] See reach.h.
#include "net/reach.h"

#include "net/protocol.h"
#include "util/clock.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <random>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifndef TR_NOOP // the two lists of texts (tools/i18n.py, tools/i18n_game.py) read this file
#define TR_NOOP(text) text
#endif

namespace sa_net
{
    namespace
    {
#if defined(__APPLE__)
        constexpr bool kApple = true;
#else
        constexpr bool kApple = false;
#endif
        bool onLink(const Network &n, uint32_t ip) { return !n.vpn && n.mask && ((n.ip ^ ip) & n.mask) == 0; }

        std::vector<uint8_t> question(Type t, uint32_t nonce, uint32_t gameVersion)
        {
            Message m;
            m.type = t, m.nonce = nonce, m.gameVersion = gameVersion;
            return encodeMessage(m);
        }
    }

    ReachResult judgeReach(const std::vector<Asked> &all, const std::vector<Network> &own, bool online, bool apple, bool haveCode)
    {
        ReachResult r;
        bool noGame = false, notAllowed = false, refused = false, nobody = true, elsewhere = false, farAway = false, noVpn = false;
        bool otherVpn = false; // one whose addresses look like a home network's
        const Asked *best = nullptr;
        for (const Network &n : own)
            r.vpnHere |= n.vpn, otherVpn |= n.vpn && !vpnRange(n.ip);
        for (const Asked &a : all)
        {
            // the one a guest can join counts, then the quickest
            const auto rank = [](const Asked &x) { return static_cast<int>(x.heard) * 100000 + std::max(0, x.ms); };
            if (a.heard >= Reach::Yes && a.heard <= Reach::OtherVersion && (!best || rank(a) < rank(*best)))
                best = &a;
            noGame |= a.heard == Reach::NoGame;
            notAllowed |= !a.sent && a.first == Trouble::NotAllowed;
            const bool home = std::any_of(own.begin(), own.end(), [&](const Network &n) { return onLink(n, a.at.ip); });
            refused |= apple && home && !a.sent && a.first == Trouble::NoWay;
            r.home |= home;
            if (home)
                nobody = nobody && a.nobody;
            else if (vpnRange(a.at.ip))
                r.vpn = true, noVpn |= !r.vpnHere;
            else if (privateRange(a.at.ip) && !otherVpn)
                elsewhere = true;
            else
                farAway = true; // the internet, this device itself, or who knows
        }
        if (best)
        {
            r.what = best->heard == Reach::NeedsCode && haveCode ? Reach::Yes : best->heard, r.ms = best->ms;
            return r;
        }
        const bool throughVpn = r.vpn && !noVpn;
        r.what = noGame                                  ? Reach::NoGame
                 : refused                               ? Reach::NoPermission
                 : notAllowed                            ? Reach::NotAllowed
                 : farAway                               ? Reach::Silence
                 : own.empty()                           ? online ? Reach::MobileOnly : Reach::NoNetwork
                 : r.home && nobody && !throughVpn       ? Reach::NoDevice
                 : r.home || throughVpn                  ? Reach::Silence
                 : elsewhere                             ? Reach::OtherNetwork
                 : noVpn                                 ? Reach::NoVpn
                                                         : Reach::Silence;
        return r;
    }

    ReachResult askReach(const std::vector<Address> &to, uint32_t gameVersion, bool haveCode, const std::atomic<bool> &stop)
    {
        constexpr double kAskEveryMs = 500.0, kMoreMs = 700.0; // kMoreMs: after the first answer, for a better time than the first one's
        const uint32_t nonce = std::random_device{}();
        const std::vector<uint8_t> look = question(Type::Look, nonce, 0), hello = question(Type::Hello, nonce, gameVersion);
        std::vector<Asked> all;
        std::vector<std::unique_ptr<Udp>> lines;
        for (const Address &a : to)
        {
            all.push_back({a});
            lines.push_back(std::make_unique<Udp>());
        }
        const double begin = sa_clock::nowMsF();
        double next = begin, asked = begin, until = begin + kReachMs;
        for (int round = 0; !stop && sa_clock::nowMsF() < until;)
        {
            if (const double now = sa_clock::nowMsF(); now >= next)
            {
                next = now + kAskEveryMs, asked = now;
                for (size_t i = 0; i < all.size(); ++i)
                {
                    Asked &a = all[i];
                    std::string why;
                    if (a.heard == Reach::NoGame) // it may start any moment, but the answer stands for this check
                        continue;
                    Trouble t = Trouble::None;
                    if (!lines[i]->isOpen() && !lines[i]->connect(a.at, why))
                        t = lines[i]->takeTrouble();
                    else
                    {
                        (void)lines[i]->takeTrouble();
                        lines[i]->send(a.at, look, now);
                        t = lines[i]->takeTrouble();
                        a.sent |= t == Trouble::None;
                        if (round % 2 == 0)
                            lines[i]->send(a.at, hello, now); // only this one is answered by a host of another protocol
                    }
                    if (t == Trouble::Closed) // of the question before
                        a.heard = a.heard == Reach::Asking ? Reach::NoGame : a.heard;
                    if (round == 0)
                        a.first = t;
                    else if (t == Trouble::HostDown || t == Trouble::NoWay)
                        a.nobody = true;
                }
                ++round;
            }
            size_t closed = 0;
            for (size_t i = 0; i < all.size(); ++i)
            {
                Asked &a = all[i];
                uint8_t buf[kMaxBytes];
                Address from;
                for (int n; (n = lines[i]->receive(buf, sizeof buf, from)) >= 0;)
                {
                    Message m;
                    const Decoded d = decodeMessage(buf, static_cast<size_t>(n), m);
                    if (d == Decoded::Bad || m.nonce != nonce)
                        continue;
                    Reach heard = Reach::Asking;
                    if (m.type == Type::Refuse && (d == Decoded::OtherProtocol || m.reason == Reason::OtherProtocol || m.reason == Reason::OtherGame))
                        heard = Reach::OtherVersion;
                    else if (d == Decoded::Ok && m.type == Type::Here)
                        heard = m.gameVersion != gameVersion ? Reach::OtherVersion : m.players >= m.maxPlayers ? Reach::Full : m.code ? Reach::NeedsCode : Reach::Yes;
                    if (heard == Reach::Asking)
                        continue;
                    a.heard = heard;
                    if (m.type == Type::Here)
                        if (const int ms = std::max(1, static_cast<int>(sa_clock::nowMsF() - asked + 0.5)); a.ms < 0 || ms < a.ms)
                            a.ms = ms;
                    until = std::min(until, sa_clock::nowMsF() + kMoreMs);
                }
                if (lines[i]->takeTrouble() == Trouble::Closed && a.heard == Reach::Asking)
                    a.heard = Reach::NoGame;
                closed += a.heard == Reach::NoGame;
            }
            if (closed == all.size())
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return judgeReach(all, ownNetworks(), localAddress() != 0, kApple, haveCode);
    }

    void ReachCheck::start(const std::vector<Address> &to, uint32_t gameVersion, bool haveCode)
    {
        stop();
        m_stop = false, m_running = m_started = true;
        m_thread = std::thread([this, to, gameVersion, haveCode] {
            const ReachResult r = askReach(to, gameVersion, haveCode, m_stop);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_result = r;
            }
            m_running = false;
        });
    }
    void ReachCheck::stop()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join(); // within milliseconds
        m_running = m_started = false;
        m_result = {};
    }
    ReachResult ReachCheck::result() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_running ? ReachResult{} : m_result;
    }

    const char *reachLine(Reach what)
    {
        static const char *const kLine[] = {
            "", // Asking
            TR_NOOP("Reached, {0} ms. You can join."),
            TR_NOOP("Reached, but the game asks for a join code. Ask your friend for the whole invite."),
            TR_NOOP("Reached, but the game is full."),
            TR_NOOP("Reached, but your friend has another version. You both need the same one."),
            TR_NOOP("Your friend's device answers, but no game is open to others there."),
            TR_NOOP("Something on this device stops the game from sending, such as a firewall or a security app."),
            TR_NOOP("This device does not let the game use the local network."),
            TR_NOOP("This device has no network."),
            TR_NOOP("This device only has mobile data. Join your friend's Wi-Fi, or use the same VPN."),
            TR_NOOP("Your friend's address is in a VPN such as Tailscale, and none is on here."),
            TR_NOOP("No device has your friend's address in this network now."),
            TR_NOOP("You seem to be in another network than your friend."),
            TR_NOOP("No answer from your friend's game."),
        };
        static_assert(sizeof kLine / sizeof *kLine == static_cast<size_t>(Reach::Silence) + 1, "one line per Reach");
        return kLine[static_cast<size_t>(what <= Reach::Silence ? what : Reach::Silence)];
    }

    std::vector<const char *> reachTips(const ReachResult &r)
    {
        static const char *const kInGame = TR_NOOP("Is your friend in the game now, past the loading screen? On a phone it has to stay in front.");
        static const char *const kAllowed = TR_NOOP("Your friend's Windows, Mac or iPhone asks once whether to allow the game. It needs a yes.");
        static const char *const kSameWifi = TR_NOOP("Are you both in the same Wi-Fi? Guest Wi-Fi often keeps devices apart.");
        static const char *const kVpnBoth = TR_NOOP("Tailscale or another VPN has to be on for both.");
        static const char *const kVpnHere = TR_NOOP("The VPN on this device can be in the way. Switch it off and try again.");
        static const char *const kNewInvite = TR_NOOP("Addresses change. Ask your friend for a new invite.");
        static const char *const kSettings = TR_NOOP("Settings > Privacy & Security > Local Network: switch this app on.");
        switch (r.what)
        {
        case Reach::NoGame: return {kInGame};
        case Reach::NoPermission: return {kSettings};
        case Reach::NoVpn: return {kVpnBoth};
        case Reach::NoDevice: return {kNewInvite, kSameWifi};
        case Reach::OtherNetwork: return {kSameWifi, kVpnBoth};
        case Reach::Silence:
            if (r.vpn && !r.home)
                return {kInGame, kAllowed, kVpnBoth};
            if (r.home && r.vpnHere)
                return {kInGame, kAllowed, kSameWifi, kVpnHere};
            return {kInGame, kAllowed, kSameWifi};
        default: return {};
        }
    }

    Online ownOnline() { return !ownNetworks().empty() ? Online::Yes : localAddress() ? Online::MobileOnly : Online::No; }

    bool localNetworkRefused()
    {
        if (!kApple)
            return false;
        // A neighbour that is not there makes macOS say "no route" for a moment too, when it is asked again, also by another program. So another one each time, from
        // anywhere in the list, and only three in a row that are refused at once mean that the system does not let the game out.
        static std::atomic<uint32_t> turn{std::random_device{}() % 62u};
        for (const Network &n : ownNetworks())
        {
            if (n.vpn || n.mask >= 0xFFFFFFFEu)
                continue;
            int refused = 0;
            for (int i = 0; i < 3; ++i)
            {
                Udp line;
                std::string why;
                const Address next{n.ip ^ (1u + turn++ % std::min(~n.mask, 62u)), 9}; // 9: the port for what nobody reads
                if (line.connect(next, why))
                    line.send(next, question(Type::Look, 1, 0), 0);
                const Trouble t = line.takeTrouble();
                if (t != Trouble::NoWay && t != Trouble::NotAllowed)
                    break;
                ++refused;
            }
            if (refused == 3)
                return true;
        }
        return false;
    }

    const char *permissionPage()
    {
#if defined(__APPLE__) && TARGET_OS_IPHONE
        return "app-settings:"; // UIApplicationOpenSettingsURLString: this app's own page, the switch is on it
#elif defined(__APPLE__)
        return "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension"; // Privacy & Security; Local Network has no address of its own
#else
        return "";
#endif
    }
}
