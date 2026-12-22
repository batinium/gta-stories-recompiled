// Pictures in place of a disc's textures: what every module that does it needs (San Andreas' texture mods, core/mods/texture_swap.h).
#pragma once

#include "core/rw/teximage.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace core::rw::teximage
{
    // What the pictures of texture mods may take of this device's memory before it gets tight; `how` says where the number comes from
    uint64_t deviceLimitBytes(std::string *how = nullptr);

    struct Alpha
    {
        uint8_t clearPercent = 0; // see-through texels (alpha below half of the PS2's 0x80) in a hundred
        bool full = false;        // no texel is see-through at all, not even a little
    };
    // Of a disc texture's level 0; `d`: its dictionary. Unknown formats: 0, not full.
    Alpha alphaRange(const uint8_t *d, const Ps2Texture &t);

    // The PS2's alpha (0..128)
    std::shared_ptr<std::vector<uint32_t>> toPs2(const std::vector<uint32_t> &rgba);
}
