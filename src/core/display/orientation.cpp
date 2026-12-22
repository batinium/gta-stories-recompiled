// See orientation.h.
#include "core/display/orientation.h"

#include "util/settings_rows.h"

namespace core::display::orientation
{
    void registerOrientation(const settings::Rows &page, platform::Orientation byDefault)
    {
        if (!platform::screenTurns())
            return;
        page.choice("display.orientation", "Orientation", "Which way up you play. Auto turns with the phone.",
                    {{"Auto", 0}, {"Portrait", 1}, {"Landscape", 2}}, static_cast<int>(byDefault), "SA_ORIENTATION",
                    [](int v) { platform::setOrientation(static_cast<platform::Orientation>(v)); });
    }
}
