// [android] The runtime side of the game pack (pack_abi.h): libmain.so has no recompiled code of its own; it opens the
// pack the player prepared on their computer and imported into the app, checks it, and attaches its function table.
#include "android/pack_loader.h"
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)

#include "android/pack_abi.h"

#include "ps2_runtime.h"

#include <dlfcn.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

#ifndef SA_PACK_ABI
#error "SA_PACK_ABI: the runtime interface id (CMakeLists.txt)"
#endif

static_assert(std::is_same_v<sa_pack::GuestFunction, PS2Runtime::RecompiledFunction>, "pack_abi.h: the guest function type");

namespace
{
    const sa_pack::Info *g_pack = nullptr;
    void *g_library = nullptr;
}

namespace sa_android
{
    std::string gamePackPath(const PackGame &game)
    {
        if (const char *p = sa_env::nonEmpty("SA_PACK_PATH"))
            return p;
        const char *app = sa_env::nonEmpty("SA_APP_DIR");
        return std::string(app ? app : ".") + "/pack/lib" + game.id + "_game.so";
    }

    bool loadGamePack(const std::string &path, const PackGame &game, std::string &error)
    {
        if (g_pack)
            return true;
        struct stat st{};
        if (::stat(path.c_str(), &st) != 0)
        {
            error = "Pack missing: prepare it on your PC.\n\nThe game's code is recompiled from your own disc on a "
                    "computer (the launcher's \"Prepare Android pack\", or python3 tools/android.py pack) - a phone "
                    "can't compile it. Then import the pack in this app (Disc > Import game pack).";
            return false;
        }
        std::fprintf(stderr, "[pack] opening %s (%.1f MB)\n", path.c_str(), double(st.st_size) / 1e6);
        // RTLD_NOW: a symbol the runtime no longer has is a clear error here, not a crash in the middle of a mission
        void *lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!lib)
        {
            const char *why = dlerror();
            error = std::string("The game pack can't be loaded: ") + (why ? why : "unknown error") +
                    "\n\nIt was probably prepared with another version of the source than this app: prepare it again.";
            return false;
        }
        const auto entry = reinterpret_cast<sa_pack::InfoFn>(dlsym(lib, sa_pack::kEntrySymbol));
        const sa_pack::Info *info = entry ? entry() : nullptr;
        // the disc is looked at here (after the rest is known to be readable): sa_pack::check's own text names San Andreas
        std::string why = sa_pack::check(info, SA_PACK_ABI, game.id, info && info->elfSha1 ? info->elfSha1 : "");
        if (why.empty() && std::strcmp(info->elfSha1, game.elfSha1) != 0)
            why = std::string("the pack was not made from ") + game.disc + ": its executable is " + info->elfSha1;
        if (!why.empty())
        {
            // not closed: its static initialisers already ran (the VU1 microprograms register themselves with the
            // runtime); the game does not start, and the process ends with it. The app checks pack.json before it
            // gets here (the launcher's import, launcher/model/pack_status.cpp), so this is the second line of defence.
            error = "The game pack can't be used: " + why + ".";
            return false;
        }
        ps2xAttachGameTable(info->table, info->tableBase, info->tableEnd, info->tableSlots);
        g_pack = info;
        g_library = lib;
        size_t count = 0;
        for (uint32_t i = 0; i < info->tableSlots; ++i)
            count += info->table[i] != nullptr ? 1u : 0u;
        std::fprintf(stderr, "[pack] loaded: %s, executable sha1 %s, source %s, %zu entry points in [0x%x, 0x%x), overlays %s\n",
                     info->abi, info->elfSha1, info->source ? info->source : "?", count, info->tableBase, info->tableEnd,
                     info->overlaysInstall ? "yes" : "no");
        return true;
    }

    const sa_pack::Info *loadedPack() { return g_pack; }
    // dup-ok: this platform's loaded pack; src/ios/game_pack.cpp has the iPhone's, and no app has both
    void *packSymbol(const char *name) { return g_library ? dlsym(g_library, name) : nullptr; }
}
