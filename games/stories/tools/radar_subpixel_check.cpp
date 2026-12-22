// Host check of the minimap at 1/16 pixel (src/game/radar_subpixel.h, issue 37), no game:
//
//   c++ -std=c++20 -O2 -Igames/stories/common games/stories/tools/radar_subpixel_check.cpp -o build/radar_subpixel_check && build/radar_subpixel_check
//
// The packets are compared with a plain transcription of the game's writer below. With your own generated code the game's
// recompiled functions are the reference instead, VCS's and LCS's (-DRADAR_GENERATED; nothing of them is in this repository):
//
//   R=third_party/PS2Recomp/ps2xRuntime
//   c++ -std=c++20 -O2 -ffp-contract=off -w -DRADAR_GENERATED -DUSE_SSE2NEON -Isrc -Igenerated/ee -I$R/include \
//       -I$R/src/lib -I$R/src/lib/Kernel -I$R/../ps2xIOP/include -Ibuild/release/_deps/sse2neon-src \
//       tools/radar_subpixel_check.cpp -o build/radar_subpixel_check_gen      (an x86 machine: without the sse2neon parts)
#include "game/radar_subpixel.h"

#ifdef RADAR_GENERATED
#include "../generated/ee/FUN_002fb690_0x2fb690.cpp"
#include "../generated/ee/FUN_003e0720_0x3e0720.cpp"
#include "../generated-lcs/ee/FUN_002b1390_0x2b1390.cpp"
#include "../generated-lcs/ee/FUN_003215d8_0x3215d8.cpp"

#include <cstdlib>

// The runtime's slow paths: plain RAM never takes them
[[noreturn]] static void slowPath() { std::puts("FAIL: a runtime slow path was taken"), std::exit(1); }
uint8_t PS2Runtime::loadSlow8(uint8_t *, R5900Context *, uint32_t) { slowPath(); }
uint16_t PS2Runtime::loadSlow16(uint8_t *, R5900Context *, uint32_t) { slowPath(); }
uint32_t PS2Runtime::loadSlow32(uint8_t *, R5900Context *, uint32_t) { slowPath(); }
uint64_t PS2Runtime::loadSlow64(uint8_t *, R5900Context *, uint32_t) { slowPath(); }
__m128i PS2Runtime::loadSlow128(uint8_t *, R5900Context *, uint32_t) { slowPath(); }
void PS2Runtime::storeSlow8(uint8_t *, R5900Context *, uint32_t, uint8_t) { slowPath(); }
void PS2Runtime::storeSlow16(uint8_t *, R5900Context *, uint32_t, uint16_t) { slowPath(); }
void PS2Runtime::storeSlow32(uint8_t *, R5900Context *, uint32_t, uint32_t) { slowPath(); }
void PS2Runtime::storeSlow64(uint8_t *, R5900Context *, uint32_t, uint64_t) { slowPath(); }
void PS2Runtime::storeSlow128(uint8_t *, R5900Context *, uint32_t, __m128i) { slowPath(); }
void PS2Runtime::drainCompletedDmacHandlers(uint8_t *) { slowPath(); }
bool PS2Runtime::eeCheckpointDueSlow(uint32_t) noexcept { return false; }
void ps2ReportUnlistedResume(const R5900Context *, uint32_t) { slowPath(); }
void ps2ReadWatchHit(uint32_t, uint32_t, const R5900Context *) { slowPath(); }
void ps2WriteWatchHit(uint32_t, uint32_t, uint64_t, const char *, const R5900Context *) { slowPath(); }
#endif

#include <algorithm>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

namespace
{
    using namespace vcs::radar;

    struct Game
    {
        const char *name;
        uint32_t gp;
        WriterAddrs w;
    };
    constexpr uint32_t kList = 0x01000000u, kCorners = 0x01E00000u, kUvs = 0x01E00100u, kColour = 0x01E00200u;
    const Game kGames[] = {
        {"VCS", 0u, {0x0072A510u, 0x00520F90u, 0x006EDCA0u, 0x00488398u, 0x00488370u}},
        {"LCS", 0x003E0000u, {0x0065FFE0u, 0x0043EA70u, 0x0060B780u, 0x003E02F8u, 0x003E02D0u}},
    };

