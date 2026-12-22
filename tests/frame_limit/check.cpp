// A frame limit must not make a slow device slower (src/core/timing/limit_schedule.h). A small model of the three things that share a
// frame - the game, the renderer behind it, the main loop that shows the picture on a 60 Hz screen - on a made-up clock: the
// rate with a limit of 30 against the rate without one, for devices of every speed, V-sync off and on. The PS2's own limit (a
// flip at the 2nd VBlank or a later one, the game stopped at each VBlank until the renderer is done) has a model of its own: it
// shows the fault the check is for. No game.
// Run: python3 tools/frame_limit_check.py
#include "core/timing/limit_schedule.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using core::timing::LimitSchedule;

namespace
{
    constexpr double kMs = 1e6, kRefresh = 1e9 / 60.0, kPeriod30 = 1e9 / 30.0;
    int g_failed = 0;

    // dup-ok: a headless check's own assert, no shared test header
    void expect(bool ok, const char *what, double a = 0.0, double b = 0.0)
    {
        if (!ok)
        {
            std::printf("FAIL: %s (%.2f, %.2f)\n", what, a, b);
            ++g_failed;
        }
    }

    enum class Limit { None, Schedule30 };
    struct Device { double game, render, show, spread; }; // ms a frame; spread: every fourth frame's extra time in the game
    struct Result { double fps, sdMs, worstMs; };

    double nextRefresh(double t) { return std::ceil(t / kRefresh - 1e-9) * kRefresh; }

    // 1500 frames; the rate and evenness of the pictures on the screen over the last 1200
    Result run(const Device &d, Limit limit, bool vsync, bool settle = true)
    {
        LimitSchedule schedule;
        std::vector<double> shown;
        double ready = 0, rendered = 0, renderedBefore = 0, mainFree = 0, onScreen = 0, onScreenBefore = 0;
        double waited = -1;
        for (int i = 0; i < 1500; ++i)
        {
            double start = ready;
            if (limit == Limit::Schedule30)
            {
                start = static_cast<double>(schedule.start(static_cast<uint64_t>(ready), static_cast<uint64_t>(kPeriod30)));
                if (settle && start > ready)
                    schedule.settle(static_cast<int64_t>(waited), static_cast<uint64_t>(kRefresh), static_cast<uint64_t>(kPeriod30));
            }
            double built = start + (d.game + (i % 4 == 3 ? d.spread : 0.0)) * kMs;
            built = std::max(built, renderedBefore); // at most one frame ahead of the renderer
            renderedBefore = rendered;
            rendered = std::max(built, rendered) + d.render * kMs;
            ready = built;
            // the main loop: a host frame at 60 Hz with a limit, at once without; it waits for a free picture with V-sync
            double take = std::max(rendered, mainFree);
            if (limit != Limit::None)
                take = nextRefresh(take);
            waited = take - rendered;
            if (vsync)
                take = std::max(take, onScreenBefore);
            const double presented = take + d.show * kMs;
            mainFree = presented;
            onScreenBefore = onScreen;
            onScreen = vsync ? std::max(nextRefresh(presented), onScreen + kRefresh) : presented;
            shown.push_back(onScreen);
        }
        const size_t from = 300, n = shown.size() - 1 - from;
        const double mean = (shown.back() - shown[from]) / n;
        double var = 0, worst = 0;
        for (size_t i = from; i + 1 < shown.size(); ++i)
        {
            const double gap = shown[i + 1] - shown[i];
            var += (gap - mean) * (gap - mean);
            worst = std::max(worst, gap);
        }
        return {1e9 / mean, std::sqrt(var / n) / kMs, worst / kMs};
    }

