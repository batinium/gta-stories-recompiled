// [shared] What the first start picks for the machine: the graphics chip by name, the render scale of a computer and the level
// (Battery, Balanced, High) of a phone. The rules are gpu_pick.h's; this joins them to the renderer and the settings. A game says
// when it is a first start and what its levels set.
#pragma once

#include "core/display/gpu_pick.h"

#include <string>
#include <vector>

namespace core::display::firststart
{
    std::string gpuName();         // of the renderer's device; empty before it is up
    core::profile::Pick devicePick(); // the level for this device

    bool gentleStart(); // this computer should start gently (gpu_pick.h isGentleStart); a game lowers its heavy settings

    // Main thread, the renderer is up. A computer: display.scale for this window, its screen and the graphics chip (startScale),
    // written unless the settings file names one (`log`: the game's line tag, "[profile]";
    // `heavy`: startScale's).
    void pickScale(const char *log, bool heavy = false);

    struct Value
    {
        const char *key;
        int value;
    };
    // Main thread, each host frame (cheap after the first): for a game whose settings file decides, not an earlier start's record.
    // Once per settings file (the line `mark` is written then): a computer gets pickScale, a phone or tablet the values of its
    // level, each only where the file names nothing. `heavy`: startScale's. `skip`: a test run (nothing is picked, SA_START_SCALE=1 picks anyway).
    void frame(const char *mark, const std::vector<Value> &(*valuesOf)(core::profile::Level), bool heavy, bool skip);
}
