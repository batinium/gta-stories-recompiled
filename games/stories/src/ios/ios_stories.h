// [ios] Stories' part of the app shell: its two games and the launcher shown before them. The folders, the log, env.txt, the disc's
// bookmark and the game pack are the shared src/ios.
#pragma once

#include <string>
#include <vector>

namespace vcs_ios
{
    // The games the launcher offers (common/known_games.h), and whether this app has each one's pack.
    struct LauncherGame
    {
        std::string id;      // "vcs", "lcs"
        std::string title;
        std::string elfName; // the boot executable the disc must hold (SLUS_215.90, SLUS_214.23)
        bool built = false;  // its library is in the bundle's Frameworks/
    };

    // Which known game a disc image is (its boot executable is on it), "" when none
    std::string detectGame(const std::string &discPath);

    // The launcher, shown before the game in the app's window (ios_launcher.mm: a UIKit screen): a game switch, each game with its own
    // disc (picked and kept as a bookmark, or found in Documents), the disc's check, and Play. `initialGame` is shown first (the last
    // played one). `autoplay` (VCS_IOS_AUTOPLAY, a test switch in env.txt) presses Play when that game can be played. Returns true with
    // the game and the disc's path when Play was chosen, false when the app should end. SDL must be initialised (video); the
    // launcher's window is gone when this returns, and the game makes its own.
    bool runLauncher(const std::vector<LauncherGame> &games, const std::string &initialGame, bool autoplay,
                     std::string &chosenGame, std::string &discPath);
}
