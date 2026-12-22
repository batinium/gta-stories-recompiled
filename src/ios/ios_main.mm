// [ios] The app's entry point (docs/IOS.md), the same for every game on the shared shell; what a game adds is in ios_game.h. SDL's
// UIKit app delegate calls SDL_main (this file's main, renamed by SDL_main.h) on the main thread once the app has launched. The
// game's main.cpp has its main under another name on iOS (its ios.cmake), so the desktop entry point stays as it is.
//
// Order: folders and the log, env.txt, the launcher (disc, Play), the game's pack from the bundle's Frameworks/ (game_pack.h), then
// the game with the disc as argv[1]. The game's settings, logs and reports go to Documents (SA_APP_DIR: the bundle itself is
// read-only); caches and private data to Library/Application Support (HOME is the app's container).
#include <SDL3/SDL.h>
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include <SDL3/SDL_main.h>

#include "ios/game_pack.h"
#include "ios/ios_app.h"
#include "ios/ios_game.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
    // The launcher and the game turn every way (docs/IOS.md "Orientations"): the game's renderer, HUD, menus and touch
    // controls follow the window live (docs/CONTROLS.md "Turning the device"), and so do iPad Split View / Stage Manager.
    constexpr const char *kOrientations = "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown";

    // for the player, before Play: the app came without the code made from a disc
    constexpr const char *kNoPack = "This app has no game pack yet. Make one from your own disc on a computer, put it into the app's .ipa "
                                    "and install that (docs/SIDELOAD.md).";
}

int main(int argc, char *argv[])
{
    (void)argc;
    const sa_ios::Game &game = host::iosApp();
    sa_ios::startLog();
    std::fprintf(stderr, "[ios] app start; documents %s\n", sa_ios::documentsDir().c_str());
    setenv("SA_APP_DIR", sa_ios::documentsDir().c_str(), 1);
    sa_ios::loadEnvFile();
    if (game.prepare)
        game.prepare();
    std::fprintf(stderr, "[ios] memory available to the app: %.0f MB; free storage %.1f GB\n", sa_ios::availableMemoryMb(),
                 sa_ios::freeDiskGb());

    // SDL's iOS behaviour: every orientation, for the launcher and the game, the home
    // indicator hidden (a first swipe only shows it), no idle sleep while playing, sound plays with the silent switch on
    SDL_SetHint(SDL_HINT_ORIENTATIONS, kOrientations);
    SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback");

    std::string disc;
    if (const char *forced = sa_env::nonEmpty("SA_IOS_DISC")) // env.txt: skip the launcher (tests)
        disc = forced[0] == '/' ? std::string(forced) : sa_ios::documentsDir() + "/" + forced; // a name: in Documents
    else
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
        {
            std::fprintf(stderr, "[ios] SDL_Init: %s\n", SDL_GetError());
            return 1;
        }
        const bool pack = sa_ios::hasPack(game.id);
        std::fprintf(stderr, "[ios] game pack: %s\n", pack ? "in the app" : "none");
        if (!sa_ios::runLauncher(disc, game.discEnv, pack ? nullptr : kNoPack))
        {
            std::fprintf(stderr, "[ios] launcher closed\n");
            SDL_Quit();
            return 0;
        }
    }
    std::fprintf(stderr, "[ios] disc: %s\n", disc.c_str());

    std::string error;
    if (!sa_ios::loadPack(game.id, error) || (game.attach && !game.attach(error)))
    {
        std::fprintf(stderr, "[ios] %s\n", error.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, game.name, error.c_str(), nullptr);
        return 1;
    }
    SDL_SetHint(SDL_HINT_ORIENTATIONS, kOrientations); // the game's window is made next, free to turn

    std::string exe = argv && argv[0] ? argv[0] : game.id;
    char *gameArgv[] = {exe.data(), disc.data(), nullptr};
    const int code = game.main(2, gameArgv);
    std::fprintf(stderr, "[ios] game exit %d\n", code);
    // iOS apps don't quit themselves; the game ending (Quit in its menu) ends the process, as the user asked for it
    std::exit(code);
}
