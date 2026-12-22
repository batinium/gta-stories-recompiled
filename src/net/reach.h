// [sa] "Check connection" (docs/MULTIPLAYER.md "It does not connect"): can this device reach the game at an invite's addresses, and if
// not, what is known about why. Shared by the launcher and the game; tests/net/net_test.cpp.
//
// It sends what a looking game sends anyway: a Look and a first Hello (net/protocol.h), twice a second for a few seconds. The answers are
// smaller than the questions, the host remembers nothing, no code is needed and none is told. Silence has many causes a program cannot
// tell apart: then the texts say what to look at, not what is wrong.
#pragma once

#include "net/udp.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sa_net
{
    enum class Reach : uint8_t
    {
        Asking,
        // a game answered
        Yes, NeedsCode, Full, OtherVersion,
        // the device answered, no game
        NoGame,
        // known about this device
        NotAllowed, NoPermission, NoNetwork, MobileOnly, NoVpn,
        // guessed from the addresses
        NoDevice, OtherNetwork,
        Silence,
    };
    struct ReachResult
    {
        Reach what = Reach::Asking;
        int ms = -1;          // a question and its answer
        bool home = false;    // an address is in one of this device's own networks
        bool vpnHere = false; // this device is in a VPN
        bool vpn = false;     // an address is in a VPN
        bool good() const { return what == Reach::Yes; }
        bool answered() const { return what >= Reach::Yes && what <= Reach::OtherVersion; }
    };

    // what came of asking one address
    struct Asked
    {
        Address at;
        Reach heard = Reach::Asking; // Yes..NoGame: what the answer said
        int ms = -1;
        Trouble first = Trouble::None; // of the first datagram
        bool sent = false;             // at least one went out
        bool nobody = false;           // later: the system found no device with that address
    };
    // `online`: there is a way to the internet. `apple`: a refused Local Network permission looks like "no route to host" from the first datagram
    // on (a device that is not there only does so seconds later)
    ReachResult judgeReach(const std::vector<Asked> &all, const std::vector<Network> &own, bool online, bool apple, bool haveCode);

    // Blocks for kReachMs at most, less when a game answers.
    constexpr double kReachMs = 6000.0;
    ReachResult askReach(const std::vector<Address> &to, uint32_t gameVersion, bool haveCode, const std::atomic<bool> &stop);

    // The same in a thread of its own: start() and then look at result() as often as one likes.
    class ReachCheck
    {
    public:
        ~ReachCheck() { stop(); }
        void start(const std::vector<Address> &to, uint32_t gameVersion, bool haveCode);
        void stop(); // forgets the result too
        bool running() const { return m_running; }
        bool done() const { return m_started && !m_running; }
        ReachResult result() const;

    private:
        std::thread m_thread;
        std::atomic<bool> m_stop{false}, m_running{false};
        bool m_started = false;
        mutable std::mutex m_mutex;
        ReachResult m_result;
    };

    // English, looked up where they are shown. reachLine: one sentence; Yes has {0} for the milliseconds. reachTips: what to look at, 0 to 4.
    const char *reachLine(Reach what);
    std::vector<const char *> reachTips(const ReachResult &r);

    // ---- what this device knows about itself, for a host ----
    enum class Online : uint8_t { No, MobileOnly, Yes };
    Online ownOnline();
    // macOS, iOS: the player has refused the Local Network permission, or not answered yet. Sends one datagram for nobody (port 9) to the next
    // address of the home network; the system asks the player then, if it never has. Elsewhere false, and nothing is sent.
    bool localNetworkRefused();
    // macOS, iOS: the address (for SDL_OpenURL) of the settings page with that permission; "" elsewhere
    const char *permissionPage();
}
