// [offline] The files the build downloads, for the Manual setup page: which ones this system uses, the folder each goes in and
// whether it is there (a file-system check only: no hashing; `python tools/offline_kit.py status --full` checks the SHA-256).
// The list is generated from the pins the build tools use (offline_data.h, tools/offline_kit.py gen). The design comes from the
// SA fork of this launcher (GPL-3.0, gothamor's launcher lineage).
#pragma once

#include "model/offline_data.h"

#include <filesystem>
#include <string>
#include <vector>

namespace launcher
{
    class App;
}

namespace launcher::offline
{
    // the platform names the entries use: windows, macos, linux-x86_64, linux-aarch64
    const char *platformName();
    bool usedHere(const EntryData &e);

    struct Dirs
    {
        std::filesystem::path tools;     // <build>/build-tools: where tools/toolchain.py looks (and unpacks CMake, Ninja, llvm-mingw)
        std::filesystem::path downloads; // ~/.vcs-toolchain/downloads: the phone's tools (tools/toolchain_fetch.py)
        std::filesystem::path deps;      // <source>/deps: the libraries
    };
    // the folders as the build tools see them for this app (its build folder; VCS_ANDROID_TOOLCHAIN)
    Dirs dirsFor(const App &app);
    const std::filesystem::path &dirOf(const Dirs &dirs, const EntryData &e);

    enum class State
    {
        Missing,
        Present,  // the file (or the libraries' manifest.json) is in its folder
        Unpacked, // used already: what it unpacks to is there and the file is not
    };
    State stateOf(const EntryData &e, const Dirs &dirs);
    const char *stateText(State s);
    // every entry used on this system, in the list's order
    std::vector<const EntryData *> entriesHere();
    // a failed task whose error looks like a blocked download (code download_failed / no_cmake, or the text names a
    // certificate, proxy, timeout, name resolution or refused connection): the task card then offers "Manual setup"
    bool looksBlocked(const std::string &errorCode, const std::string &errorMessage);
    inline constexpr const char *kCheckCommand = "python tools/offline_kit.py status --full";
}
