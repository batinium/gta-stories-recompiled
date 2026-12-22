// Which way up the game may be held on a phone or tablet (the setting: core/display/orientation.h). A computer has no such thing.
#pragma once

namespace platform
{
    enum class Orientation : int
    {
        Auto = 0,      // every way up, as the device is held
        Portrait = 1,  // upright
        Landscape = 2, // on its side, either way round
    };

    // The game can be turned here (Android, iOS): elsewhere setOrientation does nothing.
    bool screenTurns();
    // Main thread. From now on; a device held another way turns the picture at once. A nearly square screen (an unfolded phone)
    // keeps turning freely on Android: the system letterboxes an app that asks for one way there.
    void setOrientation(Orientation o);
}
