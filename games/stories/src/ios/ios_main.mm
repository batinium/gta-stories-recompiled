// [ios] The app's entry point (docs/IOS.md). SDL's UIKit app delegate calls SDL_main (this file's main, renamed by SDL_main.h) on the
// main thread once the app has launched. main.cpp's main is compiled as vcs_game_main on iOS (ios.cmake).
//
// One app, two games: this executable is the runtime; each game's recompiled code is a pack in the bundle's Frameworks/
// (src/ios/game_pack.h), loaded once the player has chosen the game. Order: folders and the log, env.txt, the launcher (game, disc,
// Play), the game's pack, then the game with the disc as argv[1]. vcs.ini, logs and screenshots go to Documents (VCS_APP_DIR: the
// bundle itself is read-only); saves and caches to Library/Application Support/GTAStoriesRecomp/<VCS|LCS> (HOME is the app's container).
//
// env.txt test switches: VCS_IOS_DISC (a disc: skip the launcher; its game is found from the disc, or VCS_IOS_GAME),
// VCS_IOS_GAME=vcs|lcs (the game the launcher shows first, and plays with VCS_IOS_AUTOPLAY), VCS_IOS_AUTOPLAY=1.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "game/known_games.h" // the games: their boot executables, their titles

#include "game/env_alias.h"
#include "ios/game_pack.h"
#include "ios/ios_app.h"
#include "ios/ios_stories.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#import <Foundation/Foundation.h>

int vcs_game_main(int argc, char *argv[]);

namespace
{
    std::string g_gameId = "vcs";

    // The launcher turns every way the plist allows
    constexpr const char *kOrientations = "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown";

    // The games, and whether this app holds each one's pack
    std::vector<vcs_ios::LauncherGame> knownGames()
    {
        std::vector<vcs_ios::LauncherGame> games;
        for (const vcs::disc::KnownGame *known : vcs::disc::kKnownGames)
        {
            vcs_ios::LauncherGame g;
            g.id = known->id;
            g.title = known->title;
            g.elfName = known->elfName;
            g.built = sa_ios::hasPack(g.id);
            games.push_back(g);
        }
        return games;
    }

    // The game last played (kept across starts), first in the launcher
    std::string lastGamePath() { return sa_ios::supportDir() + "/last-game"; }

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

namespace vcs_android
{
    // main.cpp (PS2X_SPLIT_RUNTIME) asks which game's code is loaded; "vcs" before one is
    const char *loadedGameId() { return g_gameId.c_str(); }
}

int main(int argc, char *argv[])
{
    (void)argc;
    sa_ios::startLog();
    std::fprintf(stderr, "[ios] app start; documents %s\n", sa_ios::documentsDir().c_str());
    setenv("VCS_APP_DIR", sa_ios::documentsDir().c_str(), 1);
    sa_ios::loadEnvFile();
    vcs::env_alias::applyAll(); // the VCS_ switches under the names the shared code reads
    std::fprintf(stderr, "[ios] memory available to the app: %.0f MB; free storage %.1f GB\n", sa_ios::availableMemoryMb(),
                 sa_ios::freeDiskGb());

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
        disc = forced[0] == '/' ? std::string(forced) : sa_ios::documentsDir() + "/" + forced; // a name: in Documents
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

    std::string error;
    if (!sa_ios::loadPack(gameId, error))
    {
        showError(error);
        return 1;
    }
    g_gameId = gameId;
    // the game's window is made next: landscape, the default, until display.orientation is read and says otherwise
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");

    std::string exe = argv && argv[0] ? argv[0] : "GTAStoriesRecompiled";
    char *gameArgv[] = {exe.data(), disc.data(), nullptr};
    const int code = vcs_game_main(2, gameArgv);
    std::fprintf(stderr, "[ios] game exit %d\n", code);
    // iOS apps don't quit themselves; the game ending (Quit in its menu) ends the process, as the user asked for it
    std::exit(code);
}
