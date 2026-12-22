// The pieces a backdrop is made of (backdrop.cpp): the sky, its stars, jets and clouds, towers with windows that go on and off.
// San Andreas' scene is made of them, and a game with a scene of its own (model/game_part.h drawBackdrop) uses the same ones.
#pragma once

#include "render/draw.h"

#include <cstdint>
#include <vector>

namespace screens::scene
{
    using core::Color;
    using core::Rect;

    struct Scene
    {
        float w = 0, h = 0, s = 0; // size, and the smaller side (what the scene scales with)
        float horizon = 0;
        float t = 0;               // the ambient clock, seconds
        bool mirror = false;       // drawing the reflection: y flips about the horizon
        float y(float v) const { return mirror ? 2 * horizon - v : v; }
    };
    Scene begin(Rect r);   // over the window, on the ambient clock (a still frame with reduce motion on)
    void nextFrame(bool alive); // the next frame of the scene; never while the game runs (it wants the GPU) or with reduce motion on

    // art deco: setbacks, parapets, a spire
    struct Tower
    {
        float x;      // left edge, a fraction of the width
        float width;  // fractions of the scene's size
        float height;
        int style;    // 0 flat, 1 stepped, 2 a parapet, 3 spire
    };

    float hash(uint32_t n); // the same "random" numbers every frame, in [0, 1)
    float smooth(float a, float b, float x);
    void block(const Scene &S, Rect r, Color c, render::Corners radius = render::Corners()); // standing on the scene, mirrored when reflecting
    void sky(const Scene &S, float hero);
    void stars(const Scene &S);
    float behindWords(const Scene &S, float x, float y); // 0..1: how much of something bright to keep there, so that Home's words stay easy to read
    void jets(const Scene &S);
    void clouds(const Scene &S, float cx, float radius);
    float hillY(float x, float base, float amp, float seed, float s); // a hill line, and it filled down to `bottom`
    void hills(const Scene &S, float base, float amp, float seed, float bottom, Color c, Color rim = 0);
    // the towers in front of a paler row that goes from..to of the width; `lights` off and `faded` for their reflection
    void skyline(const Scene &S, const std::vector<Tower> &towers, float from, float to, bool lights, float faded = 0);
}
