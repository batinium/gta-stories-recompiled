// [sa] The keys of the game's own controls: the action, what the menus call it, the key it has on a new install. Data only (key_codes.h),
// so the launcher can say "Horn uses this key" without the game (launcher/screens/mod_keys.cpp); sa_controls.cpp registers the settings
// (controls.k_<id>) from this table, in the order of its Action enum.
#pragma once

#include "../../platform/key_codes.h" // relative: the launcher has a platform/ folder of its own

namespace core::controlkeys
{
    struct ControlBinding
    {
        const char *id, *section, *label, *help;
        int def;
    };
    constexpr int kControlCount = 20;
    inline const ControlBinding kControlBindings[kControlCount] = {
        {"forward", "Movement", "Forward / accelerate", "On foot: move forward. In a vehicle: accelerate (Cross; bike pedal, boat and aircraft thrust).", platform::KEY_W},
        {"back", "Movement", "Back / brake", "On foot: move back. In a vehicle: brake, then reverse (Square; helicopter descend).", platform::KEY_S},
        {"left", "Movement", "Left / steer left", "On foot: move left. In a vehicle: steer left.", platform::KEY_A},
        {"right", "Movement", "Right / steer right", "On foot: move right. In a vehicle: steer right.", platform::KEY_D},
        {"sprint", "Movement", "Sprint", "On foot: sprint (Cross). Also skips cutscenes. Does nothing in a vehicle.", platform::KEY_LEFT_SHIFT},
        {"jump", "Movement", "Jump", "On foot: jump (Square), climb.", platform::KEY_SPACE},
        {"crouch", "Movement", "Crouch", "On foot: crouch (left stick click, L3).", platform::KEY_C},
        {"use", "Actions", "Enter / exit vehicle", "Triangle: get into a vehicle nearby, get out, and the other \"use item\" prompts.", platform::KEY_F},
        {"fire", "Actions", "Fire / attack", "Punch, shoot or fire the vehicle weapon. Left Ctrl works too.", platform::KEY_MOUSE_LEFT},
        {"aim", "Actions", "Aim", "Aim or lock on. In a car with an SMG, aim a drive-by.", platform::KEY_MOUSE_RIGHT},
        {"l1", "Actions", "Fire when targeting (L1)", "On foot: L1 (the game's \"fire when targeting\" button; also part of the cheat codes).", platform::KEY_X},
        {"behind", "Actions", "Look behind", "On foot: R3. In a vehicle: L2 + R2 together. The middle mouse button does the same.", platform::KEY_B},
        {"look_left", "Actions", "Cycle weapon left / look left", "On foot: previous weapon (L2; the wheel too). In a vehicle: look left.", platform::KEY_Q},
        {"look_right", "Actions", "Cycle weapon right / look right", "On foot: next weapon (R2; the wheel too). In a vehicle: look right.", platform::KEY_E},
        {"handbrake", "Vehicles", "Handbrake", "R1 in a vehicle.", platform::KEY_SPACE},
        {"horn", "Vehicles", "Horn", "Left stick click (L3) in a vehicle.", platform::KEY_H},
        {"submission", "Vehicles", "Vehicle mission", "R3 in a vehicle: starts or stops the taxi, vigilante, paramedic, firefighter and other vehicle missions.", platform::KEY_TWO},
        {"camera", "Vehicles", "Camera mode", "Select: cycles the camera view.", platform::KEY_V},
        {"veh_weapon_prev", "Vehicles", "Previous weapon (vehicle)", "Previous drive-by weapon. Shift + wheel down works too.", platform::KEY_Z},
        {"veh_weapon_next", "Vehicles", "Next weapon (vehicle)", "Next drive-by weapon. Shift + wheel up works too.", platform::KEY_X},
    };
    // The PS2 layout (controls.keymap = 1) ignores the bindings: the keys it really uses (docs/CONTROLS.md "Legacy layout").
    inline int legacyKeyOf(int a)
    {
        using namespace platform;
        // the PS2 layout has no vehicle weapon keys (0: shown unbound)
        static const int k[kControlCount] = {KEY_W, KEY_S, KEY_A, KEY_D, KEY_LEFT_SHIFT, KEY_SPACE, KEY_C, KEY_F, KEY_LEFT_CONTROL, KEY_E, KEY_Q,
                                             KEY_V, KEY_ONE, KEY_THREE, KEY_E, KEY_C, KEY_V, KEY_BACKSPACE, 0, 0};
        return a >= 0 && a < kControlCount ? k[a] : 0;
    }
}
