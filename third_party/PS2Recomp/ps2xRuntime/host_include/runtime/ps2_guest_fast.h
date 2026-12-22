// [sa] What the converted code's macros expand to on a computer (docs/PERFORMANCE.md "The converted code's own machine code"): the
// same results as ps2_runtime_macros.h and ps2_runtime.h, in a form the compiler makes better code of.
//
// Last in the converted code's precompiled header (CMakeLists.txt, SA_GUEST_FAST); the host's own sources never see it. Not in the two
// headers themselves: the phones' game packs are held to their text (tools/pack_abi_check.py).
#pragma once

#include <cstring>
#include "ps2_recompiled_functions.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"

#if !defined(FAST_ENTRY) // the second versions (ps2_fast_functions.h) have their own
// ---- Registers ----------------------------------------------------------------------------------------------------------
// A general register is 128 bits, and nearly every instruction writes its low 64. Read through a 128-bit load, a value written just
// before is not forwarded from the processor's store buffer: the load waits until the store has reached the cache, ten cycles and
// more, and it was often an address. So the low part is read as what it is. The register's number is a template argument: no
// "is it $zero" test is left in the converted functions, which also leaves the profile fewer counters. (A value for $zero is worked
// out and dropped; the converted code loads nothing into $zero.)
template <typename T, int Reg>
[[gnu::always_inline]] inline T ps2Gpr(const R5900Context *ctx)
{
    if constexpr (Reg == 0)
        return T(0);
    else
    {
        T value;
        std::memcpy(&value, &ctx->r[Reg], sizeof(value));
        return value;
    }
}

template <int Reg>
[[gnu::always_inline]] inline void ps2SetGpr(R5900Context *ctx, int64_t value)
{
    if constexpr (Reg != 0)
        std::memcpy(&ctx->r[Reg], &value, sizeof(value));
}

// All 128 bits of a register, read when they are used: as halves where they are only copied (the half just written is still in a
// processor register then), as a vector for everything else
template <int Reg>
struct Ps2GprQuad
{
    const R5900Context *ctx;
    [[gnu::always_inline]] uint64_t half(int i) const
    {
        uint64_t value = 0u;
        if constexpr (Reg != 0)
            std::memcpy(&value, reinterpret_cast<const uint8_t *>(&ctx->r[Reg]) + i * 8, sizeof(value));
        return value;
    }
    [[gnu::always_inline]] operator __m128i() const
    {
        if constexpr (Reg == 0)
            return _mm_setzero_si128();
        else
            return ctx->r[Reg];
    }
};

template <int Reg>
[[gnu::always_inline]] inline void ps2SetGprQuad(R5900Context *ctx, __m128i value)
{
    ctx->r[Reg] = value;
}

template <int Reg, int From>
[[gnu::always_inline]] inline void ps2SetGprQuad(R5900Context *ctx, Ps2GprQuad<From> value)
{
    const uint64_t halves[2] = {value.half(0), value.half(1)};
    std::memcpy(&ctx->r[Reg], halves, sizeof(halves));
}

[[gnu::always_inline]] inline void ps2WriteQuad(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, __m128i value, uint32_t pc)
{
    ps2Write<__m128i>(rdram, ctx, runtime, addr, value, pc);
}

template <int Reg>
[[gnu::always_inline]] inline void ps2WriteQuad(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, Ps2GprQuad<Reg> value, uint32_t pc)
{
    if (addr < g_ps2FastWriteLimit) [[likely]]
    {
        const uint64_t halves[2] = {value.half(0), value.half(1)};
        std::memcpy(rdram + addr, halves, sizeof(halves));
    }
    else
        ps2WriteChecked<__m128i>(rdram, ctx, runtime, addr, value, pc);
}

#undef GPR_U32
#undef GPR_S32
#undef GPR_U64
#undef GPR_S64
#undef GPR_VEC
#undef SET_GPR_U32
#undef SET_GPR_ZE32
#undef SET_GPR_S32
#undef SET_GPR_U64
#undef SET_GPR_VEC
#undef WRITE128
#define GPR_U32(ctx_ptr, reg_idx) (ps2Gpr<uint32_t, (reg_idx)>(ctx_ptr))
#define GPR_S32(ctx_ptr, reg_idx) (ps2Gpr<int32_t, (reg_idx)>(ctx_ptr))
#define GPR_U64(ctx_ptr, reg_idx) (ps2Gpr<uint64_t, (reg_idx)>(ctx_ptr))
#define GPR_S64(ctx_ptr, reg_idx) (ps2Gpr<int64_t, (reg_idx)>(ctx_ptr))
#define GPR_VEC(ctx_ptr, reg_idx) (Ps2GprQuad<(reg_idx)>{ctx_ptr})
#define SET_GPR_U32(ctx_ptr, reg_idx, val) ps2SetGpr<(reg_idx)>(ctx_ptr, (int64_t)(int32_t)(val))
#define SET_GPR_ZE32(ctx_ptr, reg_idx, val) ps2SetGpr<(reg_idx)>(ctx_ptr, (int64_t)(uint32_t)(val))
#define SET_GPR_S32(ctx_ptr, reg_idx, val) ps2SetGpr<(reg_idx)>(ctx_ptr, (int64_t)(int32_t)(val))
#define SET_GPR_U64(ctx_ptr, reg_idx, val) ps2SetGpr<(reg_idx)>(ctx_ptr, (int64_t)(val))
#define SET_GPR_VEC(ctx_ptr, reg_idx, val)            \
    do                                                \
    {                                                 \
        if constexpr ((reg_idx) != 0)                 \
            ps2SetGprQuad<(reg_idx)>(ctx_ptr, (val)); \
    } while (0)
