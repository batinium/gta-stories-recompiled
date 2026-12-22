// [android] Opens the game pack (pack_abi.h, docs/ANDROID.md "The game pack") before the game starts. The same for every game.
#pragma once

#include <string>

namespace sa_pack
{
    struct Info;
}

namespace sa_android
{
    struct PackGame
    {
        const char *id;      // the pack's `game`, and in its library's name: lib<id>_game.so
        const char *elfSha1; // the executable its code was recompiled from
        const char *disc;    // that disc, for a message
    };

    // Where the pack is: SA_PACK_PATH (SAActivity sets it), else $SA_APP_DIR/pack/lib<id>_game.so.
    std::string gamePackPath(const PackGame &game);

    // dlopen()s the pack at `path`, checks it (format, the runtime's ABI id, the game, the executable's sha1) and hands
    // its function table to the runtime. False with `error` (for the player) when it can't be used; the
    // pack stays loaded once it passed (it is the game's code until the process ends).
    bool loadGamePack(const std::string &path, const PackGame &game, std::string &error);

    // The loaded pack (null: none yet), and a symbol its library exports (null: none), for what a game's pack has besides the table
    const sa_pack::Info *loadedPack();
    void *packSymbol(const char *name);
}
