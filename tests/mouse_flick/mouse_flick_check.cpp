// When the mouse was flicked (src/core/input/mouse_flick.h): hand movements as degrees of the view over time, cut into pictures at several
// frame rates. No mouse, no game. tools/mouse_flick_check.py builds and runs it.
#include "core/input/mouse_flick.h"

#include <cstdio>
#include <functional>

namespace
{
    int g_failed = 0;
    constexpr float kNormal = 45.0f;

    // where a flick of `size` degrees that begins at `from` and takes `length` seconds has the hand at `t`: slow, fast, slow
    float flick(float t, float from, float size, float length = 0.12f)
    {
        const float part = std::clamp((t - from) / length, 0.0f, 1.0f);
        return size * 0.5f * (1.0f - std::cos(3.14159265f * part));
    }

    struct Seen
    {
        int right = 0, left = 0;
    };
    using Way = std::function<float(float)>;

    Seen countFlicks(float rate, float seconds, const Way &x, const Way &y, float phase)
    {
        core::flick::Detector d;
        Seen seen;
        const float step = 1.0f / rate;
        for (float t = phase * step; t < seconds; t += step)
        {
            const int way = d.step(step, x(t) - x(t - step), y(t) - y(t - step), true, kNormal);
            seen.right += way > 0, seen.left += way < 0;
        }
        return seen;
    }

    void check(const char *what, float seconds, int right, int left, const Way &x, const Way &y = [](float) { return 0.0f; })
    {
        for (const float rate : {30.0f, 60.0f, 144.0f, 1000.0f})
            for (const float phase : {0.0f, 0.25f, 0.5f, 0.75f})
            {
                const Seen s = countFlicks(rate, seconds, x, y, phase);
                const bool ok = s.right == right && s.left == left;
                g_failed += ok ? 0 : 1;
                if (!ok || phase == 0.0f)
                    std::printf("%s %s at %.0f: %d right, %d left\n", ok ? "ok  " : "FAIL", what, rate, s.right, s.left);
            }
    }
}

int main()
{
    check("trembling, 5 s", 5.0f, 0, 0, [](float t) { return 3.0f * std::sin(50.0f * t) + 2.0f * std::sin(23.0f * t); });
    check("a slow drift over 120 degrees, 2 s", 2.5f, 0, 0, [](float t) { return 60.0f * std::clamp(t, 0.0f, 2.0f); });
    check("following somebody, 20 degrees to and fro", 5.0f, 0, 0, [](float t) { return 20.0f * std::sin(6.0f * t); });
    check("one flick", 2.0f, 1, 0, [](float t) { return flick(t, 0.6f, 90.0f); });
    check("one flick to the left", 2.0f, 0, 1, [](float t) { return flick(t, 0.6f, -90.0f); });
    check("a flick and the hand back at leisure", 2.5f, 1, 0, [](float t) { return flick(t, 0.6f, 90.0f) - flick(t, 0.75f, 90.0f, 0.5f); });
    check("a long sweep, 270 degrees in 0.8 s", 2.5f, 1, 0, [](float t) { return flick(t, 0.6f, 270.0f, 0.8f); });
    check("two flicks, 0.5 s apart", 2.5f, 2, 0, [](float t) { return flick(t, 0.6f, 90.0f) + flick(t, 1.1f, 90.0f); });
    check("one to the right, one to the left", 2.5f, 1, 1, [](float t) { return flick(t, 0.6f, 90.0f) - flick(t, 1.1f, 90.0f); });
    check("a flick up", 2.0f, 0, 0, [](float t) { return flick(t, 0.6f, 8.0f); }, [](float t) { return flick(t, 0.6f, 90.0f); });
    check("a flick up and to the side", 2.0f, 0, 0, [](float t) { return flick(t, 0.6f, 60.0f); }, [](float t) { return flick(t, 0.6f, 90.0f); });
    check("a flick while still aiming", 2.0f, 0, 0, [](float t) { return flick(t, 0.02f, 90.0f); });
    std::printf("%s\n", g_failed ? "FAILED" : "all as it should be");
    return g_failed ? 1 : 0;
}
