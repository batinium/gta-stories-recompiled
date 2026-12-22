// What this run's game changes about settings both cities register (main thread, after the registration, before settings::load()):
// a row that does nothing in this city, another default, a wider range, a sentence more in its help. The saved value stays as it is.
// On settings::changeSpec (src/settings/settings.h).
#pragma once

#include <string>
#include <vector>

namespace settings::run
{
    void lockForRun(const std::string &key, const std::string &note); // greyed out at its default, `note` in its help
    void setDefaultForRun(const std::string &key, int value);
    void setRangeForRun(const std::string &key, int min, int max); // an Integer setting's
    void noteForRun(const std::string &key, const std::string &note);
    const std::vector<std::string> &lockedForRun(); // the keys of lockForRun
}
