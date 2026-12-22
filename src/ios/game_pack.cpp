// [ios] See game_pack.h.
#include "ios/game_pack.h"

#include "ps2_runtime.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <limits.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    // the value of `name=` in the stamp, "" without it
    std::string stampField(const std::string &stamp, const char *name)
    {
        const std::string key = std::string(" ") + name + "=";
        const size_t at = stamp.find(key);
        if (at == std::string::npos)
            return {};
        const size_t from = at + key.size();
        return stamp.substr(from, stamp.find(' ', from) - from);
    }

    void *g_handle = nullptr;

    std::string checkStamp(const char *raw, const std::string &gameId)
    {
        const std::string stamp = raw ? raw : "";
        if (stamp.rfind(RECOMP_PACK_STAMP_PREFIX, 0) != 0 ||
            std::atoi(stamp.c_str() + std::strlen(RECOMP_PACK_STAMP_PREFIX)) != RECOMP_PACK_FORMAT)
            return "This is not a game pack this app can read. Make the pack again with the version of the project this app came from.";
        const std::string abi = stampField(stamp, "abi"), game = stampField(stamp, "game");
        if (abi != RECOMP_PACK_STR(RECOMP_PACK_ABI))
            return "The game pack was made for another version of the app (interface " + abi + ", this app has " RECOMP_PACK_STR(RECOMP_PACK_ABI) "). Make the pack again.";
        if (game != gameId)
            return "The game pack is for " + game + ", not " + gameId + ". Make the pack again.";
        if (stampField(stamp, "layout") != RECOMP_PACK_LAYOUT)
            return "The game pack has the game's tables in other places than this app expects. Convert the disc and make the pack again.";
        if (stampField(stamp, "headers") != RECOMP_PACK_HEADERS)
            std::fprintf(stderr, "[game-pack] made with other headers than this app (" RECOMP_PACK_HEADERS "), same interface: going on\n");
        return {};
    }
}

namespace sa_ios
{
    std::string packLibraryName(const std::string &gameId) { return "librecomp_game_" + gameId + ".dylib"; }

    std::string packLibraryPath(const std::string &gameId)
    {
        char path[PATH_MAX] = {};
        if (CFURLRef url = CFBundleCopyPrivateFrameworksURL(CFBundleGetMainBundle()))
        {
            CFURLGetFileSystemRepresentation(url, true, reinterpret_cast<UInt8 *>(path), sizeof(path));
            CFRelease(url);
        }
        return std::string(path) + "/" + packLibraryName(gameId);
    }

    bool hasPack(const std::string &gameId)
    {
        struct stat st;
        return stat(packLibraryPath(gameId).c_str(), &st) == 0;
    }

    bool loadPack(const std::string &gameId, std::string &error)
    {
        const std::string path = packLibraryPath(gameId);
        // RTLD_NOW: a runtime symbol the library needs and the app doesn't have fails here, named in the message, not in the game
        void *handle = dlopen(path.c_str(), RTLD_NOW | RTLD_GLOBAL);
        if (!handle)
        {
            const char *why = dlerror();
            error = std::string("The game pack can't be loaded: ") + (why ? why : "unknown error");
            return false;
        }
        const char *stamp = static_cast<const char *>(dlsym(handle, "recomp_game_stamp"));
        std::fprintf(stderr, "[game-pack] %s: %s\n", path.c_str(), stamp ? stamp : "(no stamp)");
        error = checkStamp(stamp, gameId);
        if (!error.empty())
            return false;
        auto *table = static_cast<PS2Runtime::RecompiledFunction *>(dlsym(handle, "g_ps2RecompiledFunctionTable"));
        const auto *base = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableBase"));
        const auto *end = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableEnd"));
        const auto *slots = static_cast<const uint32_t *>(dlsym(handle, "g_ps2RecompiledFunctionTableSlotCount"));
        if (!table || !base || !end || !slots)
        {
            error = "The game pack has no function table. Make the pack again.";
            return false;
        }
        g_handle = handle;
        ps2xAttachGameTable(table, *base, *end, *slots);
        std::fprintf(stderr, "[game-pack] %s loaded: table 0x%x-0x%x, %u slots\n", gameId.c_str(), *base, *end, *slots);
        return true;
    }

    // dup-ok: this platform's loaded pack; src/android/pack_loader.cpp has Android's, and no app has both
    void *packSymbol(const char *name) { return g_handle ? dlsym(g_handle, name) : nullptr; }
}
