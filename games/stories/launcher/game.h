// What the launcher knows about GTA Stories: two cities, a disc each (launcher/core/game.h, which includes this file:
// LAUNCHER_GAME=stories).
#pragma once

#include "../common/known_games.h" // the two discs

namespace core
{
    inline constexpr Title kTitles[] = {
        {vcs::disc::kGameLcs.id, "Liberty City Stories", "lcs", "GTA: Liberty City Stories", "v1.01", vcs::disc::kGameLcs.elfName,
         vcs::disc::kGameLcs.elfSha1, "GTA: Liberty City Stories - USA (SLUS-21423) v1.01", "liberty city stories",
         TR_NOOP("No Liberty City Stories .iso found yet."), "Grand Theft Auto - Liberty City Stories (USA).iso", "LCS_ISO", "lcs", "LCS", Face::Liberty,
         "userdata-lcs", "GTAStoriesRecompiled-lcs-pack.storiespack", "BASLUS-21423", "BASLUS-21423GTA30001", "GTALCS", "#", "game/lcs/libvcs_game.so"},
        {vcs::disc::kGameVcs.id, "Vice City Stories", "vcs", "GTA: Vice City Stories", "v1.00", vcs::disc::kGameVcs.elfName,
         vcs::disc::kGameVcs.elfSha1, vcs::disc::kTitle, "vice city stories",
         TR_NOOP("No Vice City Stories .iso found yet."), "Grand Theft Auto - Vice City Stories (USA).iso", "VCS_ISO", "", "VCS", Face::Vice,
         "userdata", "GTAStoriesRecompiled-vcs-pack.storiespack", "BASLUS-21590", "BASLUS-21590GTA40001", "GTAVCS", "#", "game/vcs/libvcs_game.so"}};
    inline constexpr Game kGame = {
        .id = "stories", .eyebrow = "GRAND THEFT AUTO", .name = "GTA Stories Recompiled", .owned = "Grand Theft Auto", .settingsKey = "F2",
        .settingsFile = "vcs.ini", .isoFile = "vcs.ini", .skipMoviesEnv = "VCS_SKIP_MOVIES", .dataFolder = "GTAStoriesRecomp",
        .dataEnv = "VCS_DATA_DIR", .brandFont = true, .phonePlayOnly = false, .namesOtherDiscs = true, .gamePages = false,
        .launcher = "GTAStoriesLauncher", .desktopEntry = "gta-stories-launcher.desktop", .guide = "games/stories/docs/PLAYERS_GUIDE.md", .modsGuide = "games/stories/docs/PLAYERS_GUIDE.md",
        .scansDesktop = true, .toolsFolder = "games/stories/tools", .eventPrefix = "@vcs ", .progressEnv = "VCS_PROGRESS",
        .buildFolder = "build/stories", .buildEnv = "VCS_BUILD_DIR", .buildPointer = "games/stories/.vcs-build-dir",
        .versionFile = "games/stories/VERSION", .photos = false, .slotEnv = "VCS_LOAD_SLOT", .settingsDump = true, .phoneApp = true, .phoneApk = "GTA-Stories-Recompiled-{0}-android.apk",
        .phoneBuild = "build/stories/android", .packFile = "GTAStoriesRecompiled-vcs-pack.storiespack", .iosBuild = "build/stories/ios", .iosApp = "GTAStoriesRecompiled.app", .iosShell = true, .shortName = "GTA Stories Recompiled",
        .toolKeys = "screenshot bugshot record", .updateRepo = "batinium/gta-stories-recompiled"};
}