    // the game's FUN_003e0720 (LCS FUN_003215d8) and FUN_002fb690 (LCS FUN_002b1390)
#ifdef RADAR_GENERATED
    void call(uint8_t *ram, const Game &g, bool writer, const uint32_t (&args)[6])
    {
        auto ctx = std::make_unique<R5900Context>();
        for (int i = 0; i < 6; ++i)
            SET_GPR_U32(ctx.get(), 4 + i, args[i]);
        SET_GPR_U32(ctx.get(), 28, g.gp);
        SET_GPR_U32(ctx.get(), 29, 0x01F00000u);
        SET_GPR_U32(ctx.get(), 31, 0x00100000u);
        const bool lcs = g.gp != 0u;
        alignas(64) static unsigned char blank[sizeof(PS2Runtime)]; // only its checkpoint counter is read
        PS2Runtime *runtime = reinterpret_cast<PS2Runtime *>(blank);
        if (writer)
        {
            ctx->pc = lcs ? 0x2B1390u : 0x2FB690u;
            (lcs ? FUN_002b1390_0x2b1390 : FUN_002fb690_0x2fb690)(ram, ctx.get(), runtime);
        }
        else
        {
            ctx->pc = lcs ? 0x3215D8u : 0x3E0720u;
            (lcs ? FUN_003215d8_0x3215d8 : FUN_003e0720_0x3e0720)(ram, ctx.get(), runtime);
        }
    }
    void gameVertices(uint8_t *ram, const Game &g, uint32_t n) { call(ram, g, false, {n, kCorners, kUvs, kColour, 0u, 0u}); }
    void gameWriter(uint8_t *ram, const Game &g, uint32_t n) { call(ram, g, true, {kFan, n, g.w.vertices, 0u, 0u, 0u}); }
#else
    void gameVertices(uint8_t *ram, const Game &g, uint32_t n)
    {
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t v = g.w.vertices + i * 16u;
            for (uint32_t k = 0; k < 2u; ++k)
            {
                store(ram, v + k * 2u, uint16_t(load<float>(ram, kUvs + i * 8u + k * 4u) * 32768.0f + 0.5f));
                store(ram, v + 8u + k * 2u, int16_t(load<float>(ram, kCorners + i * 8u + k * 4u)));
            }
            store(ram, v + 4u, load<uint32_t>(ram, kColour));
            store(ram, v + 12u, 0x00FFFFFDu);
        }
    }
    void gameWriter(uint8_t *ram, const Game &g, uint32_t n)
    {
        uint32_t at = load<uint32_t>(ram, g.w.packet + 0x18u);
        const bool tex = load<uint32_t>(ram, g.w.contexts + 0x1Cu) != 0u, half = load<uint32_t>(ram, g.w.halve) != 0u;
        const auto word = [&](uint32_t w) { store(ram, at, w); at += 4u; };
        const auto real = [&](float f) { store(ram, at, f); at += 4u; };
        word(0x10000000u | (3u * n + 1u)), word(0u), word(0u), word(0x50000000u | (3u * n + 1u));
        const uint32_t prim = kFan | 0x48u | (tex ? 0x10u : 0u);
        word(n | 0x8000u), word((1u << 14) | (prim << 15) | (3u << 28)), word(0x512u), word(0u);
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t v = g.w.vertices + i * 16u;
            real(tex ? load<uint16_t>(ram, v) / 32768.0f : 0.0f), real(tex ? load<uint16_t>(ram, v + 2u) / 32768.0f : 0.0f);
            real(1.0f), word(0u);
            for (uint32_t k = 0; k < 4u; ++k)
                word(load<uint8_t>(ram, v + 4u + k) >> (half || k == 3u ? 1 : 0));
            word(uint32_t(((load<int16_t>(ram, v + 8u) + 0x6C0) << 4) - 8));
            word(uint32_t(((load<int16_t>(ram, v + 10u) + 0x720) << 4) - 8));
            word(load<uint32_t>(ram, v + 12u)), word(0u);
        }
        store(ram, g.w.packet + 0x18u, at);
    }
