// [core] The shape of the picture (its aspect ratio), for both games: the shape chosen (a fixed one or the window's), the window
// followed as it is resized, moved to another monitor or made full screen, and the shape in force, handed to the presenter (the
// picture's ratio) and the renderer (post effects keep their 4:3 proportions). Was in src/main.cpp (San Andreas) and
// games/bully/widescreen.cpp.
//
// What each game does with the shape stays its own: San Andreas squeezes its HUD (applied() below) and widens the 3D view with
// core/rw/widescreen.h; Bully holds its own 16:9 option on and answers the game's aspect (games/bully/widescreen.cpp).
// Things that differ between the games are the Game values (docs/SHARED_CODE.md, way 2).
#pragma once

#include <string>

namespace settings
{
    struct Rows;
    struct Spec;
}

namespace core::display::aspect
{
    constexpr float kOriginal = 4.0f / 3.0f; // the PS2's picture

    // The shapes to choose, by the codes of the setting display.aspect (its values in sa.ini).
    constexpr int kWindow = 0;     // the window's shape, followed
    constexpr int k4x3 = 43;       // also every code not in the list
    constexpr int k16x10 = 1610, k16x9 = 169, k21x9 = 219, k32x9 = 329, k5x4 = 54, k1x1 = 11, k3x4 = 34;

    struct Game
    {
        // the window's shape (and setFixed's) is kept between these; the codes' shapes are not clamped
        float narrowest = 3.0f / 4.0f, widest = 32.0f / 9.0f;
        // the window's shape chosen while there is no window yet (or it is minimised): 0 keeps the shape in force (4:3 before the
        // first); else this one (Bully: 16:9)
        float noWindow = 0.0f;
        // following the window: a change of the shape smaller than this is left (San Andreas 1e-3; Bully 0: every change)
        float tolerance = 1e-3f;
        // present::setMenusWide(shape wider than 4:3) with every shape (Bully: the game squeezes its menus too)
        bool menusWide = false;
        // after the presenter and the renderer have the new shape (San Andreas: its HUD squeeze); main thread, or the thread of a
        // control command that chose it
        void (*applied)(float aspect) = nullptr;
    };

    // Main thread, before the first chooseCode(). Without it the defaults above are used.
    void setGame(const Game &game);

    // The setting: one of the codes above. kWindow follows the window from now on (frame()), anything else is fixed. Any thread.
    void chooseCode(int code);
    // A shape that is no code (tests: `widescreen 21:9`): fixed, clamped to Game's narrowest / widest. Any thread.
    void setFixed(float aspect);
    // Main thread, each host frame: the window's shape when it is chosen and has changed.
    void frame();

    // the shape in force (4:3 before the first chooseCode()); any thread
    float inForce();
    // the window's shape is chosen; any thread
    bool following();
    // the shape a code stands for (kWindow: the window's now, see Game::noWindow)
    float forCode(int code);
    // The window's shape, clamped to Game's narrowest / widest; false while there is no window (or it is minimised).
    bool windowShape(float &aspect);

    // The row display.aspect "Picture shape" (Match window, 4:3 ... 3:4; SA_ASPECT) in `page`; its change chooses. A game that
    // offers fewer shapes takes settingSpec(), leaves out choices and adds it itself (Bully: 4:3, 16:9, Match window).
    settings::Spec settingSpec(const settings::Rows &page);
    void registerSetting(const settings::Rows &page); // San Andreas: settingSpec() as it is
}
