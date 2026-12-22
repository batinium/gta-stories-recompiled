// [core] RenderWare's flip, taken as soon as the game has finished a picture instead of at the next VBlank. Both games are
// RenderWare games and pace their frames the same way (San Andreas: src/game/sa_timing.cpp, Bully: games/bully/pacing.cpp);
// this is the part of it that is RenderWare's, written once. Each game keeps its own clock, frame limit and modes.
//
// RenderWare puts the flip into its DMA queue: the queue processor stops at it (the "flip pending" byte) and only the VBlank-start
// handler takes it. With host pacing the handler is run for it at once (EeScheduler::dispatchIrqHandler, that handler only; the
// other VBlank consumers keep the emulated 60 Hz VBlank), wherever the game may be waiting for it: after the queue processor ran,
// before the packet buffer flush (which waits for the other buffer, which may wait for the flip) and at the start of each game
// frame. The handler reads GS CSR for the field bit; with host pacing that read does not wait for the renderer.
//
// The game hands in its addresses and its answers through Game (docs/SHARED_CODE.md, way 2). Game thread only, except
// raisedCount().
#pragma once

#include "ps2_runtime.h"

#include <cstdint>

namespace core::rw::flip
{
    struct Game
    {
        // RenderWare's functions in the game: the VBlank-start handler (takes the pending flip), the DMA queue processor (may stop
        // at a flip), the packet buffer flush; and the byte that says the queue stopped at a flip
        uint32_t vblankHandler = 0, dmaQueue = 0, packetFlush = 0, flipPending = 0;
        // what the hooks call as the originals (each game looks them up its own way)
        PS2Runtime::RecompiledFunction vblankOriginal = nullptr, dmaQueueOriginal = nullptr, packetFlushOriginal = nullptr;

        // may a pending flip be taken now, outside a VBlank (host pacing on, RenderWare up)
        bool (*mayRaise)() = nullptr;
        // the handler's GS CSR read without the renderer's fence, this run
        bool (*csrNoFence)() = nullptr;
        // true: the fence setting is written around every handler run (Bully: csrNoFence(), then false); false: only around a
        // run without the fence (San Andreas)
        bool fenceEveryRun = false;
        // the handler took a flip: the game's own counting (game thread), before the frame is shown
        void (*flipped)() = nullptr;
        // after flipped(): show the frame now (host pacing)? If not, vblankFlip() when the game has one
        bool (*showAtFlip)() = nullptr;
        void (*vblankFlip)() = nullptr;
        // optional, the game's own work around RenderWare's: before the queue processor; after the flush's raise() and
        // before the flush; after the flush came back (not when it was unwound)
        void (*beforeQueue)(uint8_t *rdram) = nullptr;
        void (*beforeFlush)(uint8_t *rdram, PS2Runtime *runtime) = nullptr;
        void (*afterFlush)(uint8_t *rdram) = nullptr;
        // optional, for a game that runs part of its drawing on a second thread (San Andreas' SA_PARDRAW experiment):
        // flipMuted: a flip the handler took on this thread is not one of the game's frames (not counted, not shown);
        // flipElsewhere: after the queue processor and before the flush, true = another thread takes this flip, so no raise();
        // ownFlush: after the flush's raise(), true = the game ran the flush itself (beforeFlush / afterFlush skipped)
        bool (*flipMuted)(PS2Runtime *runtime) = nullptr;
        bool (*flipElsewhere)(uint8_t *rdram, PS2Runtime *runtime) = nullptr;
        bool (*ownFlush)(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) = nullptr;
    };

    // Main thread, after the ELF is loaded: replaces the three functions. mayRaise, csrNoFence, flipped and showAtFlip are required.
    void install(PS2Runtime &runtime, const Game &game);

    // the queue stopped at a flip: run the handler for it now (once, until the handler ran)
    void raise();
    // at the start of a game frame with host pacing: a handler run asked for a flip that is no longer pending is over; raise()
    void frameStarted(const uint8_t *rdram);
    // handler runs raise() got (any thread)
    uint64_t raisedCount();
}
