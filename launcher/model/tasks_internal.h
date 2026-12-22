// Shared by tasks_core.cpp and tasks_tools.cpp only: small helpers both need.
#pragma once

#include "core/files.h"
#include "core/game.h"
#include "os.h"
#include "system.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace launcher
{
    // a tool: the game's own (core/game.h toolsFolder) when it has one of that name, else the shared one
    inline std::string toolPath(const std::filesystem::path &root, const char *name)
    {
        std::error_code ec;
        const std::filesystem::path own = root / core::kGame.toolsFolder / name;
        return pathText(std::filesystem::is_regular_file(own, ec) ? own : root / "tools" / name);
    }

    using core::readFile; // the whole file (core/files.h)

    inline std::string trim(std::string s)
    {
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
            s.pop_back();
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
            ++i;
        return s.substr(i);
    }
}
