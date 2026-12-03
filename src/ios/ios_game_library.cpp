// [ios] Loading a game's library into the runtime (docs/IOS.md "One app, two games"). The app holds the runtime only;
// each game's recompiled code is a dylib in the app bundle (Frameworks/libvcs_game_<game>.dylib), built on the player's Mac
// in the same build step as the app and signed with it - which is what lets iOS run it. Android's counterpart is
// src/android/game_library.cpp (same stamp, same table hand-over); this one dlopens by path and reads the stamp as a symbol.
// It also answers main.cpp's game() (vcs_android::loadedGameId): which game was loaded.
#include "ios/ios_game_library.h"

#include "android/game_abi.h"
#include "ps2_runtime.h"

#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#define VCS_STR2(x) #x
#define VCS_STR(x) VCS_STR2(x)

namespace
{
    std::string g_gameId = "vcs";
}

namespace vcs_android
{
    // main.cpp (PS2X_SPLIT_RUNTIME) asks which game's code is loaded; "vcs" before one is
    const char *loadedGameId() { return g_gameId.c_str(); }
}

namespace vcs_ios
{
    std::string libraryName(const char *gameId) { return std::string("libvcs_game_") + gameId + ".dylib"; }

    bool loadGameLibrary(const char *path, const char *gameId, std::string &error)
    {
        // RTLD_NOW: a runtime symbol the library needs and the app doesn't export fails here, named in the message,
        // not later in the middle of the game
        void *handle = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
        if (!handle)
        {
            const char *why = dlerror();
            error = std::string("The game code can't be loaded: ") + (why ? why : "unknown error") +
                    " (build the app again: python3 tools/ios.py build)";
            return false;
        }
        const char *stamp = static_cast<const char *>(dlsym(handle, "vcs_game_library_stamp"));
        std::fprintf(stderr, "[game-library] %s: %s\n", path, stamp ? stamp : "(no stamp)");
        const size_t prefix = std::strlen(VCS_GAME_STAMP_PREFIX);
        if (!stamp || std::strncmp(stamp, VCS_GAME_STAMP_PREFIX, prefix) != 0)
        {
            error = "This is not a game library for this app (no interface stamp): build the app again.";
            return false;
        }
        const int abi = std::atoi(stamp + prefix);
        if (abi != VCS_GAME_ABI)
        {
            error = "The game code was built for another version of the app (interface " + std::to_string(abi) +
                    ", this app has " VCS_STR(VCS_GAME_ABI) "): build the app again.";
            return false;
        }
        const char *tag = std::strstr(stamp, " " VCS_GAME_STAMP_GAME);
        const std::string stampGame = tag ? std::string(tag + 1 + std::strlen(VCS_GAME_STAMP_GAME)) : std::string("vcs");
        if (stampGame != gameId)
        {
            error = "The game code in the app is " + stampGame + "'s, not " + gameId + "'s: build the app again.";
            return false;
        }
        auto *table = static_cast<PS2Runtime::RecompiledFunction *>(dlsym(handle, "g_ps2RecompiledFunctionTable"));
        const auto *base = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableBase"));
        const auto *end = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableEnd"));
        const auto *slots = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableSlotCount"));
        if (!table || !base || !end || !slots)
        {
            error = "The game code has no function table: build the app again.";
            return false;
        }
        ps2xAttachGameTable(table, *base, *end, *slots);
        g_gameId = gameId;
        std::fprintf(stderr, "[game-library] %s loaded: table 0x%x-0x%x, %u slots\n", gameId, *base, *end, *slots);
        return true;
    }
}
