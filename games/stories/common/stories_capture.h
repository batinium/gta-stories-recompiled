// The screenshot (F8), the problem capture (F9 in Vice City Stories; Liberty City Stories has its quick save there, so the player
// chooses a key) and the video recorder (F12) of GTA Stories: the shared ones (src/core/capture, src/core/input/tool_keys.h) with
// what they ask about this game. Main thread.
#pragma once

#include <cstdint>
#include <filesystem>

namespace stories::capture
{
    void registerSettings(); // with the other settings, before settings::load()
    // `folder`: screenshots/ and captures/ go there (next to vcs.ini); `data`: recordings/. After settings::applyAll().
    void install(const std::filesystem::path &folder, const std::filesystem::path &data);
    void setMemory(const uint8_t *rdram); // the game's, for a capture's text
    void frame();    // each host frame, before the menus draw
    void lateFrame(); // ... after them
    void shutdown();
}
