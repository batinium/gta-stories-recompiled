// [ios] The game's state the on-screen controls lay themselves out by (touch_controls.h GameStateBits), published each host
// frame: what Android's side_panel.cpp panelHostFrame computes, without the side panel. Plain C++ (no UIKit): the overlay
// itself is ios_touch.mm.
#include "ios/ios_touch.h"

#include "android/touch_controls.h"

#include "game/game_table.h" // game::isLcs
#include "game/lcs_aim.h"
#include "game/lcs_driveby.h"
#include "game/lcs_frontend.h"
#include "game/trainer_select.h"
#include "game/vcs_aim.h"
#include "game/vcs_frontend.h"
#include "platform/platform.h"
#include "ui/settings_menu.h"
#include "ui/trainer_menu.h"

namespace vcs_ios
{
    void touchOverlayEnsure(); // ios_touch.mm: installs the overlay on the game's window (once; the UIKit work is on the main thread)

    void touchHostFrame()
    {
        namespace tr = game::trainer; // VCS's or LCS's trainer (in a vehicle, the free camera)
        using namespace vcs_android;
        int state = STATE_GAME;
        if (tr::ready() && tr::inVehicle())
            state |= STATE_IN_VEHICLE;
        else if (tr::ready() && tr::nearVehicle())
            state |= STATE_NEAR_VEHICLE;
        const bool lcs = game::isLcs();
        if ((lcs ? lcs::aim::aiming() || lcs::driveby::aiming() : vcs::aim::aiming()) ||
            platform::gamepadButton(platform::GAMEPAD_RIGHT_SHOULDER))
            state |= STATE_AIMING;
        if (ui::settingsMenuOpen())
            state |= STATE_SETTINGS_MENU;
        if (ui::trainerMenuOpen())
            state |= STATE_TRAINER;
        if (tr::toggle(tr::FreeCamera))
            state |= STATE_FREE_CAMERA;
        if (lcs ? lcs::frontend::open() : vcs::frontend::open())
            state |= STATE_PAUSE_MENU;
        noteGameState(state);
        touchOverlayEnsure();
    }
}
