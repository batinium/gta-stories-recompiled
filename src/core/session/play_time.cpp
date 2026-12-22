// See play_time.h.
#include "core/session/play_time.h"

#include "util/env.h"
#include "util/playtime.h"

#include <chrono>

namespace core::playtime
{
    namespace
    {
        constexpr double kEvery = 30.0; // seconds between two writes: a phone ends a game without asking
        std::filesystem::path g_dir;
        double g_pending = 0.0; // counted, not written yet
        std::chrono::steady_clock::time_point g_last;

        void flush()
        {
            const auto whole = static_cast<uint64_t>(g_pending);
            if (g_dir.empty() || whole == 0)
                return;
            if (sa_util::playtime::storeSeconds(g_dir, sa_util::playtime::storedSeconds(g_dir) + whole))
                g_pending -= static_cast<double>(whole);
        }
    }

    void countIn(const std::filesystem::path &dataDir, bool readOnly)
    {
        if (sa_env::flag("SA_PLAYTIME", !readOnly))
            g_dir = dataDir;
        g_last = std::chrono::steady_clock::now();
    }

    void frame()
    {
        if (g_dir.empty())
            return;
        const auto now = std::chrono::steady_clock::now();
        g_pending += sa_util::playtime::countedGap(std::chrono::duration<double>(now - g_last).count());
        g_last = now;
        if (g_pending >= kEvery)
            flush();
    }

    void shutdown() { flush(); }
}
