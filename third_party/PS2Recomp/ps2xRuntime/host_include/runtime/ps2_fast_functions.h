// [sa] Second versions of the busiest recompiled functions, with the guest's registers in host registers (tools/fast_functions.py
// writes them, docs/PERFORMANCE.md "Guest registers in host registers"). This header is what those files are compiled with: the
// helpers for the register halves and the memory accesses, and, with FAST_VERIFY, the recorder that proves them equal.
//
// The check (SA_EE_VERIFY=1, a build made with SA_FAST_VERIFY_BUILD=1): the first version runs for real and everything it exchanges
// with the rest of the machine is written down - each load and its value, each store, each call with the whole register file
// before and after it, each scheduler stop. Then the second version runs on the same registers against that list: its loads are
// answered from it, its stores and calls have to be the same ones in the same order with the same values, and nothing of it
// reaches the guest. At the end all registers have to be equal. That works for any function, whatever it calls.
#pragma once

#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

struct Ps2FastFunction
{
    uint32_t address, end;
    PS2Runtime::RecompiledFunction fast;
    PS2Runtime::RecompiledFunction both; // SA_EE_VERIFY: runs the first version and checks the second; nullptr: not in this build
};

// Called by the generated files when the program (or the game pack) is loaded; the list ends with address 0. Weak in the pack: an app
// from before these versions does not have it and runs the first ones.
#if defined(__ANDROID__)
__attribute__((weak))
#endif
bool ps2RegisterFastFunctions(const Ps2FastFunction *list);
// Puts them into the function table, before any hook: hooks then wrap them like any recompiled function. `skip(address)`: leave
// this one out. verify: the checked pairs instead. Returns how many.
size_t ps2InstallFastFunctions(PS2Runtime &runtime, bool verify, bool (*skip)(uint32_t address));
// While the game runs: the first versions (false) or the second ones (true) from the next call on, to compare their speed at one spot.
// Both can be resumed at each other's stops. A function under a hook keeps the version it was installed with. Returns how many changed.
size_t ps2SwitchFastFunctions(bool fast);

// ---- register halves ----------------------------------------------------------------------------------------------------------
inline uint64_t fastLow(__m128i v) { return static_cast<uint64_t>(_mm_cvtsi128_si64(v)); }
inline __m128i fastSetLow(__m128i v, uint64_t low) { return _mm_insert_epi64(v, static_cast<long long>(low), 0); }
inline __m128i fastPair(uint64_t low, uint64_t high) { return _mm_set_epi64x(static_cast<long long>(high), static_cast<long long>(low)); }
inline void fastSplit(uint64_t &low, uint64_t &high, __m128i v)
{
    uint64_t halves[2];
    std::memcpy(halves, &v, 16);
    low = halves[0];
    high = halves[1];
}

#define FAST_LOAD_LOW(n) std::memcpy(&g##n, &ctx->r[n], 8)
#define FAST_LOAD_HIGH(n) std::memcpy(&h##n, reinterpret_cast<const char *>(&ctx->r[n]) + 8, 8)
#define FAST_STORE_LOW(n) std::memcpy(&ctx->r[n], &g##n, 8)
#define FAST_STORE_HIGH(n) std::memcpy(reinterpret_cast<char *>(&ctx->r[n]) + 8, &h##n, 8)
#define FAST_ELSEWHERE(first) first(rdram, ctx, runtime) // entered where only the first version can be

// ---- guest memory: ps2Read / ps2Write with the limits in host registers and the scratchpad (the collision code's stack) in place --
template <typename T>
inline T fastRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint32_t pc, uint32_t limit, const uint8_t *scratch)
{
    T value;
    if (addr < limit) [[likely]]
    {
        std::memcpy(&value, rdram + addr, sizeof(T));
        return value;
    }
    const uint32_t off = ps2ScratchOffset<sizeof(T)>(addr);
    if (off != ~0u && limit != 0u) // limit 0: a debug watch is armed
    {
        std::memcpy(&value, scratch + off, sizeof(T));
        return value;
    }
    return ps2ReadChecked<T>(rdram, ctx, runtime, addr, pc);
}

template <typename T>
inline void fastWrite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, T value, uint32_t pc, uint32_t limit, uint8_t *scratch)
{
    if (addr < limit) [[likely]]
    {
        std::memcpy(rdram + addr, &value, sizeof(T));
        return;
    }
    const uint32_t off = ps2ScratchOffset<sizeof(T)>(addr);
    if (off != ~0u && limit != 0u)
        std::memcpy(scratch + off, &value, sizeof(T));
    else
        ps2WriteChecked<T>(rdram, ctx, runtime, addr, value, pc);
}

