// [ios] What the shared app shell (ios_main.mm) asks of the game it is built for: a host interface (docs/SHARED_CODE.md "How a game
// plugs in"). Each game defines host::iosApp() once: San Andreas in ios_game_sa.mm, Bully in games/bully/ios_game.mm.
#pragma once

#include <string>

namespace sa_ios
{
    struct Game
    {
        const char *id;                                  // its pack's id (game_pack.h) and the launcher's
        const char *name;                                // the title of a message to the player
        const char *discEnv;                             // names the disc for the launcher
        int (*main)(int argc, char *argv[]);             // its main.cpp's main, renamed (ios.cmake)
        void (*prepare)() = nullptr;                     // after env.txt, before the launcher: its folders and switches
        bool (*attach)(std::string &error) = nullptr;    // after its pack is loaded: what the pack brings besides the function table
    };
}

namespace host
{
    const sa_ios::Game &iosApp();
}