#endif

    // One tile through the game's two functions, with or without ours in between; its packet
    std::vector<uint8_t> tile(std::vector<uint8_t> &mem, const Game &g, const std::vector<float> &xy, bool fix, bool &ours)
    {
        uint8_t *ram = mem.data();
        const uint32_t n = uint32_t(xy.size() / 2);
        std::memset(ram + kList, 0xCD, 4096);
        store(ram, g.w.packet + 0x18u, kList);
        std::memcpy(ram + kCorners, xy.data(), xy.size() * 4u);
        Corners c;
        const bool taken = fix && take(ram, kCorners, n, c);
        gameVertices(ram, g, n);
        ours = taken && write(ram, g.w, c, kFan, n, g.w.vertices, 0u, 0u, 0u);
        if (!ours)
            gameWriter(ram, g, n);
        const uint32_t end = load<uint32_t>(ram, g.w.packet + 0x18u);
        return {ram + kList, ram + end};
    }

    // a vertex's position in the packet, in pixels, without the offsets and the game's half pixel
    void position(const std::vector<uint8_t> &p, uint32_t i, double &x, double &y)
    {
        const size_t at = 32u + i * 48u + 32u;
        x = (load<int32_t>(p.data(), uint32_t(at)) + 8) / 16.0 - 0x6C0;
        y = (load<int32_t>(p.data(), uint32_t(at + 4)) + 8) / 16.0 - 0x720;
    }
}