// ---- the recorder ---------------------------------------------------------------------------------------------------------------
namespace ps2fastverify
{
    void check(uint32_t address, PS2Runtime::RecompiledFunction first, PS2Runtime::RecompiledFunction second, uint8_t *rdram, R5900Context *ctx,
               PS2Runtime *runtime);
    bool recording();                                                                       // else: replaying
    void note(char kind, uint32_t size, uint32_t address, uint64_t low, uint64_t high);     // recording: one event
    void expect(char kind, uint32_t size, uint32_t address, uint64_t &low, uint64_t &high); // replaying: the next event; a load's value comes back
    // a call that gets the whole context; `run` does it when recording. vu0: only the VU0 registers take part
    bool call(uint32_t target, uint32_t from, bool vu0, R5900Context *ctx, bool (*run)(void *), void *what);

    template <typename T>
    inline T read(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint32_t pc)
    {
        uint64_t half[2] = {};
        T value;
        if (recording())
        {
            value = ps2Read<T>(rdram, ctx, runtime, addr, pc);
            std::memcpy(half, &value, sizeof(T));
            note('r', sizeof(T), addr, half[0], half[1]);
            return value;
        }
        expect('r', sizeof(T), addr, half[0], half[1]);
        std::memcpy(&value, half, sizeof(T));
        return value;
    }

    template <typename T>
    inline void write(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, T value, uint32_t pc)
    {
        uint64_t half[2] = {};
        std::memcpy(half, &value, sizeof(T));
        if (recording())
        {
            note('w', sizeof(T), addr, half[0], half[1]);
            ps2Write<T>(rdram, ctx, runtime, addr, value, pc);
        }
        else
            expect('w', sizeof(T), addr, half[0], half[1]);
    }

    template <typename Run>
    inline bool callWith(uint32_t target, uint32_t from, bool vu0, R5900Context *ctx, Run run)
    {
        return call(target, from, vu0, ctx, [](void *r) { return (*static_cast<Run *>(r))(); }, &run);
    }

    // stands in for PS2Runtime in both versions under check
    struct Runtime
    {
        PS2Runtime *runtime;

        bool dispatchGuestBranch(uint8_t *rdram, R5900Context *ctx, uint32_t target, uint32_t from, uint32_t back, PS2Runtime::GuestBranchKind kind, const char *name)
        {
            return callWith(target, from, false, ctx, [&] { return runtime->dispatchGuestBranch(rdram, ctx, target, from, back, kind, name); });
        }
        bool jump(PS2Runtime::RecompiledFunction fn, uint8_t *rdram, R5900Context *ctx)
        {
            return callWith(0u, 0u, false, ctx, [&] { return fn(rdram, ctx, runtime), true; });
        }
        bool eeCheckpointDue()
        {
            uint64_t due = 0, unused = 0;
            if (!recording())
                return expect('s', 0u, 0u, due, unused), due != 0u;
            due = runtime->eeCheckpointDue() ? 1u : 0u;
            note('s', 0u, 0u, due, 0u);
            return due != 0u;
        }
        void executeVU0Microprogram(uint8_t *rdram, R5900Context *ctx, uint32_t at)
        {
            callWith(at, 0u, true, ctx, [&] { return runtime->executeVU0Microprogram(rdram, ctx, at), true; });
        }
        void handleBreak(uint8_t *rdram, R5900Context *ctx)
        {
            callWith(0u, 1u, false, ctx, [&] { return runtime->handleBreak(rdram, ctx), true; });
        }
        void SignalException(R5900Context *ctx, PS2Exception e)
        {
            callWith(0u, 2u, false, ctx, [&] { return runtime->SignalException(ctx, e), true; });
        }
        uint32_t Load32(uint8_t *rdram, R5900Context *ctx, uint32_t addr) { return read<uint32_t>(rdram, ctx, runtime, addr, ~0u); }
        void Store32(uint8_t *rdram, R5900Context *ctx, uint32_t addr, uint32_t v) { write<uint32_t>(rdram, ctx, runtime, addr, v, ~0u); }
        void Store64(uint8_t *rdram, R5900Context *ctx, uint32_t addr, uint64_t v) { write<uint64_t>(rdram, ctx, runtime, addr, v, ~0u); }
    };
}

