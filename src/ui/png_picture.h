// A PNG as a picture for the menus (mod previews, achievement badges).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ui
{
    // 8 or 16 bit, not interlaced; made smaller to at most 256 pixels a side. false: `why` says what is wrong with it.
    bool thumbnailOfPng(const std::vector<uint8_t> &png, int &width, int &height, std::vector<uint8_t> &rgba, std::string &why);
}
