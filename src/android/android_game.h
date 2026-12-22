// [android] What the shared start-up (game_main.cpp) asks of the game it is built for: a host interface (docs/SHARED_CODE.md "How a
// game plugs in"), as src/ios/ios_game.h is on iOS. Each game defines host::androidApp() once: San Andreas in android_game_sa.cpp,
// Bully in games/bully/android_game.cpp.
#pragma once

#include "android/device_status.h" // AppTexts
#include "android/pack_loader.h"   // PackGame

#include <cstddef>
#include <string>

namespace sa_android
{
    struct Game
    {
        PackGame pack;                                         // which game pack it takes
        AppTexts texts;                                        // the app's name and the wrong disc, for the messages
        int (*main)(int argc, char *argv[]);                   // its main.cpp's main, renamed (its CMake file)
        void (*prepare)() = nullptr;                           // after env.txt, before the pack is loaded: its switches
        bool (*attach)(std::string &error) = nullptr;          // after the pack is loaded: what it brings besides the function table
        void (*logLine)(const char *line, size_t n) = nullptr; // sees every line of the log
    };
}

namespace host
{
    const sa_android::Game &androidApp();
}
