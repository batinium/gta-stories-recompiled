// Counts the time played into <data folder>/playtime.json (util/playtime.h).
#pragma once

#include <filesystem>

namespace core::playtime
{
    // `readOnly`: a test run never writes the player's file (SA_PLAYTIME=1 in the environment: it does).
    void countIn(const std::filesystem::path &dataDir, bool readOnly);
    void frame();    // once per shown frame, UI thread
    void shutdown(); // the rest is written
}