    // the limit as it was: a built frame goes to the renderer when the one before has been flipped, the game builds one frame
    // ahead at most, and the VBlank handler, on the game's thread, waits for the renderer. The flips a second
    double runPs2Limit(const Device &d)
    {
        double t = 0, vblank = kRefresh, rendered = 0, first = 0;
        int count = 0, lastFlip = -2, flips = 0, built = 0;
        bool pending = false;
        const auto work = [&] { return (d.game + (built++ % 4 == 3 ? d.spread : 0.0)) * kMs; };
        double left = work();
        while (flips < 1500)
        {
            while (t < vblank)
            {
                if (left <= 0)
                {
                    if (pending)
                    {
                        t = vblank;
                        break;
                    }
                    rendered = std::max(rendered, t) + d.render * kMs;
                    pending = true;
                    left = work();
                }
                const double run = std::min(left, vblank - t);
                t += run;
                left -= run;
            }
            ++count;
            vblank += kRefresh;
            t = std::max(t, rendered);
            if (pending && count - lastFlip >= 2)
            {
                pending = false;
                lastFlip = count;
                if (++flips == 300)
                    first = t;
            }
            if (vblank + kRefresh < t) // EeScheduler: never more than a period behind
                vblank = t + 1.0;
        }
        return 1200.0 * 1e9 / (t - first);
    }
}

int main()
{
    // the reported case: about 40 fps without a limit, the time spread over the game and the renderer
    const Device reported{24.0, 23.0, 4.0, 4.0};
    for (const bool vsync : {false, true})
    {
        const Result none = run(reported, Limit::None, vsync), now = run(reported, Limit::Schedule30, vsync);
        const double before = runPs2Limit(reported);
        std::printf("model, V-sync %-3s  no limit %.1f fps, 30 as on the PS2 %.1f fps, 30 now %.1f fps (spread %.1f ms, longest %.1f ms)\n",
                    vsync ? "on" : "off", none.fps, before, now.fps, now.sdMs, now.worstMs);
        expect(none.fps > 38.0 && none.fps < 43.0, "the model device makes about 40 fps", none.fps);
        expect(before < 27.0, "the PS2's limit shows the fault", before);
        expect(now.fps > 29.5, "a limit of 30 holds 30", now.fps);
    }

    // every speed: a limit costs at most 3 % of what is possible, and is never passed
    for (const bool vsync : {false, true})
        for (double game = 4; game <= 60; game += 3)
            for (double render = 2; render <= 50; render += 4)
                for (const double show : {1.0, 8.0, 16.0, 28.0})
                    for (const double spread : {0.0, 6.0})
                    {
                        const Device d{game, render, show, spread};
                        const double none = run(d, Limit::None, vsync).fps, now = run(d, Limit::Schedule30, vsync).fps;
                        expect(now > std::min(30.0, none) * 0.97, "a limit of 30 is not slower than min(30, no limit)", now, none);
                        expect(now < 30.3, "a limit of 30 is a limit", now, none);
                    }

    // a device with room to spare: a picture every second refresh, also when its pictures are finished just as the main loop
    // looks for them (the schedule moves away from that by itself)
    int uneven = 0;
    for (double game = 2; game <= 24; game += 0.5)
    {
        const Device d{game, 3.0, 2.0, 1.5};
        const Result even = run(d, Limit::Schedule30, false);
        expect(std::abs(even.fps - 30.0) < 0.1 && even.sdMs < 0.1, "every picture is shown for 33.3 ms", game, even.sdMs);
        uneven += run(d, Limit::Schedule30, false, false).sdMs > 2.0;
    }
    expect(uneven > 0, "the model shows uneven pictures without that", uneven);

    // the schedule itself: a late frame starts at once and the rate is made up; after a long one there is no burst
    LimitSchedule s;
    const uint64_t p = 33333333u;
    expect(s.start(1000, p) == 1000 && s.start(2000, p) == 1000 + p, "the first frame at once, the next a period later");
    expect(s.start(1000 + 2 * p + p / 4, p) == 1000 + 2 * p + p / 4, "a late frame starts at once");
    expect(s.start(1000 + 2 * p + p / 2, p) == 1000 + 3 * p, "and the schedule stays where it was");
    expect(s.start(1000 + 9 * p, p) == 1000 + 9 * p && s.start(1001 + 9 * p, p) == 1000 + 10 * p, "after a long frame it starts again");
    expect(s.wouldWait(1000 + 10 * p, p) && !s.wouldWait(1000 + 11 * p, p), "wouldWait says what start does");
    expect(s.start(1000 + 10 * p + 10, p / 2) == 1000 + 10 * p + p / 2, "another limit: a period of its own");

    std::printf(g_failed ? "%d failed\n" : "frame limit: all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
