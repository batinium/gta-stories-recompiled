// What the launcher calls things on each OS, in one place: the binaries, the file manager, folder separators in text.
#pragma once

#include "core/game.h"

#include <string>

namespace launcher::os
{
#if defined(__ANDROID__)
    constexpr bool kAndroid = true;
#else
    constexpr bool kAndroid = false;
#endif
#if defined(__APPLE__)
    constexpr bool kMac = true;
#else
    constexpr bool kMac = false;
#endif
#ifdef _WIN32
    constexpr bool kWindows = true;
    constexpr const char *kFileManager = "Explorer";
    constexpr const char *kTools = "tools\\";
#elif defined(__APPLE__)
    constexpr bool kWindows = false;
    constexpr const char *kFileManager = "Finder";
    constexpr const char *kTools = "tools/";
#else
    constexpr bool kWindows = false;
    constexpr const char *kFileManager = "Files";
    constexpr const char *kTools = "tools/";
#endif

    inline std::string exeName(const char *program) { return std::string(program) + (kWindows ? ".exe" : ""); }
    // this launcher's own file, and what its shortcut on the Desktop is called
    inline std::string launcherExe() { return std::string(core::kGame.launcher) + (kWindows ? ".exe" : kMac ? ".app" : ""); }
    inline std::string shortcutName()
    {
        return kWindows ? std::string(core::kGame.name) + ".lnk" : kMac ? std::string(core::kGame.name) : std::string(core::kGame.desktopEntry);
    }
    // the built game as the player sees it in messages ("build/sa")
    inline std::string buildGame()
    {
        const std::string program = exeName(core::openTitle().program);
        return kWindows ? "build\\" + program : "build/" + program;
    }
}
