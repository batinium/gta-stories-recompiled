// [core] What a game's mod scripts draw over the picture: rectangles, text and pictures in screen fractions (0,0 the top left,
// 1,1 the bottom right of the window), the way the PC script loaders of the Lua 5.0 games take them. The scripts fill a list on
// the game's thread; frameDone() hands it over, and paint() draws the last one on Dear ImGui's background list (over the game,
// under our menus), at the window's resolution. A list that no frame followed for a while (the game paused, the scripts gone)
// is no longer drawn.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::scriptdraw
{
    struct TextStyle
    {
        float x = 0.5f, y = 0.0f;
        float height = 0.033f;                // of the window's height
        uint32_t rgba = 0xFFFFFFFFu;          // R in the top byte
        int alignX = 1, alignY = 0;           // 0 left / top, 1 centre, 2 right / bottom
        float wrap = 0.0f;                    // a width to wrap at, 0: one line per line break
        float clipW = 0.0f, clipH = 0.0f;     // 0: none
        bool outline = false, shadow = false; // in that colour
        uint32_t outlineRgba = 0x000000FFu, shadowRgba = 0x000000FFu;
        bool bold = false;
    };

    // ---- the game's thread ----
    void drawRect(float x, float y, float w, float h, uint32_t rgba);
    void drawScriptText(const std::string &text, const TextStyle &style, float &w, float &h); // w, h: the size it takes
    void measureText(const std::string &text, const TextStyle &style, float &w, float &h);
    // A picture from PNG, TGA or DDS bytes; 0: not a picture. w, h: its size in pixels.
    int loadTexture(const std::vector<uint8_t> &file, const std::string &name, int &w, int &h, std::string &why);
    void textureSize(int id, int &w, int &h);
    // u0..v1: the part of the picture; degrees: turned about its middle
    void drawImage(int id, float x, float y, float w, float h, uint32_t rgba, float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
               float degrees = 0.0f);
    void frameDone();  // what was drawn since the last call is what the next pictures show
    void clear();      // nothing drawn any more (the scripts stopped)
    // the window's size in pixels, as the last picture had it (1280 x 720 before the first)
    void viewSize(float &w, float &h);

    // ---- the main thread, inside the Dear ImGui frame ----
    void paint();
}
