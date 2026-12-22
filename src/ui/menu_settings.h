// The menus' own settings that every game has: their size, the help panel and the keys that open them. Main thread, before settings::load().
#pragma once

#include <string>

namespace ui::menusettings
{
    void registerSize(const std::string &help); // ui.scale (help: what else changes it), ui.help_panel
    void registerKeys();                        // controls.menu_key (F2), controls.trainer_key (F5)
}
