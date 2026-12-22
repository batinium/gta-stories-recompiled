// [sa] The time played, in all runs together: <data folder>/playtime.json, beside the memory cards. The game adds to it while
// frames are shown (a pause menu counts, a phone's game in the background does not: it draws nothing); the launcher shows it,
// puts it in the saves' zip and takes the larger of the two on an import. Each save also keeps the game's own playing time,
// which this never touches. Header only: the game and the launcher share it.
#pragma once

#include "util/file_io.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace sa_util::playtime
{
    inline constexpr const char *kFile = "playtime.json";
    inline constexpr uint64_t kMost = 100ull * 365 * 24 * 3600; // more than this is not a time anybody played

    inline std::string fileText(uint64_t seconds) { return "{\"version\": 1, \"seconds\": " + std::to_string(seconds) + "}\n"; }

    // the seconds in the file's text; 0 for anything else
    inline uint64_t secondsIn(const std::string &json)
    {
        const size_t key = json.find("\"seconds\"");
        const size_t colon = key == std::string::npos ? key : json.find(':', key);
        if (colon == std::string::npos)
            return 0;
        const uint64_t v = std::strtoull(json.c_str() + colon + 1, nullptr, 10);
        return v > kMost ? 0 : v;
    }

    inline uint64_t storedSeconds(const std::filesystem::path &dataDir) { return secondsIn(readFile(dataDir / kFile)); }

    inline bool storeSeconds(const std::filesystem::path &dataDir, uint64_t seconds) { return writeFileAtomic(dataDir / kFile, fileText(seconds)); }

    // one shown frame after another: the time between them, a long gap (the game was in the background, a dialog) for nothing
    inline double countedGap(double gap) { return gap > 0.0 && gap < 1.0 ? gap : 0.0; }
}
