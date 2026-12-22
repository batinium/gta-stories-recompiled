// [ios] The game pack (docs/IOS.md "The game pack"): the app is a shell without game code, and each game's recompiled code is a
// library in the bundle's Frameworks/, put there before the app is signed. Used by the games built that way.
//
// CMake gives the app and the library the same three things: RECOMP_PACK_ABI (the game's own interface number: a pack with another
// one is refused), RECOMP_PACK_HEADERS (a hash of the headers the generated code is compiled with; only a hint in the log when it
// differs) and, for the library, RECOMP_PACK_GAME (the game's id). A game whose tables the recompiler moves also has
// RECOMP_PACK_LAYOUT, a hash of where they are: both must have the same.
#pragma once

#include <string>

#define RECOMP_PACK_FORMAT 1
// the library's exported C string recomp_game_stamp: <prefix><format> abi=<n> headers=<hash> game=<id>[ layout=<hash>]
#define RECOMP_PACK_STAMP_PREFIX "recomp-game-pack format="
#define RECOMP_PACK_STR2(x) #x
#define RECOMP_PACK_STR(x) RECOMP_PACK_STR2(x)

namespace sa_ios
{
    // The library's file name for a game id, its path in this app, and whether it is there
    std::string packLibraryName(const std::string &gameId);
    std::string packLibraryPath(const std::string &gameId);
    bool hasPack(const std::string &gameId);

    // Loads the game's library, checks its stamp and hands its function table to the runtime (ps2xAttachGameTable). Its static
    // initialisers register the compiled VU1 code. false: `error` says why, for the player. Once a process, one game.
    bool loadPack(const std::string &gameId, std::string &error);

    // A symbol the loaded pack exports (null: none), for what a game's pack has besides the function table
    void *packSymbol(const char *name);
}
