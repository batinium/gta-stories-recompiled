// The settings page "Touch controls" and the layout editor's way out, the same in every game (the controls: src/platform/touch).
#pragma once

#include "util/settings_rows.h"

#include <filesystem>

namespace ui::touchsettings
{
    // Main thread, before settings::load(). gameCamera: registers what else of the page's camera part the game has.
    void registerSettings(void (*gameCamera)(const settings::Rows &cameraDrag) = nullptr);
    // Main thread, after settings::applyAll(): where the player's layout file is kept; `keep`: a test run (never written).
    void start(const std::filesystem::path &dataDir, bool keep);
    void install(); // main thread, before the game runs: the editor in the list of overlays
    void frame();   // main thread, once per host frame, after ui::overlay::frame()
}
