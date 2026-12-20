// Host check of the on-foot stick (src/game/stick_run.h), no game:
//
//   c++ -std=c++20 -O2 -Isrc tools/stick_run_check.cpp -o build/stick_run_check && build/stick_run_check
#include "game/stick_run.h"

#include <cstdint>
#include <cstdio>

namespace
{
    int byteOffset(float v) // vcs_input.cpp toByte, less 128
    {
        v = std::clamp(v, -1.0f, 1.0f);
        return static_cast<int>(static_cast<uint8_t>(v < 0.0f ? 128.0f + v * 128.0f : 128.0f + v * 127.0f)) - 128;
    }
    void push(float length, int degrees, bool fix, int &gx, int &gy)
    {
        const double a = degrees * 3.14159265358979 / 180.0;
        float x = static_cast<float>(length * std::cos(a)), y = static_cast<float>(length * std::sin(a));
        if (fix)
            vcs::stick::evenRun(x, y);
        gx = vcs::stick::gameReads(byteOffset(x));
        gy = vcs::stick::gameReads(byteOffset(y));
    }
    double ratio(float length, int degrees, bool fix)
    {
        int x, y;
        push(length, degrees, fix, x, y);
        return std::sqrt(double(x) * x + double(y) * y) / 60.0;
    }
}

int main()
{
    int failures = 0;
    const auto check = [&](bool ok, const char *what, double v) {
        std::printf("[%s] %s: %.3f\n", ok ? "ok" : "FAIL", what, v);
        failures += !ok;
    };
    double before = 9, full = 9, walkLow = 9, walkHigh = 0, straight = 0, turn = 0;
    for (int d = 0; d < 360; ++d)
    {
        before = std::min(before, ratio(1.0f, d, false));
        full = std::min(full, ratio(1.0f, d, true));
        walkLow = std::min(walkLow, ratio(0.45f, d, true));
        walkHigh = std::max(walkHigh, ratio(0.45f, d, true));
        int x, y;
        push(1.0f, d, true, x, y);
        double off = std::fabs(std::atan2(y, x) * 180.0 / 3.14159265358979 - (d > 180 ? d - 360 : d));
        turn = std::max(turn, std::min(off, 360.0 - off));
    }
    for (int d = 0; d < 360; d += 90)
        for (int i = 0; i <= 100; ++i)
            straight = std::max(straight, std::fabs(ratio(i / 100.0f, d, true) - ratio(i / 100.0f, d, false)));
    check(before < 1.7, "without the fix, the slowest full push (the bug)", before);
    check(full >= 2.0, "full push, the slowest direction runs (2 or more)", full);
    check(walkLow > 0.1 && walkHigh < 1.0, "the Walk key's 45%: moves in every direction, and walks", walkLow);
    // rounding alone: two steps of the byte, 3 of the game's 127 units
    check(straight <= 3.0 / 60.0 + 1e-6, "straight pushes as before, the largest change", straight);
    check(turn <= 1.0, "the direction stays, degrees off", turn);
    float x = 1, y = -1;
    vcs::stick::evenRun(x, y);
    check(x == 1 && y == -1, "two keys held: untouched", x);
    std::printf("stick_run_check %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