#undef READ8
#undef READ16
#undef READ32
#undef READ64
#undef READ128
#undef WRITE8
#undef WRITE16
#undef WRITE32
#undef WRITE64
#undef WRITE128
#if defined(FAST_VERIFY)
#define FAST_ENTRY() ps2fastverify::Runtime checked{runtime}
#define FAST_LIMITS() (void)0
#define FAST_READ_(T, addr) ps2fastverify::read<T>(rdram, ctx, runtime, uint32_t(addr), ps2AccessPc)
#define FAST_WRITE_(T, addr, val) ps2fastverify::write<T>(rdram, ctx, runtime, uint32_t(addr), val, ps2AccessPc)
#define FAST_VU0(at) checked.executeVU0Microprogram(rdram, ctx, at)
// accesses with an address known when the code was made
#undef FAST_READ8
#undef FAST_READ16
#undef FAST_READ32
#undef FAST_READ64
#undef FAST_READ128
#undef FAST_WRITE8
#undef FAST_WRITE16
#undef FAST_WRITE32
#undef FAST_WRITE64
#undef FAST_WRITE128
#define FAST_READ8(addr) ps2fastverify::read<uint8_t>(rdram, ctx, runtime, uint32_t(addr), ~0u)
#define FAST_READ16(addr) ps2fastverify::read<uint16_t>(rdram, ctx, runtime, uint32_t(addr), ~0u)
#define FAST_READ32(addr) ps2fastverify::read<uint32_t>(rdram, ctx, runtime, uint32_t(addr), ~0u)
#define FAST_READ64(addr) ps2fastverify::read<uint64_t>(rdram, ctx, runtime, uint32_t(addr), ~0u)
#define FAST_READ128(addr) ps2fastverify::read<__m128i>(rdram, ctx, runtime, uint32_t(addr), ~0u)
#define FAST_WRITE8(addr, val) ps2fastverify::write<uint8_t>(rdram, ctx, runtime, uint32_t(addr), uint8_t(val), ~0u)
#define FAST_WRITE16(addr, val) ps2fastverify::write<uint16_t>(rdram, ctx, runtime, uint32_t(addr), uint16_t(val), ~0u)
#define FAST_WRITE32(addr, val) ps2fastverify::write<uint32_t>(rdram, ctx, runtime, uint32_t(addr), uint32_t(val), ~0u)
#define FAST_WRITE64(addr, val) ps2fastverify::write<uint64_t>(rdram, ctx, runtime, uint32_t(addr), uint64_t(val), ~0u)
#define FAST_WRITE128(addr, val) ps2fastverify::write<__m128i>(rdram, ctx, runtime, uint32_t(addr), (val), ~0u)
#else
#define FAST_ENTRY()                                                                       \
    [[maybe_unused]] uint32_t limitRead = g_ps2FastReadLimit, limitWrite = g_ps2FastWriteLimit; \
    [[maybe_unused]] uint8_t *scratch = ps2GetScratchpadHostPtr() // this thread's (ps2_side_scratchpad.h)
#define FAST_LIMITS() (limitRead = g_ps2FastReadLimit, limitWrite = g_ps2FastWriteLimit)
#define FAST_READ_(T, addr) fastRead<T>(rdram, ctx, runtime, uint32_t(addr), ps2AccessPc, limitRead, scratch)
#define FAST_WRITE_(T, addr, val) fastWrite<T>(rdram, ctx, runtime, uint32_t(addr), val, ps2AccessPc, limitWrite, scratch)
#define FAST_VU0(at) runtime->executeVU0Microprogram(rdram, ctx, at)
#endif
#define READ8(addr) FAST_READ_(uint8_t, addr)
#define READ16(addr) FAST_READ_(uint16_t, addr)
#define READ32(addr) FAST_READ_(uint32_t, addr)
#define READ64(addr) FAST_READ_(uint64_t, addr)
#define READ128(addr) FAST_READ_(__m128i, addr)
#define WRITE8(addr, val) FAST_WRITE_(uint8_t, addr, uint8_t(val))
#define WRITE16(addr, val) FAST_WRITE_(uint16_t, addr, uint16_t(val))
#define WRITE32(addr, val) FAST_WRITE_(uint32_t, addr, uint32_t(val))
#define WRITE64(addr, val) FAST_WRITE_(uint64_t, addr, uint64_t(val))
#define WRITE128(addr, val) FAST_WRITE_(__m128i, addr, (val))

// The generated files call a function whose address is known directly (the build names the header, SA_GUEST_FAST); the recorder's
// stand-in takes every call itself
#if defined(PS2_GUEST_FAST_HEADER) && !defined(FAST_VERIFY)
#include PS2_GUEST_FAST_HEADER
#endif
