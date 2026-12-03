// [ios] The iOS app shell (docs/IOS.md): folders in the app's container, the disc the player picked, the launcher screen
// shown before the game, the log. Everything here is UIKit / Foundation behind plain C++; only src/ios includes it.
// Adapted from gta-sa-ps2-recomp's src/ios/ios_app.h (same author, GPL-3.0).
#pragma once

#include <string>
#include <vector>

#ifdef __OBJC__
@class NSURL;
#endif

namespace vcs_ios
{
    // The app's Documents folder (shown in the Files app: a disc image, vcs.ini, env.txt, logs/) and its private data
    // folder (Library/Application Support: the disc bookmark). Created when missing.
    std::string documentsDir();
    std::string supportDir();

    // stdout and stderr copied to Documents/logs/game.log (and still to the console: tools/ios.py run --console).
    void startLog();

    // Documents/env.txt: one NAME=value a line, set before the game starts (as Android's env.txt).
    void loadEnvFile();

    // The memory the system lets this process use before it is ended (os_proc_available_memory), in MB; logged at start
    // (docs/IOS.md "Memory").
    double availableMemoryMb();
    // Free space on the device's storage (where Documents is), in GB; logged at start (a disc copy needs 4.5 GB).
    double freeDiskGb();

    // The picked disc of a game ("vcs", "lcs"), kept as a security-scoped bookmark in Library/Application Support/
    // GTAStoriesRecomp (Objective-C++ only), one per game. resolveDiscBookmark() starts access to what it points at and
    // returns it (nil: no disc was picked for that game, or it is gone); the access stays open until the app ends, as the
    // game reads the disc all that time.
#ifdef __OBJC__
    NSURL *resolveDiscBookmark(const std::string &gameId);
    bool saveDiscBookmark(const std::string &gameId, NSURL *url);
#endif
    std::string discBookmarkPath(const std::string &gameId);
    void forgetDiscBookmark(const std::string &gameId);

    // The games the launcher offers (disc/known_games.h), and whether this app has each one's code.
    struct LauncherGame
    {
        std::string id;        // "vcs", "lcs"
        std::string title;
        std::string elfName;   // the boot executable the disc must hold (SLUS_215.90, SLUS_214.23)
        bool built = false;    // Frameworks/libvcs_game_<id>.dylib is in the bundle
        std::string reason;    // when not built: why, in words (tools/ios.py says it in the Info.plist's VCSGames)
    };

    // Which known game a disc image is (its boot executable is on it), "" when none: the check VCS_IOS_DISC uses.
    std::string detectGame(const std::string &discPath);

    // The launcher, shown before the game in the app's window (ios_launcher.mm: a UIKit screen): a game switch (Vice City
    // Stories / Liberty City Stories), each with its own disc (picked and kept as a bookmark, or found in Documents), the
    // disc's check, and Play. `initialGame` is the one shown first (the last played one). `autoplay` (VCS_IOS_AUTOPLAY, a
    // test switch in env.txt) presses Play when that game is built and its disc usable. Returns true with the game and the
    // disc's path when Play was chosen, false when the app should end. SDL must be initialised (video); the launcher's
    // window is gone when this returns, and the game makes its own.
    bool runLauncher(const std::vector<LauncherGame> &games, const std::string &initialGame, bool autoplay,
                     std::string &chosenGame, std::string &discPath);
}
