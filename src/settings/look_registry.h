// [sa] The Look choice (look.h) on the game's settings registry: the row F2 Graphics > Look.
// The registry only, no SDL and no game, so tests/look drives the same code headless.
#pragma once

#include "settings/look.h"

#include <functional>

namespace settings::look
{
    // Before settings::load(), with the other rows. `separateCard`: the computer has a separate graphics card (asked when the row
    // is read or changed, so it may answer differently once the renderer runs).
    void registerRow(std::function<bool()> separateCard);
    Look currentLook();
    void chooseLook(Look to); // as the row does; main thread
    bool chosen();        // the player (or kDefaultLook) has picked a look on this sa.ini before
    // After settings::load(), before applyAll(): a new install starts with kDefaultLook. `newInstall`: no earlier start on record.
    void firstStart(bool newInstall);
}
