// [android] Aiming by turning the phone, and the game's vibration on the phone's own vibrator, as rows of the settings menu. A game
// switches it on by compiling feel.cpp into its app and with the feature "phone_feel" in tools/games/<game>.json; the sensor and
// the vibrator are Java's (android/shared/java, PhoneFeel), which reads the rows' values through NativeBridge.phoneFeel.
#pragma once

namespace sa_android
{
    void registerFeelSettings(); // once, with the game's other rows
}
