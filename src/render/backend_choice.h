// [sa] Which renderer the game starts with when the setting asks for one it cannot use (docs/LAUNCHER.md "Graphics"): Vulkan chosen
// in sa.ini (display.renderer=1) on a build without it, a PC with no Vulkan driver, or a device the driver refused. The game then
// starts with the default renderer (Direct3D 11 on Windows) and says so once; sa.ini is not touched. Header-only, no RHI types,
// so tests/renderer_fallback runs it headless.
#pragma once

#include <string>

namespace render::backend_choice
{
    struct Choice
    {
        bool useDefault = false; // start with the default renderer instead of the requested one
        std::string note;        // the one line for the log and the game's toast; empty when nothing changed
    };

    // requested / fallback: renderer names ("Vulkan", "D3D11"). `requestedIsDefault`: the choice already is the default.
    // `built`: the build has the requested renderer. `refusedWhy`: why it could not start (no driver, the device was refused);
    // empty while nothing went wrong.
    inline Choice pickRenderer(bool requestedIsDefault, bool built, const std::string &refusedWhy, const char *requested, const char *fallback)
    {
        Choice c;
        if (requestedIsDefault)
            return c;
        const std::string req = requested, fb = fallback;
        if (!built)
        {
            c.useDefault = true;
            c.note = req + " is not part of this build: starting with " + fb + ". Your choice stays saved; the launcher can build it in.";
        }
        else if (!refusedWhy.empty())
        {
            c.useDefault = true;
            c.note = req + " could not start (" + refusedWhy + "): starting with " + fb + ". Your choice stays saved.";
        }
        return c;
    }
}
