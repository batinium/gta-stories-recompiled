// [sa] Second versions of the untimed VU1 programs (runtime/ps2_vu1_untimed.h): tools/vu1_fast.py writes them from the
// generated program words. The same instructions with the same results, but the registers are local variables over whole
// blocks, the Q / clip / MAC latencies are worked out where the code is written, a clamp is left out where the value is
// known to be clamped already, and a run of RNEXTs whose values nobody reads is one step. docs/PERFORMANCE.md "Untimed VU1 programs".
#pragma once

#include "runtime/ps2_vu1_untimed.h"
#include <atomic>
#include <cmath>
#include <cstring>

// Runs from startPc. true: the program ended. false: vu.error is set, or the fast version has no way in at vu.s.pc (nothing of
// that pair has run): the untimed version goes on there with the same state.
using Vu1FastFn = bool (*)(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs);
struct Vu1FastProgram
{
    const char *name; // the untimed program's
    const uint32_t *code;
    uint32_t bytes;
    Vu1FastFn fn;
    const uint64_t *used; // 32 words, a bit per instruction pair of the 16 KB that can run from the program's start; null: not known
};

// weak: a compiled pack (Android) may be newer than the game that loads it
#if defined(_WIN32)
bool vu1RegisterFast(const Vu1FastProgram *programs, size_t count);
#else
bool vu1RegisterFast(const Vu1FastProgram *programs, size_t count) __attribute__((weak));
#endif

// The program from startPc to its end: the fast version where there is one, else (or from where it stops) the untimed one.
// SA_UNTIMED_FAST=0 / `untimed fast 0`: the untimed versions only.
Vu1UntimedResult vu1RunUntimed(const Vu1UntimedProgram &program, Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs);
// the code memory holds every word of the program that can run (the rest may be another program's); false when that is not known
bool vu1UsedWordsMatch(const Vu1UntimedProgram &program, const uint8_t *vuCode);
extern int g_vu1FastMode;           // 0 off, 1 on, 2 both and compared (SA_UNTIMED_FAST=verify)
extern std::atomic<uint64_t> g_vu1FastRuns, g_vu1FastLeft; // programs started fast; of those, the ones the untimed version ended

namespace Vu1Fast
{
    using vu1v::V;

#if defined(PS2X_VU1V_VECTOR)
    VU1_FORCEINLINE V vf0() { return _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f); }
    template <int C> VU1_FORCEINLINE V lane(V v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(C, C, C, C)); }
    template <int C> VU1_FORCEINLINE float scalar(V v) { return _mm_cvtss_f32(lane<C>(v)); }
    template <unsigned Mask> VU1_FORCEINLINE V blend(V old, V value) { return _mm_blend_ps(old, value, static_cast<int>(Mask)); }
    // = vu1v::operand, one compare less: the magnitude limited to the largest float, 0 below the smallest normal one
    VU1_FORCEINLINE V clean(V value)
    {
        const __m128i bits = _mm_castps_si128(value);
        const __m128i sign = _mm_and_si128(bits, _mm_set1_epi32(static_cast<int>(0x80000000u)));
        const __m128i magnitude = _mm_andnot_si128(_mm_set1_epi32(static_cast<int>(0x80000000u)), bits);
        const __m128i limited = _mm_min_epi32(magnitude, _mm_set1_epi32(0x7F7FFFFF));
        const __m128i normal = _mm_cmpgt_epi32(magnitude, _mm_set1_epi32(0x007FFFFF));
        return _mm_castsi128_ps(_mm_or_si128(sign, _mm_and_si128(limited, normal)));
    }
    // = vu1fast::clipFlags: vs against |w| (w: the register's w in every lane)
    VU1_FORCEINLINE uint32_t clipFlags(V vs, V w)
    {
        static const uint8_t spread[8] = {0x00, 0x01, 0x04, 0x05, 0x10, 0x11, 0x14, 0x15};
        const __m128i top = _mm_set1_epi32(static_cast<int>(0x80000000u));
        const __m128i magnitude = _mm_andnot_si128(top, _mm_castps_si128(w));
        const __m128i limit = _mm_max_epi32(magnitude, _mm_set1_epi32(0x007FFFFF)); // a zero / denormal w: the largest denormal
        const __m128i bits = _mm_castps_si128(vs);
        const unsigned above = static_cast<unsigned>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(bits, limit)))) & 7u;
        const unsigned below = static_cast<unsigned>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(_mm_xor_si128(bits, top), limit)))) & 7u;
        return static_cast<uint32_t>(spread[above]) | (static_cast<uint32_t>(spread[below]) << 1);
    }
    // = vu1v::floatToInt of a clean value: the scales are powers of two, so the float product is exact (or past the range)
    VU1_FORCEINLINE V toInt(V value, float scale)
    {
        const V scaled = _mm_mul_ps(value, _mm_set1_ps(scale));
#if defined(__aarch64__) || defined(_M_ARM64)
        return vreinterpretq_m128_s32(vcvtq_s32_f32(vreinterpretq_f32_m128(scaled))); // saturates, towards zero
#else
        const __m128i past = _mm_castps_si128(_mm_cmpge_ps(scaled, _mm_set1_ps(2147483648.0f))); // 0x80000000 there: one less is the largest
        return _mm_castsi128_ps(_mm_xor_si128(_mm_cvttps_epi32(scaled), past));
#endif
    }
