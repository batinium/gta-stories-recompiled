// [android] Up to 0.1.1 the launcher kept its files in the app's folder on shared storage (Documents) while the game has its own in the
// app's private folder, so a launcher setting, a settings profile, a changed mod key or a sign-in never reached the game. Both use the
// private folder now; this brings what the player had chosen in the launcher along, once.
#pragma once

#include "util/file_io.h"

#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>

namespace launcher::phonehome
{
    // The game's own files win: only what is missing in `to` is copied, and of the old sa.ini only the disc.
    inline void bringOver(const std::filesystem::path &from, const std::filesystem::path &to)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path done = from / "moved_to_app.txt";
        if (from == to || !fs::is_directory(from, ec) || fs::exists(done, ec))
            return;
        fs::create_directories(to, ec);
        for (const char *name : {"launcher.ini", "modkeys.ini", "profiles"})
            if (fs::exists(from / name, ec) && !fs::exists(to / name, ec))
                fs::copy(from / name, to / name, fs::copy_options::recursive, ec);
        auto discLine = [](const std::string &text) {
            std::istringstream in(text);
            for (std::string line; std::getline(in, line);)
                if (line.rfind("iso=", 0) == 0)
                    return line;
            return std::string();
        };
        std::string old, now;
        sa_util::readFile(from / "sa.ini", old);
        sa_util::readFile(to / "sa.ini", now);
        if (const std::string disc = discLine(old); !disc.empty() && discLine(now).empty())
        {
            if (!now.empty() && now.back() != '\n')
                now += '\n';
            if (!sa_util::writeFileAtomic(to / "sa.ini", now + disc + "\n"))
                return; // tried again at the next start
        }
        sa_util::writeFile(done, std::string("The launcher's settings are in the app's private folder now.\n"));
    }
}
