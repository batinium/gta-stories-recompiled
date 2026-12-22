// The category of a mod for the Mods page's filter chips (read only): which of Vehicles / Weapons / Peds / Maps / Audio / Scripts /
// UI / Other its files belong to. The rules are src/core/mods/mod_meta.h's classifyFolder (shared with the in-game Mod Bay); this
// only keeps the answer for a while, because the page asks for every mod on every frame. Nothing is written. Never throws.
#pragma once

#include "core/mods/mod_meta.h"

#include <filesystem>

namespace launcher::modcat
{
    using Info = core::modmeta::CategoryInfo;
    using Category = core::modmeta::Category;

    // The categories of the mod in `modFolder` (the list's "path"); an empty or unreadable folder gives Other, nothing else.
    // Cached for half a minute per folder (a changed mod.ini `category=` shows within that time, or at once after `forget()`).
    const Info &read(const std::filesystem::path &modFolder);

    // Drops the kept answers (the Refresh button).
    void forget();
}
