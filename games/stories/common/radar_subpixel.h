// The minimap's tiles at the GS's 1/16 pixel instead of whole pixels (issue 37; hooks in radar_subpixel.cpp).
//
// Both games turn and scale each map tile's corners as floats, then cut them to whole PS2 pixels for RenderWare's Im2D
// (VCS FUN_003e0720, LCS FUN_003215d8: cvt.w.s + sh), while the texture coordinates stay those of the uncut corners. Every
// corner steps on its own as the map turns, so the streets shake by up to a pixel of 640x448. Here the corners' fractions are
// kept beside the game's vertices and put into the packet (VCS FUN_002fb690, LCS FUN_002b1390), whose XYZ2 has 4 bits for them.
//
// No runtime in here, so tools/radar_subpixel_check.cpp can run it.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace vcs::radar
{
    constexpr uint32_t kRamMask = 0x01FFFFFFu, kRamSize = 0x02000000u;
    constexpr uint32_t kMaxCorners = 8; // VCS: 4; LCS clips the tile to the radar's box: 3..8
    constexpr uint32_t kFan = 5;        // rwPRIMTYPETRIFAN

    struct Corners
    {
        uint32_t count = 0; // 0: nothing waiting for the packet writer
        int16_t x[kMaxCorners], y[kMaxCorners]; // whole pixels, rounded down: what the game's vertices get
        uint8_t fx[kMaxCorners], fy[kMaxCorners]; // sixteenths above them
    };

    // Where the packet writer finds its state (the same code in both games)
    struct WriterAddrs
    {
        uint32_t vertices; // the Im2D vertices FUN_003e0720 fills
        uint32_t packet;   // the display list; its cursor at +0x18
        uint32_t contexts; // + context * 4 + 0x1C: the context's texture (0: untextured)
        uint32_t skip;     // s32, not 0: nothing is drawn
        uint32_t halve;    // s32, not 0: every colour channel halved, not only alpha
    };

    template <class T>
    T load(const uint8_t *ram, uint32_t at)
    {
        T v;
        std::memcpy(&v, ram + (at & kRamMask), sizeof(v));
        return v;
    }
    template <class T>
    void store(uint8_t *ram, uint32_t at, T v) { std::memcpy(ram + (at & kRamMask), &v, sizeof(v)); }

    inline bool inRam(uint32_t at, uint32_t bytes) { return (at >> 28) != 7u && (at & kRamMask) + bytes <= kRamSize; }

    // Before the game cuts the corners (count pairs of floats at `at`): notes them and leaves whole numbers, rounded down, for
    // it to cut - toward zero it would move the corners left of or above the screen the other way. False: left alone.
    inline bool take(uint8_t *ram, uint32_t at, uint32_t count, Corners &out)
    {
        out.count = 0;
        if (count < 3u || count > kMaxCorners || !inRam(at, count * 8u))
            return false;
        float v[2 * kMaxCorners];
        std::memcpy(v, ram + (at & kRamMask), count * 8u);
        for (uint32_t i = 0; i < 2u * count; ++i)
        {
            // what 12.4 bits hold around the game's offset (0x6C0, 0x720), with room to spare; NaN fails too
            if (!(v[i] > -1700.0f && v[i] < 2200.0f))
                return false;
            const int sixteenths = static_cast<int>(std::floor(v[i] * 16.0f));
            const int whole = sixteenths >> 4;
            (i & 1u ? out.y : out.x)[i / 2u] = static_cast<int16_t>(whole);
            (i & 1u ? out.fy : out.fx)[i / 2u] = static_cast<uint8_t>(sixteenths & 15);
            v[i] = static_cast<float>(whole);
        }
        std::memcpy(ram + (at & kRamMask), v, count * 8u);
        out.count = count;
        return true;
    }

    // cvt.s.w then cvt.w.s, as the writer does to Z
    inline int32_t throughFloat(int32_t v)
    {
        const float f = static_cast<float>(v);
        return f >= 2147483648.0f ? INT32_MAX : static_cast<int32_t>(f);
    }

    // The game's Im2D packet (game-internals.md "Im2D's packet writer") of an unindexed fan, with the corners' sixteenths.
    // False: not the draw the corners belong to, or a case left to the game's own writer; nothing is written then.
    inline bool write(uint8_t *ram, const WriterAddrs &a, const Corners &c, uint32_t prim, uint32_t count, uint32_t vertices,
                      uint32_t indices, uint32_t context, uint32_t screen)
    {
        if (!c.count || count != c.count || prim != kFan || indices || screen || context > 1u ||
            (vertices & kRamMask) != (a.vertices & kRamMask) || load<uint32_t>(ram, a.skip))
            return false;
        const uint32_t start = load<uint32_t>(ram, a.packet + 0x18u);
        const uint32_t qwords = 3u * count + 1u, bytes = 16u + qwords * 16u;
        if ((start & 15u) || !inRam(start, bytes))
            return false;
        for (uint32_t i = 0; i < count; ++i)
            if (load<int16_t>(ram, vertices + i * 16u + 8u) != c.x[i] || load<int16_t>(ram, vertices + i * 16u + 10u) != c.y[i])
                return false;

        const bool textured = load<uint32_t>(ram, a.contexts + context * 4u + 0x1Cu) != 0u;
        const bool halve = load<uint32_t>(ram, a.halve) != 0u;
        uint32_t at = start;
        const auto put = [&](uint64_t low, uint64_t high) {
            store(ram, at, low);
            store(ram, at + 8u, high);
            at += 16u;
        };
        put(0x10000000u | qwords, uint64_t(0x50000000u | qwords) << 32); // CNT; NOP, DIRECT
        const uint64_t primReg = prim | 0x08u /* IIP */ | (textured ? 0x10u : 0u) | 0x40u /* ABE */ | (context << 9);
        put(uint64_t(count | 0x8000u) /* NLOOP, EOP */ | (1ull << 46) /* PRE */ | (primReg << 47) | (3ull << 60) /* NREG */,
            0x512u); // ST, RGBAQ, XYZ2
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint32_t v = vertices + i * 16u;
            const float st[4] = {textured ? load<uint16_t>(ram, v) / 32768.0f : 0.0f,
                                 textured ? load<uint16_t>(ram, v + 2u) / 32768.0f : 0.0f, 1.0f, 0.0f};
            uint64_t q[2];
            std::memcpy(q, st, 16);
            put(q[0], q[1]);
            const uint8_t *rgba = ram + ((v + 4u) & kRamMask);
            const unsigned shift = halve ? 1u : 0u;
            put(uint64_t(rgba[0] >> shift) | (uint64_t(rgba[1] >> shift) << 32),
                uint64_t(rgba[2] >> shift) | (uint64_t(rgba[3] >> 1) << 32));
            const int32_t x = (c.x[i] + 0x6C0) * 16 - 8 + c.fx[i], y = (c.y[i] + 0x720) * 16 - 8 + c.fy[i];
            put(uint64_t(uint32_t(x)) | (uint64_t(uint32_t(y)) << 32),
                static_cast<uint64_t>(int64_t(throughFloat(load<int32_t>(ram, v + 12u)))));
        }
        store(ram, a.packet + 0x18u, at);
        return true;
    }
}