int main()
{
    int failures = 0;
    const auto check = [&](bool ok, const char *game, const char *what, double v) {
        std::printf("[%s] %s: %s: %.4f\n", ok ? "ok" : "FAIL", game, what, v);
        failures += !ok;
    };
#ifdef RADAR_GENERATED
    std::printf("reference: the recompiled functions\n");
#endif
    std::vector<uint8_t> mem(kRamSize + 64u);
    std::mt19937 rng(37);
    for (const Game &g : kGames)
    {
        uint8_t *ram = mem.data();
        std::fill(mem.begin(), mem.end(), uint8_t(0));
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        const auto inputs = [&](bool textured, bool halve) {
            for (uint32_t i = 0; i < 2u * kMaxCorners; ++i)
                store(ram, kUvs + i * 4u, unit(rng));
            store(ram, kColour, uint32_t(rng()));
            store(ram, g.w.contexts + 0x1Cu, textured ? 0x00700000u : 0u);
            store(ram, g.w.halve, halve ? 1u : 0u);
        };

        // whole-number corners: the same bytes as the game's own writer
        int same = 0, packets = 0;
        for (int k = 0; k < 4000; ++k)
        {
            inputs(k & 1, k & 2);
            std::vector<float> xy(2u * (3u + rng() % 6u));
            for (float &v : xy)
                v = float(int(rng() % 1600u) - 600);
            bool ours = false, theirs = false;
            const auto a = tile(mem, g, xy, true, ours), b = tile(mem, g, xy, false, theirs);
            same += ours && !theirs && a == b;
            ++packets;
        }
        check(same == packets, g.name, "whole-pixel corners, packets unlike the game's", packets - same);

        // a map turning and moving: the corners off by how much, before and after; and how far a corner that moves by less
        // than a hundredth of a pixel a frame jumps
        inputs(true, false);
        double before = 0, after = 0, jumpBefore = 0, jumpAfter = 0, low = 0;
        int other = 0, missed = 0;
        double last[2][8];
        bool have = false;
        for (int step = 0; step < 120000; ++step)
        {
            const double heading = step * 2e-5 * 2.6, zoom = 150.0 + 60.0 * std::sin(step * 1e-5); // ~0.003 degrees a step
            const double px = std::fmod(step * 1e-4, 1.0), py = std::fmod(step * 7e-5, 1.0);
            std::vector<float> xy;
            for (int c = 0; c < 4; ++c)
            {
                const double u = (c == 1 || c == 2 ? 1.0 : 0.0) - px, v = (c >= 2 ? 1.0 : 0.0) - py;
                xy.push_back(float(78.0 + zoom * 4 / 3 * (u * std::cos(heading) - v * std::sin(heading))));
                xy.push_back(float(374.0 - zoom * (u * std::sin(heading) + v * std::cos(heading))));
            }
            bool ours = false, theirs = false;
            const auto a = tile(mem, g, xy, true, ours), b = tile(mem, g, xy, false, theirs);
            if (!ours || a.size() != b.size())
            {
                ++missed;
                continue;
            }
            // everything but the positions is the game's
            for (size_t i = 0; i < a.size(); ++i)
                other += a[i] != b[i] && !(i >= 32u && (i - 32u) % 48u >= 32u && (i - 32u) % 48u < 40u);
            double now[2][8];
            for (uint32_t c = 0; c < 4; ++c)
            {
                position(b, c, now[0][2 * c], now[0][2 * c + 1]);
                position(a, c, now[1][2 * c], now[1][2 * c + 1]);
            }
            const bool wrapped = std::fmod(step * 1e-4, 1.0) < 1e-4 || std::fmod(step * 7e-5, 1.0) < 7e-5;
            for (int c = 0; c < 8; ++c)
            {
                before = std::max(before, std::fabs(now[0][c] - xy[c]));
                after = std::max(after, std::fabs(now[1][c] - xy[c]));
                low = std::min(low, double(xy[c]));
                if (have && !wrapped)
                {
                    jumpBefore = std::max(jumpBefore, std::fabs(now[0][c] - last[0][c]));
                    jumpAfter = std::max(jumpAfter, std::fabs(now[1][c] - last[1][c]));
                }
                // the HUD's anchoring finds a vertex by its whole pixel (vcs_hud.cpp classify), a half pixel up-left of it
                const double x = now[1][c] - 0.5;
                const int key = int(std::floor(xy[c]));
                other += std::lround(x) != key && std::lround(x + 0.5) != key;
            }
            std::memcpy(last, now, sizeof(now));
            have = true;
        }
        check(missed == 0, g.name, "turning map, tiles left to the game's writer", missed);
        check(other == 0, g.name, "turning map, other bytes changed or vertices the HUD would lose", other);
        check(before > 0.9, g.name, "corner error without the fix, pixels (the bug)", before);
        check(after <= 1.0 / 16, g.name, "corner error with it, pixels (1/16 or less)", after);
        check(jumpBefore >= 1.0, g.name, "largest step of a corner in a slow turn, without", jumpBefore);
        check(jumpAfter <= 2.0 / 16, g.name, "the same with it", jumpAfter);
        check(low < -50.0, g.name, "(the sweep has corners left of / above the screen)", low);

        // what is not the radar's draw is left alone
        Corners c;
        store(ram, g.w.packet + 0x18u, kList);
        const float xy[8] = {10.25f, 20.5f, 90.75f, 21.0f, 92.0f, 99.9f, 11.0f, 98.0f};
        const auto again = [&] {
            std::memcpy(ram + kCorners, xy, sizeof(xy));
            const bool t = take(ram, kCorners, 4u, c);
            gameVertices(ram, g, 4u);
            return t;
        };
        int wrong = !again();
        wrong += write(ram, g.w, c, 4u, 4u, g.w.vertices, 0u, 0u, 0u);       // a strip
        wrong += write(ram, g.w, c, kFan, 3u, g.w.vertices, 0u, 0u, 0u);     // another count
        wrong += write(ram, g.w, c, kFan, 4u, g.w.vertices + 16u, 0u, 0u, 0u); // other vertices
        wrong += write(ram, g.w, c, kFan, 4u, g.w.vertices, 0x100000u, 0u, 0u); // indexed
        wrong += write(ram, g.w, c, kFan, 4u, g.w.vertices, 0u, 0u, 1u);     // screen coordinates
        store(ram, g.w.skip, 1u);
        wrong += write(ram, g.w, c, kFan, 4u, g.w.vertices, 0u, 0u, 0u); // drawing switched off
        store(ram, g.w.skip, 0u);
        store(ram, g.w.vertices + 8u, int16_t(55));
        wrong += write(ram, g.w, c, kFan, 4u, g.w.vertices, 0u, 0u, 0u); // vertices changed since
        wrong += load<uint32_t>(ram, g.w.packet + 0x18u) != kList;
        const float bad[8] = {10.0f, NAN, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f}, huge[8] = {1e6f, 0, 1, 2, 3, 4, 5, 6};
        for (const float *v : {bad, huge})
        {
            std::memcpy(ram + kCorners, v, 32);
            wrong += take(ram, kCorners, 4u, c) || std::memcmp(ram + kCorners, v, 32) != 0;
        }
        check(wrong == 0, g.name, "draws to leave alone, taken", wrong);
    }
    std::printf("radar_subpixel_check %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
