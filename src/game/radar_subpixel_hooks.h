// The minimap's tiles at 1/16 pixel, so the map turns without shaking (radar_subpixel.cpp, issue 37).
#pragma once

class PS2Runtime;

namespace vcs::radar
{
    // Before any other hook of Im2D's packet writer (VCS FUN_002fb690): those take its packet from around it and call what
    // was registered before them. VCS_RADAR_SUBPIXEL=0: whole pixels as on the PS2. VCS_RADAR_LOG=<n>: the corners of the
    // next n tiles.
    void install(PS2Runtime &runtime, bool lcs);
}
