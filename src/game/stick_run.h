// The left stick on foot, the same speed in every direction (issue 25's second report; vcs_input.cpp readPad).
//
// Both games drop the first third of each axis on its own (|byte - 128| <= 42 is 0, then (|v| - 42) 127 / 85: FUN_002842e8, LCS
// FUN_0016f7e8) and take the length of what is left over 60 as the move ratio: 1 walks, 2 and more runs, a blend between
// (VCS FUN_00232de8, LCS FUN_00349168). A DualShock 2 reaches past the circle on its diagonals; our pads stop at it, 0.707 an
// axis, so a full diagonal was 1.65: a third walk. (And the Walk key's 45% was no movement at all.) Here the game's curve
// goes over the stick's length, and each axis gets the byte the game reads back as its share.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace vcs::stick
{
    // The game's curve over a byte's offset from 128
    inline int gameReads(int raw)
    {
        const int a = std::abs(raw);
        return a <= 42 ? 0 : (raw < 0 ? -1 : 1) * ((a - 42) * 127 / 85);
    }

    // The smallest offset the game reads as `g` (-127..127) or a little more, and that offset as the float toByte turns
    // back into exactly that byte.
    inline int rawFor(int g)
    {
        if (g == 0)
            return 0;
        const int a = std::min(42 + (std::abs(g) * 85 + 126) / 127, g < 0 ? 128 : 127);
        return g < 0 ? -a : a;
    }
    inline float stickFloat(int raw) { return raw == 0 ? 0.0f : (raw + 0.5f) / (raw > 0 ? 127.0f : 128.0f); }

    // A push longer than the circle (the keys' diagonal) already runs: left alone.
    inline void evenRun(float &x, float &y)
    {
        const float m = std::sqrt(x * x + y * y);
        if (m <= 0.0f || m > 1.001f)
            return;
        const float g = std::clamp((m * 127.0f - 42.0f) / 85.0f, 0.0f, 1.0f) * 127.0f;
        x = stickFloat(rawFor(static_cast<int>(std::lround(x / m * g))));
        y = stickFloat(rawFor(static_cast<int>(std::lround(y / m * g))));
    }
}
