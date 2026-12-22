// [core] RenderWare's 3D view in a picture wider (Hor+) or narrower (Vert+) than 4:3. Both games are RenderWare games: each frame
// they set the camera's view window with a CameraSize call (the view window's half width tan(FOV / 2) in f12, the aspect in f13,
// half height = f12 / f13) and build the planes objects are culled against from the FOV. Shown wider than 4:3 without a change
// there, the 4:3 view is stretched across. Here the view window and the culling FOV are widened; written once for San Andreas
// (src/game/sa_display.cpp) and Bully (games/bully/widescreen.cpp), which hand in their addresses and their widening (Game,
// docs/SHARED_CODE.md way 2). What each game does around it (San Andreas: the menu's 16:9 taken back to 4:3, SA_HORPLUS;
// Bully: its own 16:9 option held on and its aspect answered) stays in its file.
#pragma once

#include "ps2_runtime.h"

#include <cstddef>
#include <cstdint>

namespace core::rw::widescreen
{
    // How the view window's half width is widened, the one thing the two games do differently.
    enum class Width
    {
        // The game asks for its own 4:3 view (or another of its own, like San Andreas' cinematic 5:4): the half width x
        // max(w, 1) and the aspect x w, w = widening(). Above 4:3 the height stays the 4:3 view's (Hor+), below it the view
        // grows taller by 1 / w (Vert+). (San Andreas)
        Display,
        // The game already asks for the wide aspect (its own widescreen option is held on and answers it): the half width x
        // asked aspect / (4:3), kept between 1 and widest / (4:3), so the height is the 4:3 view's again; the aspect as it is.
        // A call that asks for 4:3 stays as it is. (Bully)
        Asked,
    };

    struct Game
    {
        // CameraSize(camera, rectangle, half width, aspect) and what the hook calls as the original
        uint32_t cameraSize = 0;
        PS2Runtime::RecompiledFunction cameraSizeOriginal = nullptr;
        // the return addresses of the calls that set the frame's view (the others are left as they are)
        const uint32_t *frameCalls = nullptr;
        size_t frameCallCount = 0;
        Width width = Width::Display;
        float widest = 0.0f; // Width::Asked: the widest aspect the view follows (Bully: 32:9)

        // The function that builds the culling planes from the FOV (a float, degrees, across), its original, and the return
        // addresses of the calls to widen (none: every call). During such a call the FOV is widened to max(w, 1 / w) times
        // the half width and put back after it.
        uint32_t planes = 0;
        PS2Runtime::RecompiledFunction planesOriginal = nullptr;
        const uint32_t *planeCalls = nullptr;
        size_t planeCallCount = 0;
        uint32_t fov = 0;
        // the game's float that turns degrees into radians; 0: pi / 180 (3.14159265f / 180)
        uint32_t degToRad = 0;
        float fovAbove = 170.0f; // a FOV of this or more is left as it is (San Andreas 170, Bully 150)
        float fovMost = 0.0f;    // the widened FOV is at most this (San Andreas 170); 0: no limit

        // The picture's widening over 4:3 now (aspect / (4:3)); exactly 1: nothing is changed. Game thread.
        float (*widening)() = nullptr;
    };

    // Main thread, after the ELF is loaded: replaces CameraSize and the planes' function. All of Game but the optional lists and
    // degToRad is required.
    void install(PS2Runtime &runtime, const Game &game);

    // How much the view in force is wider (sx >= 1) / taller (sy <= 1) than the game's own 4:3 view, as the last frame call set it
    // (so a shape chosen just now shows from the next frame on). Width::Display: 1, 1 at 4:3 (or with widening() 1).
    // Width::Asked: sx of the last widened call (sy 1), kept while nothing is widened.
    void viewScale(float &sx, float &sy);

    struct Counts
    {
        uint32_t sizeCalls = 0;  // frame CameraSize calls widened
        uint32_t planeCalls = 0; // plane builds with a widened FOV
    };
    Counts counts();
}
