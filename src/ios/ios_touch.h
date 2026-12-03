// [ios] The on-screen controls on iPhone / iPad (docs/IOS.md "Touch controls"): a UIKit overlay over the game's window
// (ios_touch.mm) that holds a virtual PS2 pad and camera drags, in the native state Android's overlay shares
// (src/android/touch_controls.h), merged with a real controller by platform_sdl3.cpp. The behaviour follows Android's
// TouchControls.java (docs/ANDROID.md "Touch controls"): Auto / On / Off, a floating left stick, D-pad, the face diamond,
// L1 L2 R1 R2 Start Select, the right half of the screen as the camera, a tick on each new press, the accelerator lock and the
// pedal rule in a vehicle.
//
// The settings are the player's, kept in NSUserDefaults (app-wide: the launcher screen and the game see the same). This
// header is plain C++ so the launcher (Objective-C++) and the game code can both include it.
#pragma once

namespace vcs_ios
{
    enum class TouchMode
    {
        Auto = 0, // shown while no game controller is connected
        On = 1,
        Off = 2,
    };

    // The mode: Documents/env.txt's VCS_IOS_TOUCH=auto|on|off when it is set (a test switch; it wins), else the player's
    // choice, else Auto. setTouchMode keeps the choice (NSUserDefaults "vcs.touch.mode"); it takes effect at once.
    TouchMode touchMode();
    void setTouchMode(TouchMode mode);
    // How visible the controls are, 0.2 .. 1 (default 0.6), and their size, 0.6 .. 1.6 (default 1).
    float touchOpacity();
    void setTouchOpacity(float opacity);
    float touchScale();
    void setTouchScale(float scale);
    // "Vibrate on press": a light tick (UIImpactFeedbackGenerator) for each new press; default on.
    bool touchHaptics();
    void setTouchHaptics(bool on);

    // The game's host frame (game thread): publishes the game's state for the layout (in a vehicle, a menu open...) and,
    // the first time, installs the overlay on the game's window.
    void touchHostFrame();
}
