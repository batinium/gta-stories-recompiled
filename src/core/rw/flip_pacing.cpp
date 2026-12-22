// [core] RenderWare's flip taken as soon as a picture is finished (flip_pacing.h). Was in both src/game/sa_timing.cpp and
// games/bully/pacing.cpp; the order of every step is theirs.
#include "core/rw/flip_pacing.h"

#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_present.h"

#include <atomic>

namespace core::rw::flip
{
    namespace
    {
        constexpr uint32_t kIntcVBlankStart = 2u; // the interrupt's number (INTC cause)

        PS2Runtime *g_runtime = nullptr;
        uint8_t *g_ram = nullptr;
        Game g_game;
        bool g_raised = false; // a handler run for the pending flip is queued (game thread)
        std::atomic<uint64_t> g_raisedCount{0};

        // the VBlank-start handler: a flip it took ends the game's frame
        PS2_GUEST_CC void vblankHandler(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            g_raised = false;
            const bool pending = rdram[g_game.flipPending] != 0;
            // it looks which field is on show, which would wait until the renderer is done with everything asked of it so far
            // (the frame end posted at the flip is ordered after the frame's GS work in the renderer's queue anyway)
            const bool noFence = g_game.csrNoFence();
            const bool setFence = g_game.fenceEveryRun || noFence;
            if (setFence)
                ps2SetCsrReadNoFence(noFence);
            g_game.vblankOriginal(rdram, ctx, runtime);
            if (setFence)
                ps2SetCsrReadNoFence(false);
            // the flip path clears the flag and sets DISPFB before anything can unwind
            if (pending && !rdram[g_game.flipPending] && !(g_game.flipMuted && g_game.flipMuted(runtime)))
            {
                g_game.flipped();
                if (g_game.showAtFlip())
                    ps2PresentGameFrame();
                else if (g_game.vblankFlip)
                    g_game.vblankFlip();
            }
        }

        // the DMA queue processor: it may have stopped at a flip
        PS2_GUEST_CC void dmaQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (g_game.beforeQueue)
                g_game.beforeQueue(rdram);
            g_game.dmaQueueOriginal(rdram, ctx, runtime);
            if (g_game.flipElsewhere && g_game.flipElsewhere(rdram, runtime))
                return;
            raise();
        }

        // the packet buffer flush: it waits until the other buffer is free, which may wait for a pending flip
        PS2_GUEST_CC void packetFlush(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (!g_game.flipElsewhere || !g_game.flipElsewhere(rdram, runtime))
                raise();
            if (g_game.ownFlush && g_game.ownFlush(rdram, ctx, runtime))
                return;
            if (g_game.beforeFlush)
                g_game.beforeFlush(rdram, runtime);
            g_game.packetFlushOriginal(rdram, ctx, runtime);
            if (g_game.afterFlush)
                g_game.afterFlush(rdram);
        }
    }

    void raise()
    {
        if (!g_ram || g_raised || !g_ram[g_game.flipPending] || !g_game.mayRaise())
            return;
        if (g_runtime->eeScheduler().dispatchIrqHandler(false, kIntcVBlankStart, g_game.vblankHandler))
        {
            g_raised = true;
            g_raisedCount.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void frameStarted(const uint8_t *rdram)
    {
        if (!rdram[g_game.flipPending])
            g_raised = false;
        raise();
    }

    uint64_t raisedCount() { return g_raisedCount.load(std::memory_order_relaxed); }

    void install(PS2Runtime &runtime, const Game &game)
    {
        g_runtime = &runtime;
        g_ram = runtime.memory().getRDRAM();
        g_game = game;
        runtime.replaceFunction(game.vblankHandler, &vblankHandler);
        runtime.replaceFunction(game.dmaQueue, &dmaQueue);
        runtime.replaceFunction(game.packetFlush, &packetFlush);
    }
}
