// [offline] See offline.h. The design comes from the SA fork of this launcher (GPL-3.0, gothamor's launcher lineage).
#include "model/offline.h"

#include "model/system.h"
#include "model/tasks.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace fs = std::filesystem;

namespace launcher::offline
{
    const char *platformName()
    {
#if defined(_WIN32)
        return "windows";
#elif defined(__APPLE__)
        return "macos";
#elif defined(__aarch64__)
        return "linux-aarch64";
#else
        return "linux-x86_64";
#endif
    }

    bool usedHere(const EntryData &e)
    {
        std::istringstream words(e.platforms);
        for (std::string w; words >> w;)
            if (w == platformName())
                return true;
        return false;
    }

    Dirs dirsFor(const App &app)
    {
        Dirs d;
        // tools/toolchain.py TOOLS_DIR: the build folder's build-tools (build/ for every game: LCS shares VCS's)
        d.tools = app.build / "build-tools";
        // tools/preflight.py toolchain_dir: VCS_ANDROID_TOOLCHAIN, else ~/.vcs-toolchain (Windows: %USERPROFILE%)
        fs::path toolchain;
        if (const char *given = std::getenv("VCS_ANDROID_TOOLCHAIN"); given && *given)
            toolchain = pathFrom(given);
        else
        {
#ifdef _WIN32
            const char *home = std::getenv("USERPROFILE");
#else
            const char *home = std::getenv("HOME");
#endif
            toolchain = (home && *home ? pathFrom(home) : fs::path()) / ".vcs-toolchain";
        }
        d.downloads = toolchain / "downloads";
        d.deps = app.root / "deps";
        return d;
    }

    const fs::path &dirOf(const Dirs &dirs, const EntryData &e)
    {
        if (!std::strcmp(e.folder, "downloads"))
            return dirs.downloads;
        if (!std::strcmp(e.folder, "deps"))
            return dirs.deps;
        return dirs.tools;
    }

    State stateOf(const EntryData &e, const Dirs &dirs)
    {
        std::error_code ec;
        const fs::path &dir = dirOf(dirs, e);
        if (!std::strcmp(e.kind, "deps"))
            return fs::is_regular_file(dir / e.marker, ec) ? State::Present : State::Missing;
        if (fs::is_regular_file(dir / pathFrom(e.filename), ec))
            return State::Present;
        if (*e.marker && fs::exists(dir / pathFrom(e.marker), ec))
            return State::Unpacked;
        return State::Missing;
    }

    const char *stateText(State s)
    {
        return s == State::Present ? "There" : s == State::Unpacked ? "Used" : "Missing";
    }

    bool looksBlocked(const std::string &code, const std::string &message)
    {
        if (code == "download_failed" || code == "no_cmake" || code == "no_ninja" || code == "no_clang")
            return true;
        std::string t = message;
        for (char &c : t)
            c = char(std::tolower((unsigned char)c));
        for (const char *word : {"certificate", "ssl", "proxy", "timed out", "timeout", "name or service", "getaddrinfo",
                                 "connection refused", "connection reset", "could not resolve", "unreachable", "blocked", "403", "407"})
            if (t.find(word) != std::string::npos)
                return true;
        return false;
    }

    std::vector<const EntryData *> entriesHere()
    {
        std::vector<const EntryData *> out;
        for (int i = 0; i < kEntryCount; ++i)
            if (usedHere(kEntries[i]))
                out.push_back(&kEntries[i]);
        return out;
    }
}
