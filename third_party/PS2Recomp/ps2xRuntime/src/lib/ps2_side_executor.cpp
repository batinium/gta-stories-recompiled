// [sa] See runtime/ps2_side_executor.h.
#include "runtime/ps2_side_executor.h"
#include "runtime/ps2_write_watch.h"

#include <cstring>
#include <unordered_map>

// The classes' headers are part of the game packs' interface and must not change, so the few private members needed here are
// reached through explicit template instantiations, which may name them.
namespace
{
    template <typename Tag, typename Tag::Member M>
    struct Open
    {
        friend typename Tag::Member member(Tag) { return M; }
    };
    struct IoRegisters
    {
        using Member = std::unordered_map<uint32_t, uint32_t> PS2Memory::*;
        friend Member member(IoRegisters);
    };
    struct Clock
    {
        using Member = EeFastClock *PS2Runtime::*;
        friend Member member(Clock);
    };
    struct IntcHandlers
    {
        using Member = std::unordered_map<int, EeIrqHandler> EeScheduler::*;
        friend Member member(IntcHandlers);
    };
    struct DmacHandlers
    {
        using Member = std::unordered_map<int, EeIrqHandler> EeScheduler::*;
        friend Member member(DmacHandlers);
    };
    template struct Open<IoRegisters, &PS2Memory::m_ioRegisters>;
    struct Vu0Generation
    {
        using Member = std::atomic<uint64_t> PS2Memory::*;
        friend Member member(Vu0Generation);
    };
    template struct Open<Vu0Generation, &PS2Memory::m_vu0CodeGeneration>;
    template struct Open<Clock, &PS2Runtime::m_eeClock>;
    template struct Open<IntcHandlers, &EeScheduler::m_intcHandlers>;
    template struct Open<DmacHandlers, &EeScheduler::m_dmacHandlers>;
}

void Ps2SideExecutor::attach(PS2Runtime &own, PS2Runtime &mainRuntime, uint8_t *ram)
{
    runtime = &own;
    main = &mainRuntime;
    memory = &own.memory();
    front = &mainRuntime.memory();
    memory->initialize(4096u); // the registers, VU and GS memory; the RAM is replaced
    ps2writewatch::release(memory->m_rdram);
    memory->m_rdram = ram;
    memory->setGifArbiter(&mainRuntime.gifArbiter());
    ps2SetScratchpadHostPtr(front->getScratchpad()); // a PS2Memory takes this global when it is made
    own.*member(Clock{}) = &clock;
    g_ps2Side = this;
}

void Ps2SideExecutor::copyState()
{
    memory->*member(IoRegisters{}) = front->*member(IoRegisters{});
    std::memcpy(memory->getScratchpad(), front->getScratchpad(), PS2_SCRATCHPAD_SIZE);
    if (std::memcmp(memory->getVU0Code(), front->getVU0Code(), PS2_VU0_CODE_SIZE) != 0)
    {
        std::memcpy(memory->getVU0Code(), front->getVU0Code(), PS2_VU0_CODE_SIZE);
        ++(memory->*member(Vu0Generation{})); // what was worked out for the old program is asked for again
    }
    std::memcpy(memory->getVU0Data(), front->getVU0Data(), PS2_VU0_DATA_SIZE);
}

bool Ps2SideExecutor::perThreadScratchpad()
{
#ifdef PS2X_SIDE_SCRATCHPAD
    return true;
#else
    return false;
#endif
}

void Ps2SideExecutor::enterThread()
{
    t_ps2SideThread = true;
#ifdef PS2X_SIDE_SCRATCHPAD
    t_ps2ScratchpadShift = memory->getScratchpad() - front->getScratchpad();
#endif
}

std::vector<EeIrqHandler> ps2IrqHandlers(EeScheduler &scheduler, bool dmac, uint32_t cause)
{
    std::vector<EeIrqHandler> found;
    for (const auto &entry : dmac ? scheduler.*member(DmacHandlers{}) : scheduler.*member(IntcHandlers{}))
        if (entry.second.enabled && entry.second.cause == cause && entry.second.handler != 0u)
            found.push_back(entry.second);
    return found;
}
