// GTA Stories in the shared menus (src/ui, src/settings, src/core; docs/SHARED_CODE.md): the settings (F2), the trainer (F5,
// stories_trainer.h), the toasts, the touch controls, the profiles, the controllers, and what the shared code asks of its game
// (ui/menu_host.h, core/host.h). Both cities. Main thread.
#pragma once

#include <filesystem>

namespace stories
{
    // Which city this run is; first thing in main (core::host::game() answers with it).
    void setLiberty(bool liberty);
    bool liberty();

    // After Stories' own settings are registered, before settings::load(): where each is listed in F2, then the shared features' rows.
    // `envFile`: env.txt, already applied.
    void registerSharedSettings(const std::filesystem::path &envFile);
    // Before settings::load(). `settingsFolder` holds vcs.ini; `readOnly`: a test run or a dump, nothing is written.
    // Keeps the file of a version from before the shared settings as vcs.ini.bak.
    void prepareSettings(const std::filesystem::path &ini, const std::filesystem::path &data, bool readOnly);
    // After settings::applyAll(), before the runtime starts.
    void installMenus(const std::filesystem::path &data, bool readOnly);
    // Each host frame, inside the UI frame: the menus, what opens them, the pad / mouse / touch state that follows from them.
    void drawMenus();
    bool menuOpen(); // the settings or the trainer
}
