// Pictures of keys and the mouse, drawn when they are first needed, in the look of the game's own button pictures. A game's prompts code (Bully: prompts.cpp) shows
// them in the place of those. No game's data in here: the font is the menus' (ui/theme.h) and the key names are platform::keyName.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace core::keypictures
{
    constexpr uint32_t kKeyPictureHeight = 96;
    struct KeyPicture
    {
        uint32_t width = 0;           // at least kKeyPictureHeight
        std::vector<uint32_t> pixels; // R, G, B, A bytes; alpha 0..255
    };

    // Main thread, while a Dear ImGui frame is open (its font is used).
    KeyPicture drawKey(int key);                        // platform::Key
    KeyPicture drawMoveKeys(const std::array<int, 4> &keys); // forward, left, back, right; without forward and back: two keys in a row
    KeyPicture drawMouseMove();
}
