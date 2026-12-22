// The fixes in the game's converted code that every player should have, by number (tools/pack_content.py): a computer's build is
// held to REVISION, a phone's pack to PACK_REVISION. What was made with a lower number lacks them: the launcher names them and
// asks for one new build (screens::play, Setup, the Game pack card). A new number there needs its sentence here
// (tools/device_pack_check.py looks).
#pragma once

#include "core/i18n.h"

#include <string>

namespace launcher::fixes
{
    // half a sentence: it stands after "The game pack has to be made once more: "
    inline const char *sentence(int number)
    {
        switch (number)
        {
        case 1: return TR_NOOP("this version fixes a freeze at the casino doors");
        case 2: return TR_NOOP("this version fixes a freeze when memory runs low");
        default: return TR_NOOP("this version fixes a fault in the game's code");
        }
    }

    // what something made with number `have` lacks against `want`
    inline std::string lacking(int have, int want)
    {
        std::string out;
        for (int n = have + 1; n <= want; ++n)
            if (const std::string &one = tr(sentence(n)); out.find(one) == std::string::npos)
                out += (out.empty() ? "" : "; ") + one;
        return out;
    }
}
