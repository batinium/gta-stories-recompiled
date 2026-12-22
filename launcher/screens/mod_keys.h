// The Mods page's keys of one mod (docs/MODS.md "Changing a mod's keys"): a row for every key its scripts ask for, with the key in use on a
// key cap; press the cap, then the key you want. Read and written through src/core/mods/mod_keymap_core.* (modkeys.ini next to sa.ini), the
// module the game's own Keys page uses, with the same rules for which key is taken. Internal to screens/.
#pragma once

#include "screens/shell.h"

#include <filesystem>
#include <string>

namespace screens::modkeys
{
    // in a mod's details: the section from y; the y under it. `m`: the mod in `list`; `readme`: its text, for what a key does
    float keysSection(App &app, Rect r, float y, const launcher::Json &list, const launcher::Json &m, const std::string &readme);
}
