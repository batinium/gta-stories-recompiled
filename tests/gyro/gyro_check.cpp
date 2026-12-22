// Gyro aiming rules (src/platform/gyro_aim.h): synthetic sensor samples, no pad, no game. tools/gyro_check.py builds and runs it.
#include "platform/gyro_aim.h"

#include <cmath>
#include <cstdio>

namespace
{
    int g_failed = 0;

    void check(bool ok, const char *what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        g_failed += ok ? 0 : 1;
    }

    bool closeTo(float a, float b, float tol = 1e-3f) { return std::fabs(a - b) <= tol; }

    // a constant turning rate (yaw, pitch rad/s) for `seconds`, sampled at `hz`; returns the summed turn
    void spin(gyro::Integrator &g, float yaw, float pitch, float seconds, int hz, uint64_t &t)
    {
        const uint64_t step = 1000000000ull / static_cast<uint64_t>(hz);
        for (int i = 0, n = static_cast<int>(seconds * static_cast<float>(hz)); i < n; ++i)
        {
            t += step;
            g.sample(t, yaw, pitch);
        }
    }
}

int main()
{
    using namespace gyro;
    // 1. a quarter turn a second for a second is a quarter-turn angle, whatever the sample rate
    for (int hz : {60, 250, 1000})
    {
        Integrator g;
        uint64_t t = 5000000000ull;
        g.sample(t, 0, 0); // the first sample only starts
        spin(g, 1.5707963f, 0.0f, 1.0f, hz, t);
        float y, p;
        g.take(y, p);
        // the dead zone takes kDeadZone off the rate
        check(closeTo(y, 1.5707963f - kDeadZone, 0.01f) && closeTo(p, 0.0f), hz == 60 ? "turn is rate x time at 60 Hz samples" : hz == 250 ? "same at 250 Hz" : "same at 1000 Hz");
    }
    // 2. polling at different rates takes the same total
    {
        Integrator a, b;
        uint64_t ta = 1000, tb = 1000;
        a.sample(ta, 0, 0), b.sample(tb, 0, 0);
        float ya = 0, yb = 0, p;
        for (int i = 0; i < 1000; ++i) // 1 s at 1 kHz, polled every sample / every 33 samples
        {
            ta += 1000000, tb += 1000000;
            a.sample(ta, 1.0f, 0), b.sample(tb, 1.0f, 0);
            float y;
            a.take(y, p);
            ya += y;
            if (i % 33 == 32)
            {
                b.take(y, p);
                yb += y;
            }
        }
        float y;
        b.take(y, p);
        yb += y;
        check(closeTo(ya, yb, 1e-4f) && ya > 0.9f, "the poll rate does not change the angle");
    }
    // 3. drift under the dead zone turns nothing, over a long time too
    {
        Integrator g;
        uint64_t t = 1000;
        g.sample(t, 0, 0);
        spin(g, 0.03f, -0.02f, 60.0f, 250, t); // |rate| = hypot 0.036: a hair over the zone
        float y, p;
        g.take(y, p);
        check(std::fabs(y) < 0.1f && std::fabs(p) < 0.1f, "drift a hair over the dead zone is under 6 degrees in a minute");
        Integrator h;
        t = 1000;
        h.sample(t, 0, 0);
        spin(h, 0.02f, 0.02f, 60.0f, 250, t); // hypot 0.028 < 0.035
        h.take(y, p);
        check(y == 0.0f && p == 0.0f, "drift below the dead zone adds exactly nothing");
    }
    // 4. the dead zone is soft: just above it turns just above nothing
    {
        float y = 0.0361f, p = 0.0f;
        deadZone(y, p);
        check(y > 0.0f && y < 0.002f, "the dead zone has no jump at its edge");
        y = 2.0f, p = 0.0f;
        deadZone(y, p);
        check(closeTo(y, 2.0f - kDeadZone, 1e-4f), "far above it, only the zone is taken off");
    }
    // 5. a gap (sleep, pause) is not joined; time going backwards is ignored
    {
        Integrator g;
        g.sample(1000, 0, 0);
        g.sample(1000 + 500000000, 3.0f, 0); // 0.5 s gap
        float y, p;
        g.take(y, p);
        check(y == 0.0f, "a gap longer than 100 ms turns nothing");
        g.sample(1000 + 400000000, 3.0f, 0); // backwards
        g.take(y, p);
        check(y == 0.0f, "a sample from the past turns nothing");
    }
    // 6. modes
    check(!turnsNow(Off, true) && !turnsNow(Off, false), "Off never turns the camera");
    check(turnsNow(WhileAiming, true) && !turnsNow(WhileAiming, false), "While aiming turns it only with the aim held");
    check(turnsNow(Always, false) && turnsNow(Always, true), "Always turns it always");
    // 7. counts: right = positive dx, up = negative dy, invert flips pitch, gain scales
    {
        float dx, dy;
        toCounts(-0.1f, 0.1f, 1.0f, false, 0.0025f, dx, dy); // turned right (yaw negative), nose up
        check(closeTo(dx, 40.0f, 0.01f) && closeTo(dy, -40.0f, 0.01f), "yaw right = mouse right, nose up = mouse up (0.1 rad = 40 counts at 0.0025)");
        toCounts(-0.1f, 0.1f, 1.0f, true, 0.0025f, dx, dy);
        check(closeTo(dx, 40.0f, 0.01f) && closeTo(dy, 40.0f, 0.01f), "invert flips only the vertical");
        toCounts(-0.1f, 0.1f, 2.0f, false, 0.0025f, dx, dy);
        check(closeTo(dx, 80.0f, 0.01f), "gain 2 doubles it");
        toCounts(-0.1f, 0.1f, 1.0f, false, 0.005f, dx, dy);
        check(closeTo(dx, 20.0f, 0.01f), "the count size is divided out (the mouse sensitivity does not change the angle)");
    }
    // 8. axes: a pad turned left (+y) is yaw left, tilted up (+x) is pitch up
    {
        const float left[3] = {0, 1, 0}, up[3] = {1, 0, 0};
        float y, p;
        padAxes(left, y, p);
        check(y == 1.0f && p == 0.0f, "pad: a turn about y is yaw");
        padAxes(up, y, p);
        check(y == 0.0f && p == 1.0f, "pad: a turn about x is pitch");
        // a phone in landscape (top edge to the left): the world's up is the device's +x, so a turn about +x is a turn left
        const float aboutX[3] = {1, 0, 0}, aboutY[3] = {0, 1, 0};
        phoneAxes(quarterTurns(1), aboutX, y, p);
        check(y == 1.0f && p == 0.0f, "phone landscape: the device's x is the vertical axis");
        phoneAxes(quarterTurns(2), aboutX, y, p);
        check(y == -1.0f, "phone landscape flipped: the other way");
        phoneAxes(quarterTurns(1), aboutY, y, p);
        check(y == 0.0f && p == -1.0f, "phone landscape: the device's y is the pitch, reversed");
        phoneAxes(quarterTurns(3), aboutY, y, p);
        check(y == 1.0f, "phone portrait: like a pad");
        phoneAxes(quarterTurns(1) - quarterTurns(1), aboutY, y, p);
        check(y == 1.0f, "a tablet whose natural way up is landscape: like a pad");
        phoneAxes(quarterTurns(3) - quarterTurns(1), aboutX, y, p);
        check(y == -1.0f, "that tablet held upright: its x points down");
    }
    std::printf("%s\n", g_failed ? "gyro: FAILED" : "gyro: all passed");
    return g_failed ? 1 : 0;
}
