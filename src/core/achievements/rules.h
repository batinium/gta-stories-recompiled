// What counts as a cheat for the achievements: each game has ONE table of these rows (San Andreas: game/sa_achievements_rules.h) and
// its sources name a row (game.h ruleHit). Header-only, standard C++.
#pragma once

#include <cstddef>
#include <cstring>

namespace core::ach::rules
{
    struct Rule
    {
        const char *id;     // the name a source passes to ruleHit
        bool counts;        // true: using it locks the session
        const char *reason; // the lock's reason text (the first one is kept and shown); "" for rows that do not count
        const char *what;   // one line for the docs and the `ach rules` command
    };
    struct Table
    {
        const Rule *rows = nullptr;
        size_t count = 0;
    };

    inline const Rule *ruleNamed(const Table &t, const char *id)
    {
        for (size_t i = 0; i < t.count; ++i)
            if (std::strcmp(t.rows[i].id, id) == 0)
                return t.rows + i;
        return nullptr;
    }
    // the lock's reason for `id`, or nullptr when the id does not count (or is not in the table)
    inline const char *reasonOf(const Table &t, const char *id)
    {
        const Rule *r = ruleNamed(t, id);
        return r && r->counts ? r->reason : nullptr;
    }
}
