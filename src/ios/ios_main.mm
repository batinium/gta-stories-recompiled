// [ios] The app's entry point (docs/IOS.md). SDL's UIKit app delegate calls SDL_main (this file's main, renamed by
// SDL_main.h) on the main thread once the app has launched. main.cpp's main is compiled as vcs_game_main on iOS
// (src/ios/ios.cmake), so the desktop entry point stays as it is. Adapted from gta-sa-ps2-recomp's src/ios/ios_main.mm
// (same author, GPL-3.0).
//
// One app, two games: this executable is the runtime; each game's recompiled code is a dylib in the bundle's Frameworks/
// (libvcs_game_<game>.dylib, built and signed with the app on the player's Mac), loaded by path once the player has
// chosen the game in the launcher (ios_game_library.cpp). Order: folders and the log, env.txt, the launcher (game, disc,
// Play), the game's library, then the game with the disc as argv[1]. The game's vcs.ini, logs and screenshots go to
// Documents (VCS_APP_DIR, main.cpp's exeDirectory: the bundle itself is read-only); its saves and caches to
// Library/Application Support/GTAStoriesRecomp/<VCS|LCS> (HOME is the app's container).
//
// env.txt test switches: VCS_IOS_DISC (a disc: skip the launcher; its game is found from the disc, or VCS_IOS_GAME),
// VCS_IOS_GAME=vcs|lcs (the game the launcher shows first, and plays with VCS_IOS_AUTOPLAY), VCS_IOS_AUTOPLAY=1.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "disc/known_games.h" // the games: their boot executables, their titles

#include "ios/ios_app.h"
#include "ios/ios_game_library.h"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#import <Foundation/Foundation.h>

int vcs_game_main(int argc, char *argv[]);

namespace
{
    // The launcher and the game turn every way the plist allows; the game's renderer follows the window's size.
    constexpr const char *kOrientations = "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown";

    std::string frameworksDir() { return NSBundle.mainBundle.privateFrameworksPath.UTF8String; }

    // The games and whether this app holds each one's code: the dylib is in Frameworks/. The reason comes from the
    // Info.plist's VCSGames (tools/ios.py writes why a game was left out: no disc given, no generated code).
    std::vector<vcs_ios::LauncherGame> knownGames()
    {
        NSDictionary *notes = [NSBundle.mainBundle objectForInfoDictionaryKey:@"VCSGames"];
        std::vector<vcs_ios::LauncherGame> games;
        for (const vcs::disc::KnownGame *known : vcs::disc::kKnownGames)
        {
            vcs_ios::LauncherGame g;
            g.id = known->id;
            g.title = known->title;
            g.elfName = known->elfName;
            struct stat st;
            g.built = stat((frameworksDir() + "/" + vcs_ios::libraryName(known->id)).c_str(), &st) == 0;
            if (!g.built)
            {
                id note = [notes isKindOfClass:NSDictionary.class] ? notes[@(known->id)] : nil;
                NSString *why = [note isKindOfClass:NSDictionary.class] ? note[@"reason"] : nil;
                g.reason = why ? why.UTF8String
                               : std::string("build the app with this game's disc: python3 tools/ios.py build --game ") + known->id;
            }
            games.push_back(g);
        }
        return games;
    }

    // The game last played (kept across starts), first in the launcher
    std::string lastGamePath() { return vcs_ios::supportDir() + "/last-game"; }

    std::string readLastGame()
    {
        std::string id;
        if (std::FILE *f = std::fopen(lastGamePath().c_str(), "r"))
        {
            char buf[16] = {};
            if (std::fgets(buf, sizeof(buf), f))
                id = buf;
            std::fclose(f);
        }
        while (!id.empty() && (id.back() == '\n' || id.back() == '\r'))
            id.pop_back();
        return id;
    }

    void writeLastGame(const std::string &id)
    {
        if (std::FILE *f = std::fopen(lastGamePath().c_str(), "w"))
        {
            std::fputs(id.c_str(), f);
            std::fclose(f);
        }
    }

