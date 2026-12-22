// [core] The picture on the attack button for what the player holds: each game's table of its weapons and pictures
// (icons/<name>.svg) for touch::GameState::weaponIcon.
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace touch
{
    struct WeaponIcon
    {
        int from, to; // the game's numbers for its weapons
        const char *icon;
    };

    // nullptr: not in the table, the control keeps its own picture
    template <std::size_t N>
    const char *weaponIcon(const WeaponIcon (&table)[N], int weapon)
    {
        const auto *at = std::find_if(std::begin(table), std::end(table), [weapon](const WeaponIcon &w) { return weapon >= w.from && weapon <= w.to; });
        return at == std::end(table) ? nullptr : at->icon;
    }
}