#define WRITE128(addr, val) ps2WriteQuad(rdram, ctx, runtime, (uint32_t)(addr), (val), ps2AccessPc)

#endif

// ---- Calls --------------------------------------------------------------------------------------------------------------
// PS2Runtime::dispatchGuestBranch looks every target up in the function table and calls through the pointer: the compiler never sees
// which function runs and cannot inline a small one, or place it near its caller. Here the pointer read from the table is compared
// with the function of that address; when it is that one (no hook in its place) the call is a direct one. Everything else is
// unchanged: the same cycles charged, the same checks after the call, hooks and the slow path as before.

// The function that runs at a guest address: from the list the build writes (CMakeLists.txt). The second version of a busy function
// (tools/fast_functions.py) is the one in the table while SA_FAST_FUNCS is on, so it is the one compared with and called.
template <uint32_t Address>
struct Ps2GuestFunction
{
    static constexpr PS2Runtime::RecompiledFunction call = nullptr;
};
template <uint32_t Address>
struct Ps2GuestSecond
{
    static constexpr PS2Runtime::RecompiledFunction call = Ps2GuestFunction<Address>::call;
};
#define PS2_GUEST_FUNCTION(address, name)                            \
    template <>                                                      \
    struct Ps2GuestFunction<address>                                 \
    {                                                                \
        static constexpr PS2Runtime::RecompiledFunction call = name; \
    };
#define PS2_GUEST_SECOND(address, name)                                                 \
    PS2_GUEST_CC void name(uint8_t *, R5900Context *__restrict, PS2Runtime *);          \
    template <>                                                                         \
    struct Ps2GuestSecond<address>                                                      \
    {                                                                                   \
        static constexpr PS2Runtime::RecompiledFunction call = name;                    \
    };
#include PS2_GUEST_FUNCTIONS
#undef PS2_GUEST_FUNCTION
#undef PS2_GUEST_SECOND

namespace ps2_guest_fast
{
    // PS2Runtime keeps its clock and its stop flag private; an explicit instantiation may name them
    template <auto Clock, auto Stop>
    struct Members
    {
        friend inline EeFastClock *clockOf(PS2Runtime &runtime) { return runtime.*Clock; }
        friend inline bool stopping(PS2Runtime &runtime) { return (runtime.*Stop).load(std::memory_order_relaxed); }
    };
    inline EeFastClock *clockOf(PS2Runtime &runtime);
    inline bool stopping(PS2Runtime &runtime);
    template struct Members<&PS2Runtime::m_eeClock, &PS2Runtime::m_stopRequested>;
}

// dispatchGuestBranch's call case for a target known when compiling
template <uint32_t Target>
[[gnu::always_inline]] inline bool ps2CallGuest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t targetPc, uint32_t sourcePc,
                                                uint32_t fallthroughPc, PS2Runtime::GuestBranchKind kind, const char *debugName)
{
    constexpr PS2Runtime::RecompiledFunction own = Ps2GuestSecond<Target>::call;
    if constexpr (own != nullptr)
    {
        EeFastClock *const clock = ps2_guest_fast::clockOf(*runtime);
        if (clock && g_ps2RecompiledFunctionTable[(Target - g_ps2RecompiledFunctionTableBase) >> 2] == own &&
            clock->tryAdvance(EeFastClock::kDispatchCycles)) [[likely]]
        {
            ctx->pc = Target;
            own(rdram, ctx, runtime);
            if (ps2_guest_fast::stopping(*runtime) || ctx->pc == 0u || g_checkpointUnwind) [[unlikely]]
                return false;
            if (ctx->pc == Target)
                ctx->pc = fallthroughPc;
            return ctx->pc == fallthroughPc;
        }
    }
    return runtime->dispatchGuestBranch(rdram, ctx, targetPc, sourcePc, fallthroughPc, kind, debugName);
}

// The converted code says `if (!runtime->dispatchGuestBranch(rdram, ctx, target, ...))`. The macro's first part (a static function's
// address) only ends the `runtime->` in front of it; the value is the second part's.
#pragma clang diagnostic ignored "-Wunused-value"
#pragma clang diagnostic ignored "-Wpointer-bool-conversion"
#define dispatchGuestBranch(rdram_, ctx_, target, source, fallthrough, kind, name)                                              \
    getIoPaths, !ps2CallGuest<__builtin_constant_p(target) ? (target) : 0u>(rdram_, ctx_, runtime, target, source, fallthrough, \
                                                                             kind, name)
