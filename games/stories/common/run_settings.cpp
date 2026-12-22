// See run_settings.h.
#include "game/run_settings.h"

#include "settings/settings.h"

namespace settings::run
{
    namespace
    {
        std::vector<std::string> g_locked;
    }

    void lockForRun(const std::string &key, const std::string &note)
    {
        if (changeSpec(key, [&note](Spec &s) {
                s.locked = [] { return true; };
                s.lockedValue = s.defaultValue;
                s.lockedNote = note;
                s.inert = true;
            }))
            g_locked.push_back(key);
    }
    void setDefaultForRun(const std::string &key, int value)
    {
        changeSpec(key, [value](Spec &s) { s.defaultValue = value; });
    }
    void setRangeForRun(const std::string &key, int min, int max)
    {
        changeSpec(key, [min, max](Spec &s) { s.min = min, s.max = max; });
    }
    void noteForRun(const std::string &key, const std::string &note)
    {
        changeSpec(key, [&note](Spec &s) { s.help += " " + note; });
    }
    const std::vector<std::string> &lockedForRun() { return g_locked; }
}