#else
    VU1_FORCEINLINE V vf0() { return V{{0.0f, 0.0f, 0.0f, 1.0f}}; }
    template <int C> VU1_FORCEINLINE V lane(V v) { return vu1v::splat(v.f[C]); }
    template <int C> VU1_FORCEINLINE float scalar(V v) { return v.f[C]; }
    template <unsigned Mask> VU1_FORCEINLINE V blend(V old, V value)
    {
        return V{{(Mask & 1u) ? value.f[0] : old.f[0], (Mask & 2u) ? value.f[1] : old.f[1], (Mask & 4u) ? value.f[2] : old.f[2],
                  (Mask & 8u) ? value.f[3] : old.f[3]}};
    }
    VU1_FORCEINLINE V clean(V value) { return vu1v::operand(value); }
    VU1_FORCEINLINE uint32_t clipFlags(V vs, V w) { return vu1fast::clipFlags(vs.f, w.f); }
    VU1_FORCEINLINE V toInt(V value, float scale) { return vu1v::floatToInt(value, scale); }
#endif

    template <int C> VU1_FORCEINLINE int32_t laneInt(V v) // MTIR
    {
        const float f = scalar<C>(v);
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        return static_cast<int32_t>(static_cast<int16_t>(bits & 0xFFFFu));
    }

    VU1_FORCEINLINE uint32_t bits(float f) // RINIT / RXOR
    {
        uint32_t out;
        std::memcpy(&out, &f, 4);
        return out;
    }

    VU1_FORCEINLINE int32_t loadInt(const uint8_t *p) // ILW
    {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return static_cast<int32_t>(static_cast<int16_t>(v & 0xFFFFu));
    }
    template <unsigned Mask> VU1_FORCEINLINE void storeTo(uint8_t *p, V value)
    {
        float out[4];
        vu1v::store<0xFu>(out, value);
        if constexpr (Mask == 0xFu)
            std::memcpy(p, out, 16);
        else if constexpr (Mask == 0x7u)
            std::memcpy(p, out, 8), std::memcpy(p + 8, &out[2], 4);
        else if constexpr (Mask == 0x3u)
            std::memcpy(p, out, 8);
        else
            for (unsigned c = 0; c < 4u; ++c)
                if (Mask & (1u << c))
                    std::memcpy(p + c * 4u, &out[c], 4);
    }
    template <unsigned Mask> VU1_FORCEINLINE void storeInt(uint8_t *p, int32_t value) // ISW
    {
        const uint32_t v = static_cast<uint32_t>(value) & 0xFFFFu;
        for (unsigned c = 0; c < 4u; ++c)
            if (Mask & (1u << c))
                std::memcpy(p + c * 4u, &v, 4);
    }

    // RNEXT N times. The new bit is bit 22 ^ bit 4, so five steps read only bits that are there already
    template <unsigned N> VU1_FORCEINLINE uint32_t advance(uint32_t r)
    {
        for (unsigned k = 0; k < N / 5u; ++k)
            r = ((r << 5) | (((r >> 18) ^ r) & 0x1Fu)) & 0x007FFFFFu;
        for (unsigned k = 0; k < N % 5u; ++k)
            r = ((r << 1) | (((r >> 22) ^ (r >> 4)) & 1u)) & 0x007FFFFFu;
        return r | 0x3F800000u;
    }

    // the results of Vu1Untimed::div / sqrt / rsqrt (the latency is the generator's)
    VU1_FORCEINLINE float div(float numRaw, float denRaw)
    {
        const float num = vu1fast::operand(numRaw), den = vu1fast::operand(denRaw);
        if (den == 0.0f) [[unlikely]]
            return std::signbit(num) != std::signbit(den) ? -std::numeric_limits<float>::max() : std::numeric_limits<float>::max();
        return vu1fast::result(num / den);
    }
    VU1_FORCEINLINE float sqrt(float value) { return vu1fast::result(std::sqrt(std::fabs(vu1fast::operand(value)))); }
    VU1_FORCEINLINE float rsqrt(float numRaw, float radicandRaw)
    {
        const float num = vu1fast::operand(numRaw), den = std::sqrt(std::fabs(vu1fast::operand(radicandRaw)));
        if (den == 0.0f) [[unlikely]]
            return std::signbit(num) ? -std::numeric_limits<float>::max() : std::numeric_limits<float>::max();
        return vu1fast::result(num / den);
    }

    // ERCPR / ESQRT / ERSQRT (Vu1Untimed::lower): the P pipeline stays in vu, at cycle t
    inline void efu(Vu1UntimedState &vu, int64_t &t, int op, float raw)
    {
        vu.t = static_cast<uint64_t>(t);
        Vu1Untimed::waitEfu(vu);
        float value = vu1fast::operand(raw);
        if (op == 0x7A)
            Vu1Untimed::queueP(vu, value != 0.0f ? 1.0f / value : value, 12u);
        else if (op == 0x78)
            Vu1Untimed::queueP(vu, value >= 0.0f ? std::sqrt(value) : value, 12u);
        else
        {
            if (value >= 0.0f)
            {
                value = std::sqrt(value);
                if (value != 0.0f)
                    value = 1.0f / value;
            }
            Vu1Untimed::queueP(vu, value, 18u);
        }
        t = static_cast<int64_t>(vu.t);
    }
    inline void waitEfu(Vu1UntimedState &vu, int64_t &t)
    {
        vu.t = static_cast<uint64_t>(t);
        Vu1Untimed::waitEfu(vu);
        t = static_cast<int64_t>(vu.t);
    }
    inline void waitP(Vu1UntimedState &vu, int64_t &t)
    {
        vu.t = static_cast<uint64_t>(t);
        Vu1Untimed::waitEfu(vu);
        for (const Vu1UntimedState::PEntry &e : vu.pq)
            if (e.valid && e.ready > vu.t)
                vu.t = e.ready;
        Vu1Untimed::commitP(vu);
        t = static_cast<int64_t>(vu.t);
    }
    VU1_FORCEINLINE float readP(Vu1UntimedState &vu, int64_t t)
    {
        vu.t = static_cast<uint64_t>(t);
        Vu1Untimed::commitP(vu);
        return vu.s.p;
    }

    // clip / MAC results from an earlier block that have landed by cycle t (those of the block itself are the generator's)
    VU1_FORCEINLINE void landFlags(Vu1UntimedState &vu, int64_t t, uint32_t &clip, uint32_t &mac)
    {
        while (vu.fqCount != 0u && static_cast<int64_t>(vu.fq[vu.fqHead].ready) <= t)
        {
            const Vu1UntimedState::FEntry &e = vu.fq[vu.fqHead];
            (e.clip ? clip : mac) = e.value;
            vu.fqHead = (vu.fqHead + 1u) & 15u;
            --vu.fqCount;
        }
    }
    VU1_FORCEINLINE void keepFlag(Vu1UntimedState &vu, int64_t ready, uint32_t value, bool isClip, uint32_t &clip, uint32_t &mac)
    {
        if (vu.fqCount == 16u) // 4 cycles each: the oldest is over (the untimed versions drop it, and with it a clip result nobody read yet)
        {
            const Vu1UntimedState::FEntry &first = vu.fq[vu.fqHead];
            (first.clip ? clip : mac) = first.value;
            vu.fqHead = (vu.fqHead + 1u) & 15u;
            --vu.fqCount;
        }
        Vu1UntimedState::FEntry &e = vu.fq[(vu.fqHead + vu.fqCount++) & 15u];
        e.ready = static_cast<uint64_t>(ready);
        e.value = value;
        e.clip = isClip;
    }

    // XGKICK: the packet goes over from VU memory itself (a copy only when it wraps around). The transfer's cycles - 1, or < 0: not a packet
    inline int64_t kick(Vu1UntimedState &vu, uint32_t qwordAddress)
    {
        const uint32_t first = (qwordAddress * 16u) & 0x3FFFu;
        uint32_t bytes = 0u;
        for (;;)
        {
            if (bytes + 16u > 0x4000u)
                return -1;
            uint64_t tag;
            std::memcpy(&tag, vu.data + ((first + bytes) & 0x3FFFu), 8u);
            const uint32_t nloop = static_cast<uint32_t>(tag & 0x7FFFu), format = static_cast<uint32_t>((tag >> 58) & 3u);
            uint32_t nreg = static_cast<uint32_t>((tag >> 60) & 0xFu);
            if (nreg == 0u)
                nreg = 16u;
            uint32_t tagBytes = 16u;
            if (nloop != 0u)
            {
                if (format == 3u)
                    return -1;
                tagBytes += format == 0u ? nloop * nreg * 16u : format == 1u ? ((nloop * nreg + 1u) & ~1u) * 8u : nloop * 16u;
            }
            if (bytes + tagBytes > 0x4000u)
                return -1;
            bytes += tagBytes;
            if ((tag >> 15) & 1u)
                break;
        }
        if (vu.kick)
        {
            if (first + bytes <= 0x4000u)
                vu.kick(vu.kickCtx, vu.data + first, bytes);
            else
            {
                uint8_t packet[0x4000];
                const uint32_t head = 0x4000u - first;
                std::memcpy(packet, vu.data + first, head);
                std::memcpy(packet + head, vu.data, bytes - head);
                vu.kick(vu.kickCtx, packet, bytes);
            }
        }
        return static_cast<int64_t>(2u * (bytes / 16u)) - 1;
    }
}
