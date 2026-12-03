// The mouse's on-foot camera held where it is put (issue #10: running sideways, the game's camera turns after the
// player and fights the mouse). Keyboard > Mouse > Hold the camera on foot (mouse.foot_hold, on by default;
// VCS_FOOT_HOLD=0 / 1 for a run). game-internals.md 12b "On foot: the stick, the camera on its string".
//
// For kHoldMs of game time after the mouse last turned the camera on foot, the camera behind the player does not turn by
// itself: before each of its updates (FUN_0029DAB0) the points it measures its heading from move with the player (no
// string: a sideways runner no longer drags it round), the game's turn behind a walking player is off (the table's
// cap, +0x2C, at 0) and the turn speeds left from before are cleared. The mouse still turns it at the pad read
// (game/vcs_input.cpp) and the movement keys still go where the camera looks, as before. After the hold the game's own
// camera carries on from where it is. The gamepad is not touched: its right stick or L1 ends the hold at once.
#pragma once

#include <cstdint>

class PS2Runtime;

namespace vcs::foothold
{
    void install(PS2Runtime &runtime);

    // Game thread, at the pad read: on (the setting) and the mouse turned the on-foot camera this read.
    void setEnabled(bool on);
    void mouseTurned();
}
