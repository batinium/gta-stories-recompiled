// [ios] Loading a game's library (ios_game_library.cpp; docs/IOS.md "One app, two games").
#pragma once

#include <string>

namespace vcs_ios
{
    // The library's file name in the bundle's Frameworks/ for a game id ("vcs", "lcs")
    std::string libraryName(const char *gameId);

    // dlopen(path), check its stamp (interface number, and that it is this game's), hand its function table to the runtime
    // (ps2xAttachGameTable). Its static initialisers register the compiled VU1 code. false: `error` says why. Only
    // one game's library is loaded in a process.
    bool loadGameLibrary(const char *path, const char *gameId, std::string &error);
}
