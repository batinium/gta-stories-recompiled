// [lcs] Host check of even pacing's decision (src/game/even_pace.h), no game:
//
//   c++ -std=c++20 -O2 -Isrc tools/even_pace_check.cpp -o build/even_pace_check && build/even_pace_check
#include "game/even_pace.h"

#include <cstdio>
#include <functional>

namespace
{
    int failures = 0;

    // frames: (frame number, level) -> whole and busy ms. Returns the changes of level; `low` counts frames below the cap.
    int run(const double *levels, int count, int frames, int &low, int &last, const std::function<void(int, int, float &, float &)> &make)
    {
        vcs::EvenPace pace;
        int changes = 0;
        low = 0;
        for (int i = 0; i < frames; ++i)
        {
            float whole = 0, busy = 0;
            make(i, pace.level(), whole, busy);
            changes += pace.frame(levels, count, whole, busy);
            low += pace.level() > 0;
        }
        last = pace.level();
        return changes;
    }

    void check(bool ok, const char *what, int changes, int low, int last)
    {
        std::printf("[%s] %s (changes %d, frames below the cap %d, last level %d)\n", ok ? "ok" : "FAIL", what, changes, low, last);
        failures += !ok;
    }
}

int main()
{
    const double phone[] = {60, 30}, pc[] = {120, 80, 60};
    int low = 0, last = 0, n = 0;

    n = run(phone, 2, 6000, low, last, [](int, int l, float &w, float &b) { w = l ? 33.3f : 16.7f; b = 9; });
    check(n == 0, "steady 60: never steps down", n, low, last);

    // issue 41: busy 8-12 ms, a fifth of the frames at 19.2-19.3 ms
    n = run(phone, 2, 6000, low, last, [](int i, int l, float &w, float &b) { w = l ? 33.3f : i % 4 ? 16.7f : 19.3f; b = 8.0f + i % 5; });
    check(n == 0, "issue 41, frames just over the limit: stays at 60", n, low, last);

    n = run(phone, 2, 6000, low, last, [](int i, int l, float &w, float &b) { w = l ? 33.3f : i % 600 < 40 ? 28.0f : 16.7f; b = 9; });
    check(n == 0, "a short stall (40 frames) every 10 s: stays at 60", n, low, last);

    n = run(phone, 2, 6000, low, last, [](int, int l, float &w, float &b) { w = l ? 33.3f : 28.0f; b = 9; });
    check(n > 0 && low > 3000, "a GPU that needs 28 ms: mostly at 30", n, low, last);

    n = run(phone, 2, 600, low, last, [](int, int, float &w, float &b) { w = 33.3f; b = 22; });
    check(n == 1 && last == 1 && low > 570, "a game thread that needs 22 ms: at 30 within half a second, and stays", n, low, last);

    n = run(phone, 2, 1200, low, last, [](int i, int, float &w, float &b) { b = i < 200 ? 22.0f : 9.0f; w = b; });
    check(n == 2 && last == 0, "a slow game thread that recovers: back at 60", n, low, last);

    n = run(pc, 3, 1200, low, last, [](int, int l, float &w, float &b) { w = l ? 12.5f : 11.0f; b = 4; });
    check(n >= 1 && low > 800, "PC at a 120 cap, frames of 11 ms: 80", n, low, last);

    n = run(pc, 3, 600, low, last, [](int, int, float &w, float &b) { b = 14; w = 14; });
    check(n == 1 && last == 2, "PC, a game thread of 14 ms: straight to 60", n, low, last);

    std::printf("even_pace_check %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
