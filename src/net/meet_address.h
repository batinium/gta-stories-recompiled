// [sa] The meeting point (net/meet.h, server/meeting/README.md): THE one place with its address. Without one the game asks nobody on the
// internet and shows nothing about it.
#pragma once

#include "util/env.h"

#include <string>

namespace sa_net
{
    // "https://...", no slash at the end. "": there is none. (A host put here also belongs into the list of docs/PRIVACY.md: a gate looks.)
    inline constexpr const char *kMeetAddress = "https://sa-meeting.waltzingjellyfish.workers.dev";
    // Tells a game its own address on the internet. Asked only together with a meeting point.
    inline constexpr const char *kStunHost = "stun.cloudflare.com";
    inline constexpr int kStunPort = 3478;
    // A code for the internet. From its number at the meeting point a code of 8 could be found by trying all; of 12 it cannot (server/meeting/README.md)
    inline constexpr size_t kOpenCodeLetters = 12;

    // SA_NET_MEET=https://... instead of the built-in one, SA_NET_MEET=0 for none. http only on this computer, for tests.
    inline std::string meetAddress()
    {
        std::string a = sa_env::strOr("SA_NET_MEET");
        if (a.empty())
            a = kMeetAddress;
        while (!a.empty() && a.back() == '/')
            a.pop_back();
        return a.rfind("https://", 0) == 0 || a.rfind("http://127.0.0.1:", 0) == 0 ? a : std::string();
    }
}
