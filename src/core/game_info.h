// What a game is, in one place: its names, the folder and the environment variable of its data, the start of the names of the
// files it writes, its control port and its settings file. Header-only and standard C++ only: the games (core::host::game()), the
// launcher (launcher/core/game.h) and the shared code read it. Each game defines its own, once: San Andreas in
// util/sa_game_info.h, Bully in games/bully/game.h. (The Python tools keep their own table, tools/gamectl.py PROFILES.)
#pragma once

namespace core
{
    struct GameInfo
    {
        const char *id;           // "sa", "bully"
        const char *displayName;  // what texts call the game
        const char *dataFolder;   // the folder of its data inside the system's place for a program's data (Application Support, LOCALAPPDATA, ...)
        const char *dataSubfolder; // inside that folder, "" for none (San Andreas: "SA", from before Bully shared the folder's place)
        const char *dataEnv;      // this variable names another data folder (tests start from an empty memory card)
        const char *filePrefix;   // the files it writes start with this: "sa_", "bully_" (recordings, screenshots)
        const char *settingsFile; // the player's settings, in the settings folder: "sa.ini", "settings.json"
        int controlPort;          // the hidden run's control channel when PS2X_CONTROL_PORT says none (what tools/gamectl.py uses)
    };
}
