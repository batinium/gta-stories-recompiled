// See vcs_foothold.h and game-internals.md 12b ("On foot: the stick, the camera on its string, walls"; the mechanism
// is the one the reverted footcam module measured: 6948b7a, point (2) of "Tried and taken out the same day").
#include "game/vcs_foothold.h"
#include "game/vcs_freecam.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ps2_control.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>

namespace vcs::foothold
{
    namespace
    {
        constexpr uint32_t kRamMask = 0x01FFFFFFu;
        constexpr uint32_t kFollowPed = 0x0029DAB0u; // the camera behind the player on foot (mode 4): a0 the CCam, a1
                                                     // the point it turns about
        constexpr uint32_t kTheCamera = 0x006F44D0u;
        constexpr uint32_t kActiveCam = kTheCamera + 0x50u; // byte: which of Cams[3] is active
        constexpr uint32_t kCams = kTheCamera + 0x70u, kCamSize = 0x270u;
        constexpr uint32_t kBehindPlayer = kTheCamera + 0x58u;     // set: the next update starts afresh behind him
        constexpr uint32_t kInFrontOfPlayer = kTheCamera + 0x858u; // ... in front of him
        constexpr uint32_t kLooksAtPlayer = kTheCamera + 0x888u;   // 0 under a script camera
        // the CCam: +0 mode, +0x70 the entity it follows, +0xAC set for its first update, +0x130 / +0x140 the pitch /
        // heading speeds, +0x220 / +0x230 where it stands (its heading and pitch are measured from these)
        constexpr uint32_t kCamTargetEntity = 0x70u, kCamRestart = 0xACu, kCamPitchSpeed = 0x130u, kCamHeadingSpeed = 0x140u;
        constexpr uint32_t kCamPoints[2] = {0x220u, 0x230u};
        constexpr uint32_t kModeFollowPed = 4;
        // the camera's tuning, outdoors and indoors (0x3C apart): +0x2C the cap of its turn behind a walking player (and
        // of the turn L1 and a shot from the hip ask for), a step. 0 switches every automatic turn off
        constexpr uint32_t kTable = 0x00487B30u, kTableRow = 0x3Cu, kSwingCap = 0x2Cu;
        constexpr uint32_t kCentring = 0x00487E10u; // set: the game is turning the camera behind the player (L1, a shot)
        constexpr uint32_t kStickLocked = 0x00488EB4u; // the camera ignores the stick's turn while set
        constexpr uint32_t kPad0 = 0x005147A8u; // CPad 0: +6 / +8 the right stick, +0xA L1, +0x96 DisablePlayerControls
        constexpr uint32_t kPlayerPed = 0x004E4910u;
        constexpr uint32_t kFrameCounter = 0x004CD124u;
        constexpr uint32_t kGameClock = 0x004CD104u; // CTimer::m_snTimeInMilliseconds
        constexpr uint32_t kUserPause = 0x004CD2ACu, kCodePause = 0x004CD11Cu; // bytes
        constexpr uint32_t kHoldMs = 1000; // the hold lasts this long after the mouse's last turn (game time)

        uint8_t *g_rdram = nullptr;
        PS2Runtime::RecompiledFunction g_orig = nullptr;
        std::atomic<bool> g_enabled{false};
        std::atomic<uint32_t> g_turnedAt{0};   // the game clock at the mouse's last on-foot turn
        std::atomic<bool> g_turned{false};     // ... there was one
        std::atomic<int> g_holdShown{0};       // footHold command

        // game thread (the camera's update)
        uint32_t g_frame = 0;
        float g_lastTarget[3] = {};
        bool g_capsOff = false;
        float g_caps[2] = {};

        uint32_t rd32(uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, g_rdram + (a & kRamMask), 4);
            return v;
        }
        int16_t rd16(uint32_t a)
        {
            int16_t v;
            std::memcpy(&v, g_rdram + (a & kRamMask), 2);
            return v;
        }
        float rdf(uint32_t a)
        {
            float v;
            std::memcpy(&v, g_rdram + (a & kRamMask), 4);
            return v;
        }
        void wr32(uint32_t a, uint32_t v) { std::memcpy(g_rdram + (a & kRamMask), &v, 4); }
        void wrf(uint32_t a, float v) { std::memcpy(g_rdram + (a & kRamMask), &v, 4); }

