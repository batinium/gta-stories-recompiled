// [sa] See cpu.h.
#include "platform/cpu.h"
#include "util/env.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <fstream>
#include <sched.h>
#include <string>
#endif

namespace platform
{
    int usableCores()
    {
        int n = static_cast<int>(std::thread::hardware_concurrency());
#if defined(_WIN32)
        DWORD_PTR mine = 0, all = 0;
        if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &all) && mine) // 0: more than one group of 64, no limit set
            n = std::popcount(static_cast<uint64_t>(mine));
#elif defined(__linux__)
        cpu_set_t set;
        CPU_ZERO(&set);
        if (sched_getaffinity(0, sizeof set, &set) == 0)
            n = CPU_COUNT(&set);
#endif
        return std::max(n, 1);
    }

    bool handheldPc()
    {
#if defined(__linux__) && !defined(__ANDROID__)
        if (sa_env::is1("SteamDeck")) // Steam sets it
            return true;
        const auto line = [](const char *path) {
            std::string text;
            std::ifstream in(path);
            std::getline(in, text);
            return text;
        };
        if (line("/sys/class/dmi/id/chassis_type") == "11") // "Hand Held"
            return true;
        const std::string name = line("/sys/class/dmi/id/product_name");
        for (const char *known : {"Jupiter", "Galileo", "ROG Ally", "ROG Xbox Ally", "Claw ", "GPD ", "AYANEO", "ONEXPLAYER", "83E1", "83L3", "83N6"}) // the last three: Legion Go
            if (name.find(known) != std::string::npos)
                return true;
#endif
        return false;
    }
}