    void showError(const std::string &text)
    {
        std::fprintf(stderr, "[ios] %s\n", text.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GTA Stories Recomp", text.c_str(), nullptr);
    }
}

int main(int argc, char *argv[])
{
    (void)argc;
    vcs_ios::startLog();
    std::fprintf(stderr, "[ios] app start; documents %s\n", vcs_ios::documentsDir().c_str());
    setenv("VCS_APP_DIR", vcs_ios::documentsDir().c_str(), 1);
    vcs_ios::loadEnvFile();
    std::fprintf(stderr, "[ios] memory available to the app: %.0f MB; free storage %.1f GB\n", vcs_ios::availableMemoryMb(),
                 vcs_ios::freeDiskGb());

    // SDL's iOS behaviour: every orientation, for the launcher and the game, the home indicator hidden (a first swipe
    // only shows it), no idle sleep while playing, sound plays with the silent switch on
    SDL_SetHint(SDL_HINT_ORIENTATIONS, kOrientations);
    SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback");

    const std::vector<vcs_ios::LauncherGame> games = knownGames();
    const char *wantedEnv = std::getenv("VCS_IOS_GAME"); // env.txt: the game to show / play (tests)
    std::string wanted = wantedEnv ? wantedEnv : "";
    if (!wanted.empty() && !vcs::disc::gameById(wanted.c_str()))
    {
        std::fprintf(stderr, "[ios] VCS_IOS_GAME=%s: not a game (vcs, lcs)\n", wanted.c_str());
        wanted.clear();
    }

    std::string disc, gameId;
    if (const char *forced = std::getenv("VCS_IOS_DISC"); forced && *forced) // env.txt: skip the launcher (tests)
    {
        disc = forced[0] == '/' ? std::string(forced) : vcs_ios::documentsDir() + "/" + forced; // a name: in Documents
        gameId = wanted.empty() ? vcs_ios::detectGame(disc) : wanted;
        if (gameId.empty())
        {
            std::fprintf(stderr, "[ios] %s is not a disc of a known game (and VCS_IOS_GAME is not set)\n", disc.c_str());
            return 1;
        }
    }
    else
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
        {
            std::fprintf(stderr, "[ios] SDL_Init: %s\n", SDL_GetError());
            return 1;
        }
        const std::string first = !wanted.empty() ? wanted : readLastGame();
        const bool autoplay = std::getenv("VCS_IOS_AUTOPLAY") != nullptr; // env.txt: press Play (tests through the launcher)
        const bool play = vcs_ios::runLauncher(games, first, autoplay, gameId, disc);
        if (!play)
        {
            std::fprintf(stderr, "[ios] launcher closed\n");
            SDL_Quit();
            return 0;
        }
    }
    std::fprintf(stderr, "[ios] game %s, disc: %s\n", gameId.c_str(), disc.c_str());
    writeLastGame(gameId);
    setenv("VCS_IOS_PLAYING", gameId.c_str(), 1); // the touch overlay's palette

    // the game's code: dlopen of the dylib signed into this bundle, then the runtime has its function table
    std::string error;
    const std::string library = frameworksDir() + "/" + vcs_ios::libraryName(gameId.c_str());
    if (!vcs_ios::loadGameLibrary(library.c_str(), gameId.c_str(), error))
    {
        showError(error);
        return 1;
    }
    // the game: landscape only (the iPad turned the window to portrait a few seconds after the start, with the picture
    // following the window's shape and the picture cut off; the launcher above keeps every orientation)
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight"); // the game's window is made next

    std::string exe = argv && argv[0] ? argv[0] : "GTAStoriesRecompiled";
    char *gameArgv[] = {exe.data(), disc.data(), nullptr};
    const int code = vcs_game_main(2, gameArgv);
    std::fprintf(stderr, "[ios] game exit %d\n", code);
    // iOS apps don't quit themselves; the game ending (Quit in its menu) ends the process, as the user asked for it
    std::exit(code);
}
