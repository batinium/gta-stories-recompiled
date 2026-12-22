// F2 > Overrides: the environment switches in env.txt (src/platform/env_file.h, docs/ENV_OVERRIDES.md), one row each for the
// switches that matter to players. A row's "Default" removes the line from the file; other lines of the file stay as they are.
// Changes apply at the next start. The page and the file handling are shared by both games; the list of rows is the game's own
// (San Andreas: game/sa_envpage.cpp, Bully: games/bully/env_rows.cpp).
#pragma once

#include <filesystem>
#include <vector>

namespace core::envpage
{
    enum class Kind
    {
        OnOff,  // 1 on / 0 off
        Number, // a few presets
    };

    struct Row
    {
        const char *name;    // the switch, as in env.txt (a string literal)
        const char *section; // its heading on the page
        const char *label;
        const char *help;    // without the closing "Applies after a restart."
        Kind kind;
        std::vector<int> presets; // Number
    };

    // After platform::applyEnvFile, with the file's path. Registers the page's rows (transient: they live in env.txt, not in the settings
    // file). The settings' keys are "env." + the switch's name.
    void registerSettings(const std::filesystem::path &envFile, std::vector<Row> rows);
}
