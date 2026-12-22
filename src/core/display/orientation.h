// [core] The setting "Orientation" (display.orientation): the way up a phone or tablet shows the game, Auto / Portrait / Landscape. One
// row for every game; a game that never turned starts with its own default. The launcher on the phone shows the same choice
// (launcher/screens/sheets.cpp) and writes the same line of the settings file.
#pragma once

#include "platform/orientation.h"

namespace settings
{
    struct Rows;
}

namespace core::display::orientation
{
    // Main thread, before settings::load(). Nothing on a computer: no row, no line in the file.
    void registerOrientation(const settings::Rows &page, platform::Orientation byDefault);
}
