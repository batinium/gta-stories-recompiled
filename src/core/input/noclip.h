// Free flight ("No-clip" in the trainer): where the player is after a moment of flying. San Andreas and Bully take the speeds and the
// directions from here; how a game's player is put to a place, and which keys these are, is its own (sa_trainer.cpp, bully/noclip.cpp).
#pragma once

#include <cmath>

namespace core::noclip
{
    struct Keys // -1..1; from a pad's stick anything in between
    {
        float ahead = 0.0f, side = 0.0f, up = 0.0f; // side: right is positive
        bool fast = false, slow = false;
    };
    constexpr float kSpeed = 9.0f, kFastSpeed = 45.0f, kSlowSpeed = 2.5f; // metres a second

    // heading: radians, 0 looks along +y, counter-clockwise. Up and down are the world's, wherever the camera looks.
    inline void flyStep(float (&at)[3], float heading, const Keys &keys, float seconds)
    {
        const float way = (keys.fast ? kFastSpeed : keys.slow ? kSlowSpeed : kSpeed) * seconds;
        const float ahead = keys.ahead * way, side = keys.side * way;
        at[0] += -std::sin(heading) * ahead + std::cos(heading) * side;
        at[1] += std::cos(heading) * ahead + std::sin(heading) * side;
        at[2] += keys.up * way;
    }
}
