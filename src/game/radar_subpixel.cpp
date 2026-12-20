// The minimap without its shake (issue 37): see radar_subpixel.h. Hooks for both games; each works before the original or in
// its place (docs/UPSTREAM_AGENTS.md rule 1).
#include "game/radar_subpixel_hooks.h"

#include "game/radar_subpixel.h"

#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace vcs::radar
{
    namespace
    {
        struct Addrs
        {
            uint32_t setVertices; // (count, corners, uvs, colour): corners as floats into the Im2D vertices
            uint32_t tileReturns[2]; // its return addresses in the radar's tile draw: without and with the tile's texture
            uint32_t writer;      // (prim, count, vertices, indices, context, screen): Im2D's packet
            WriterAddrs w;
        };
        constexpr Addrs kVcs{0x003E0720u, {0x001175B8u, 0x001175FCu}, 0x002FB690u,
                             {0x0072A510u, 0x00520F90u, 0x006EDCA0u, 0x00488398u, 0x00488370u}};
        // LCS: skip and halve are offsets from gp
        constexpr Addrs kLcs{0x003215D8u, {0x0011AE24u, 0x0011AE6Cu}, 0x002B1390u,
                             {0x0065FFE0u, 0x0043EA70u, 0x0060B780u, 0x2F8u, 0x2D0u}};

        Addrs g_a{};
        bool g_gpRelative = false;
        bool g_on = true;
        int g_log = 0; // VCS_RADAR_LOG=<tiles>
        Corners g_corners; // from a tile's corners to its packet; game thread
        PS2Runtime::RecompiledFunction g_setVertices = nullptr, g_writer = nullptr;

        // One line a tile: the corners as the game has them, the whole pixels it cuts them to, and the first edge's direction
        // and length (the map's heading and zoom)
        void logTile(const uint8_t *rdram, uint32_t at, uint32_t count)
        {
            if (count < 3u || count > kMaxCorners || !inRam(at, count * 8u))
                return;
            --g_log;
            float v[2 * kMaxCorners];
            std::memcpy(v, rdram + (at & kRamMask), count * 8u);
            char line[512];
            const float dx = v[2] - v[0], dy = v[3] - v[1];
            int n = std::snprintf(line, sizeof(line), "[radar] %s edge %.3f deg %.3f px:", g_on ? "1/16" : "whole",
                                  std::atan2(dy, dx) * 57.29578f, std::sqrt(dx * dx + dy * dy));
            for (uint32_t i = 0; i < count && n > 0 && n < int(sizeof(line)); ++i)
                n += std::snprintf(line + n, sizeof(line) - n, " %.4f,%.4f>%d,%d", v[2 * i], v[2 * i + 1],
                                   static_cast<int>(v[2 * i]), static_cast<int>(v[2 * i + 1]));
            std::fprintf(stderr, "%s\n", line);
        }

        PS2_GUEST_CC void setVertices(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (ctx->pc == g_a.setVertices) // not a resume inside its loop
            {
                g_corners.count = 0; // the vertices are written anew
                const uint32_t ra = GPR_U32(ctx, 31), count = GPR_U32(ctx, 4), corners = GPR_U32(ctx, 5);
                if (ra == g_a.tileReturns[0] || ra == g_a.tileReturns[1])
                {
                    if (g_log > 0)
                        logTile(rdram, corners, count);
                    if (g_on) // (the corners are the tile draw's own array, not read again)
                        take(rdram, corners, count, g_corners);
                }
            }
            g_setVertices(rdram, ctx, runtime);
        }

        PS2_GUEST_CC void writer(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (g_corners.count && ctx->pc == g_a.writer)
            {
                WriterAddrs w = g_a.w;
                if (g_gpRelative)
                {
                    w.skip += GPR_U32(ctx, 28);
                    w.halve += GPR_U32(ctx, 28);
                }
                const bool done = write(rdram, w, g_corners, GPR_U32(ctx, 4), GPR_U32(ctx, 5), GPR_U32(ctx, 6), GPR_U32(ctx, 7),
                                        GPR_U32(ctx, 8), GPR_U32(ctx, 9));
                g_corners.count = 0; // for this one draw
                if (done)
                {
                    ctx->pc = GPR_U32(ctx, 31);
                    return;
                }
            }
            g_writer(rdram, ctx, runtime);
        }
    }

    void install(PS2Runtime &runtime, bool lcs)
    {
        const char *on = std::getenv("VCS_RADAR_SUBPIXEL"), *log = std::getenv("VCS_RADAR_LOG");
        g_on = !(on && on[0] == '0');
        g_log = log ? std::atoi(log) : 0;
        if (!g_on && g_log <= 0)
            return;
        g_a = lcs ? kLcs : kVcs;
        g_gpRelative = lcs;
        g_setVertices = runtime.lookupFunction(g_a.setVertices);
        g_writer = runtime.lookupFunction(g_a.writer);
        if (!g_setVertices || !g_writer)
        {
            std::fprintf(stderr, "[radar] a function is missing from the map: the minimap as on the PS2\n");
            return;
        }
        runtime.replaceFunction(g_a.setVertices, &setVertices);
        if (g_on)
            runtime.replaceFunction(g_a.writer, &writer);
    }
}
