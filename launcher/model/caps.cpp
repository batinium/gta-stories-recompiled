#include "caps.h"
#include "game_part.h"

namespace launcher
{
    namespace
    {
        Caps g_caps = Caps::standard();
    }

    const Caps &caps() { return g_caps; }

    void setCaps(const Caps &c) { g_caps = c; }

    bool capsByName(std::string_view name, Caps &out)
    {
        if (name == "desktop")
            out = Caps::standard();
        else if (name == "mobile")
            out = Caps::mobile();
        else if (name == "ios")
            out = Caps::ios();
        else
            return false;
        return true;
    }

#ifndef SA_LAUNCHER_GAME_PART
    // shared-ok: the empty part of a game without one; a game that has a part defines it instead (model/game_part.h)
    GamePart &gamePart()
    {
        static GamePart none;
        return none;
    }
#endif
}
