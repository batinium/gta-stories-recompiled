// [sa] A second thread that runs guest code on its own copy of guest RAM while the EE executor goes on (the experiment
// SA_PARDRAW, src/game/sa_pardraw.cpp). It has a PS2Runtime of its own that is never initialized or run, only passed to guest
// functions: own I/O registers and clock; the GS and the VIF1 / GIF work are the main runtime's. At most one exists. Without
// the switch none is attached: g_ps2Side stays null and everything runs as without this file.
// Its own scratchpad takes a build with SA_PARDRAW_BUILD=1 (ps2_side_scratchpad.h): the recompiled code reaches the scratchpad
// through one global pointer otherwise.
// In host_include, not include: the recompiled code does not see it, and the released game packs stay valid.
#pragma once

#include "ps2_runtime.h"
#include "runtime/ee_fast_clock.h"
#include "runtime/ee_scheduler.h"

#include <atomic>
#include <cstdint>
#include <vector>

struct Ps2SideExecutor
{
    std::atomic<bool> pending{false};       // an interrupt waits: the next safe point calls checkpoint()
    std::atomic<uint64_t> deadline{0u};     // none
    EeFastClock clock{0u, ~0ull, 0u, &pending, &deadline, 31u}; // never advances
    void (*checkpoint)(Ps2SideExecutor &) = nullptr;               // a safe point with `pending` set
    void (*dmacDone)(Ps2SideExecutor &, uint32_t cause) = nullptr; // a DMA channel of the side's memory finished
    bool (*mainDmacDone)(uint32_t cause) = nullptr; // a DMA channel of the main memory finished; true: taken, no interrupt is raised
    PS2Runtime *runtime = nullptr, *main = nullptr;
    PS2Memory *memory = nullptr, *front = nullptr; // theirs
    std::atomic<bool> walkDone{false}; // its VIF1 chain walk (ps2_chain_async.h) has read it all: the channel completes at a safe point
    void noteWalkDone() // the walk's thread
    {
        walkDone.store(true);
        pending.store(true);
    }
    // The checkpoint is called from a function that may not throw (a loop's, PS2Runtime::eeCheckpointDueSlow): to leave the guest code
    // it sets `unwind` instead, and every function returns to its caller as at a checkpoint of the game thread
    bool noThrow = false, unwind = false;
    bool muteKicks = false; // the side's VIF1 / GIF work goes nowhere (the compare mode runs the draw twice)

    // Before the game runs: `own` becomes the side's runtime over `ram` (not owned), next to `mainRuntime`
    void attach(PS2Runtime &own, PS2Runtime &mainRuntime, uint8_t *ram);
    void copyState(); // I/O registers, scratchpad and VU0 memory of the main runtime; both executors idle
    void enterThread(); // once, on the side's thread
    static bool perThreadScratchpad(); // false: not this build, there can be no side executor
};

inline Ps2SideExecutor *g_ps2Side = nullptr;
inline thread_local bool t_ps2SideThread = false; // this is the side executor's thread
// The side thread runs: the EE executor takes no checkpoint (its unwind flag is shared), so interrupts wait until it is done
inline std::atomic<bool> g_ps2SideBusy{false};

inline bool ps2IsSide(const PS2Runtime *runtime) { return g_ps2Side && g_ps2Side->runtime == runtime; }
inline PS2Runtime *ps2MainOf(PS2Runtime *runtime) { return ps2IsSide(runtime) ? g_ps2Side->main : runtime; }
// The memory that has the GS registers and the render worker's VIF1 / GIF state for the side's memory; null: not the side's
inline PS2Memory *ps2FrontOf(const PS2Memory *memory) { return g_ps2Side && g_ps2Side->memory == memory ? g_ps2Side->front : nullptr; }
inline bool ps2SideMuted(const PS2Memory *memory) { return ps2FrontOf(memory) && g_ps2Side->muteKicks; }

void ps2ClearCheckpointUnwind(); // ps2_runtime.cpp: "unwind to the scheduler" is over, for this thread

// EE executor thread: the enabled handlers of an interrupt (unordered)
std::vector<EeIrqHandler> ps2IrqHandlers(EeScheduler &scheduler, bool dmac, uint32_t cause);
