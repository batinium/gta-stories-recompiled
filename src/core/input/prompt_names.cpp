// [sa] The gamepads' names for the pad's buttons (prompt_device.h). Apart from the rest of it, so that a test can have them without
// the settings, the touch controls and the game's keys.
#include "core/input/prompt_device.h"

#include "platform/platform.h"

namespace core::prompts
{
    Device padDevice()
    {
        switch (platform::gamepadFamily())
        {
        case platform::GamepadFamily::PlayStation: return Device::PlayStation;
        case platform::GamepadFamily::Nintendo: return Device::Nintendo;
        default: return Device::Xbox;
        }
    }

    // dup-ok: the name of a pad type for prompts; the coop padName() is a player label
    const char *padName(Button b, Device d)
    {
        const int i = static_cast<int>(b);
        //                                  Cross       Circle    Square    Triangle    Up           Down           Left           Right           L1    L2    L3    R1    R2    R3    Start    Select
        static const char *const kPs[] = {"Cross", "Circle", "Square", "Triangle", "Up", "Down", "Left", "Right", "L1", "L2", "L3", "R1", "R2", "R3", "Start", "Select"};
        static const char *const kXbox[] = {"A", "B", "X", "Y", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "LB", "LT", "LS", "RB", "RT", "RS", "Menu", "View"};
        // SDL maps by position: the bottom button (Cross) is B on a Nintendo pad, the right one (Circle) A
        static const char *const kNin[] = {"B", "A", "Y", "X", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "L", "ZL", "LS", "R", "ZR", "RS", "+", "-"};
        switch (d)
        {
        case Device::Xbox: return kXbox[i];
        case Device::Nintendo: return kNin[i];
        default: return kPs[i];
        }
    }
}