        // The game's automatic turns (behind a walking player, L1, a shot from the hip): off while held.
        void capsOff(bool off)
        {
            if (off == g_capsOff)
                return;
            for (int i = 0; i < 2; ++i)
            {
                const uint32_t at = kTable + i * kTableRow + kSwingCap;
                if (off)
                    g_caps[i] = rdf(at);
                wrf(at, off ? 0.0f : g_caps[i]);
            }
            g_capsOff = off;
        }

        // Before the game's update of the camera behind the player on foot (he has moved this frame).
        void prepare(uint32_t cam, uint32_t target)
        {
            const uint32_t frame = rd32(kFrameCounter);
            const bool gap = frame - g_frame > 1; // a frame without this camera (a car, an aim, a cutscene)
            g_frame = frame;
            float moved[3];
            for (int i = 0; i < 3; ++i)
            {
                const float p = rdf(target + i * 4);
                moved[i] = gap ? 0.0f : p - g_lastTarget[i];
                g_lastTarget[i] = p;
            }
            const uint32_t ped = rd32(kPlayerPed);
            const bool follow = cam == kCams + g_rdram[kActiveCam] * kCamSize && (rd32(cam) & 0xFFFFu) == kModeFollowPed &&
                                ped && rd32(cam + kCamTargetEntity) == ped && rd32(cam + kCamRestart) == 0 &&
                                rd32(kBehindPlayer) == 0 && rd32(kInFrontOfPlayer) == 0 && rd32(kLooksAtPlayer) == 1;
            // the game's own camera: controls off, paused, its stick locked, the gamepad's right stick or L1 in use
            const bool usable = follow && !gap && !freecam::flying() && rd16(kPad0 + 0x96u) == 0 && rd32(kStickLocked) == 0 &&
                                !g_rdram[kUserPause] && !g_rdram[kCodePause] && rd16(kPad0 + 6u) == 0 &&
                                rd16(kPad0 + 8u) == 0 && rd16(kPad0 + 0xAu) == 0;
            if (!usable)
                g_turned.store(false, std::memory_order_relaxed); // a fresh mouse turn starts the next hold
            const bool hold = usable && g_enabled.load(std::memory_order_relaxed) &&
                              g_turned.load(std::memory_order_relaxed) &&
                              rd32(kGameClock) - g_turnedAt.load(std::memory_order_relaxed) <= kHoldMs;
            g_holdShown.store(hold ? 1 : 0, std::memory_order_relaxed);
            capsOff(hold);
            if (!hold)
                return;
            // no string: where it stands moves with him, so his own movement does not turn it
            for (uint32_t off : kCamPoints)
                for (int i = 0; i < 3; ++i)
                    wrf(cam + off + i * 4, rdf(cam + off + i * 4) + moved[i]);
            wrf(cam + kCamHeadingSpeed, 0.0f);
            wrf(cam + kCamPitchSpeed, 0.0f);
            wr32(kCentring, 0);
        }

        // FUN_0029DAB0 (CCam::Process's case for mode 4): the hold first, then the game's update.
        PS2_GUEST_CC void followPed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            prepare(GPR_U32(ctx, 4), GPR_U32(ctx, 5));
            g_orig(rdram, ctx, runtime);
        }
    }

    void install(PS2Runtime &runtime)
    {
        g_rdram = runtime.memory().getRDRAM();
        g_orig = runtime.lookupFunction(kFollowPed);
        if (!g_orig)
            return;
        runtime.replaceFunction(kFollowPed, &followPed);
        // foothold -> ok on=<0|1> hold=<0|1> (tests)
        ps2control::addCommand("foothold", [](const std::string &, ps2control::Reply reply) {
            reply(std::string("ok on=") + (g_enabled.load(std::memory_order_relaxed) ? "1" : "0") +
                  " hold=" + (g_holdShown.load(std::memory_order_relaxed) ? "1" : "0"));
        });
    }

    void setEnabled(bool on) { g_enabled.store(on, std::memory_order_relaxed); }

    void mouseTurned()
    {
        if (!g_rdram)
            return;
        g_turnedAt.store(rd32(kGameClock), std::memory_order_relaxed);
        g_turned.store(true, std::memory_order_relaxed);
    }
}
