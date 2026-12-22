// "Delete build files": the compiler's own build folders the launcher's builds made inside the build folder (<build>/release: the
// object files, the CMake tree and the link cache of the game's build, and <build>/pgo-gen, the profile run's tree). Nothing the
// game runs from lives there (sa, its DLLs, sa.ini and build_info.json sit at the top of <build>), so the game keeps working; the next
// build compiles everything again. Never touched: the game and launcher, the disc image, saves, settings, mods, packs, captures, logs,
// the downloaded compiler (build-tools), the generated code, anything outside <build>. docs/LAUNCHER.md "Delete build files".
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher::buildclean
{
    // The folders (by name) this may delete, directly inside the build folder.
    const std::vector<std::string> &cleanableNames();

    struct Plan
    {
        std::vector<std::filesystem::path> folders; // the ones that exist, are real folders and resolve to a place inside `build`
        uint64_t bytes = 0;                         // what they hold (links are not followed, not counted)
        std::string problem;                        // "" or why a candidate was refused (a link out of the install ...): nothing of it is deleted
    };

    // Looks only. Blocking for a large tree: call it off the UI thread.
    Plan findBuildFiles(const std::filesystem::path &build);

    // Deletes what findBuildFiles(build) finds (asked again here: never a stale list). A link inside is removed as a link, its target is left alone.
    // The folders are renamed to "<name>.deleting" first. Returns false with `error` when that or a delete fails. `inUse`: a folder could not be
    // renamed (Windows: another program has a file of it open), and no build folder lost anything. When the delete itself stops, the rest stays
    // under that name: no build uses it, and the next call takes it. `freed` gets the bytes removed.
    bool run(const std::filesystem::path &build, uint64_t &freed, std::string &error, bool &inUse);
}
