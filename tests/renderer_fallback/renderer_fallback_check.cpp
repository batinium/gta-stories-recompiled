// The renderer fallback's decision (src/render/backend_choice.h), headless: Vulkan chosen on a build without it, with no driver
// or a refused device starts with the default renderer and says so; a renderer that works, or the default itself, changes
// nothing. Run by tools/renderer_fallback_check.py.
#include "render/backend_choice.h"

#include <cstdio>
#include <string>

namespace bc = render::backend_choice;
static int g_failures = 0;

static void check(bool ok, const std::string &what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok)
        ++g_failures;
}

int main()
{
    // the default renderer asked for: nothing to say, whatever else is true
    bc::Choice c = bc::pickRenderer(true, true, "", "D3D11", "D3D11");
    check(!c.useDefault && c.note.empty(), "D3D11 chosen on a Windows build: nothing changes");
    c = bc::pickRenderer(true, true, "driver said no", "D3D11", "D3D11");
    check(!c.useDefault && c.note.empty(), "the default is never swapped for itself");
    // Vulkan built in and working
    c = bc::pickRenderer(false, true, "", "Vulkan", "D3D11");
    check(!c.useDefault && c.note.empty(), "Vulkan built in and working: it runs, no note");
    // Vulkan chosen, not in the build
    c = bc::pickRenderer(false, false, "", "Vulkan", "D3D11");
    check(c.useDefault, "Vulkan chosen on a build without it: the default renderer");
    check(c.note.find("Vulkan is not part of this build") != std::string::npos && c.note.find("starting with D3D11") != std::string::npos &&
              c.note.find("stays saved") != std::string::npos,
          "... the note says which, what runs and that the choice stays saved: " + c.note);
    // Vulkan built in, no driver / the device refused
    c = bc::pickRenderer(false, true, "no Vulkan driver", "Vulkan", "D3D11");
    check(c.useDefault && c.note.find("no Vulkan driver") != std::string::npos && c.note.find("starting with D3D11") != std::string::npos,
          "Vulkan refused by the PC: the default renderer, the reason in the note: " + c.note);
    // not built wins over a reason (the build is what is wrong)
    c = bc::pickRenderer(false, false, "x", "Vulkan", "D3D11");
    check(c.useDefault && c.note.find("not part of this build") != std::string::npos, "not built: the build's note, not the driver's");
    // the other direction (a Linux build with Vulkan only, D3D11 asked for in a copied sa.ini)
    c = bc::pickRenderer(false, false, "", "D3D11", "Vulkan");
    check(c.useDefault && c.note.find("starting with Vulkan") != std::string::npos, "D3D11 asked for on a Vulkan-only build: Vulkan");
    std::printf("%s\n", g_failures ? "FAILED" : "all ok");
    return g_failures ? 1 : 0;
}
