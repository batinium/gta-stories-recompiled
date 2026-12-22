// [android] The game's entry point in libmain.so, the same for every game; what a game adds is in android_game.h. SDL's Java activity (SAActivity) calls SDL_main with the arguments it
// chose (argv[1] = the player's disc as /proc/self/fd/N). The game's main.cpp has its main under another name on Android
// (CMakeLists.txt, games/<game>/android.cmake), so the desktop entry point stays as it is.
//
// The APK's libmain.so has no code from the disc: the recompiled game is the game pack (pack_abi.h), opened here before
// the game starts (SA_ANDROID_SPLIT). The old personal build (tools/android.py build --personal) links the recompiled
// code into libmain.so instead; such an APK is for the player's own phone only.
#include <SDL3/SDL_main.h>
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include "util/kv.h" // sa_util::forEachEnvTxtLine

#include "android/android_game.h"
#include "android/android_log.h"
#include "android/device_status.h"
#include "android/pack_loader.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
    // Switches for A/B runs on the phone (the desktop takes them from the environment): files/env.txt, one NAME=value a
    // line (# comments), set before the game starts. A name already in the environment (SAActivity's) is kept. Logged.
    void loadEnvFile()
    {
        const char *app = sa_env::nonEmpty("SA_APP_DIR");
        const std::string path = std::string(app ? app : ".") + "/env.txt";
        sa_util::forEachEnvTxtLine(path, [](const std::string &, const std::string &name, const std::string &value) {
            if (sa_env::isSet(name.c_str()))
            {
                std::fprintf(stderr, "[android] env.txt: %s already set, kept\n", name.c_str());
                return;
            }
            setenv(name.c_str(), value.c_str(), 1);
            std::fprintf(stderr, "[android] env.txt: %s\n", sa_env::forReport((name + "=" + value).c_str()).c_str()); // without another player's address
        });
    }
}

int main(int argc, char *argv[]) // SDL_main.h renames this SDL_main, the symbol the activity looks up
{
    static const sa_android::Game &game = host::androidApp();
    sa_android::setAppTexts(game.texts);
    sa_android::redirectStdioToLogcat("sa");
    sa_android::setLineHook([](const char *line, size_t n) {
        if (game.logLine)
            game.logLine(line, n);
        sa_android::noteErrorLine(line, n);   // the reason, should the game give up (device_status.h)
    });
    std::fprintf(stderr, "[android] game start, %d argument(s)%s%s\n", argc - 1, argc > 1 ? ": " : "", argc > 1 ? argv[1] : "");
    loadEnvFile();
    if (game.prepare)
        game.prepare();
    // no frame shown for a long time: a message with what is known instead of a black screen (device_status.h)
    sa_android::startBlackScreenWatchdog();
#if defined(SA_ANDROID_SPLIT)
    {
        std::string error;
        if (!sa_android::loadGamePack(sa_android::gamePackPath(game.pack), game.pack, error) || (game.attach && !game.attach(error)))
        {
            sa_android::startFailed("The game pack could not be loaded", error); // the launcher shows it
            return 2;
        }
    }
#endif
    const int code = game.main(argc, argv);
    std::fprintf(stderr, "[android] game exit %d\n", code);
    sa_android::gameEnded(code);
    return code;
}
