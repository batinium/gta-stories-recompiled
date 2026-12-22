// [sa] The fast versions of the untimed VU1 programs (runtime/ps2_vu1_fast.h): their registration, the choice between the
// two versions, and the comparison of both.
#include "runtime/ps2_vu1_fast.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

int g_vu1FastMode = [] {
    const char *e = std::getenv("SA_UNTIMED_FAST");
    return !e || !*e ? 1 : *e == 'v' ? 2 : *e == '0' ? 0 : 1;
}();
// The two latencies of the untimed code (runtime/ps2_vu1_untimed.h), at the hardware's values; a game may tune them
uint32_t g_vu1UntimedFlagLat = 4u, g_vu1UntimedQAdj = 0u;
std::atomic<uint64_t> g_vu1FastRuns{0}, g_vu1FastLeft{0};

namespace
{
    std::vector<Vu1FastProgram> &registeredFast()
    {
        static std::vector<Vu1FastProgram> programs;
        return programs;
    }

    // the table's entry written from the same program words, or null
    const Vu1FastProgram *findFast(const Vu1UntimedProgram &program)
    {
        static std::mutex mutex; // (the water's helper threads ask too)
        static std::unordered_map<const Vu1UntimedProgram *, const Vu1FastProgram *> found;
        std::lock_guard<std::mutex> lock(mutex);
        const auto it = found.find(&program);
        if (it != found.end())
            return it->second;
        const Vu1FastProgram *entry = nullptr;
        for (const Vu1FastProgram &f : registeredFast())
            if (std::strcmp(f.name, program.name) == 0 && f.bytes == program.bytes && std::memcmp(f.code, program.code, f.bytes) == 0)
                entry = &f;
        return found[&program] = entry;
    }

    Vu1UntimedResult runFast(Vu1FastFn fast, const Vu1UntimedProgram &program, Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)
    {
        if (fast(vu, startPc, maxPairs))
            return Vu1UntimedResult::Ended;
        if (vu.error)
            return Vu1UntimedResult::Error;
        ++g_vu1FastLeft;
        if (g_vu1FastMode == 2)
        {
            static std::atomic<int> s_told{0};
            if (s_told++ < 40)
                std::fprintf(stderr, "[sa-untimed-fast] %s start 0x%04x goes on in the untimed version at 0x%04x\n", program.name, startPc, vu.s.pc);
        }
        return program.fn(vu, vu.s.pc, maxPairs);
    }

    struct Kicks
    {
        std::vector<uint8_t> bytes;
        void (*next)(void *ctx, const uint8_t *packet, uint32_t bytes) = nullptr; // the caller's
        void *nextCtx = nullptr;
    };
    void keepKick(void *ctx, const uint8_t *packet, uint32_t bytes)
    {
        Kicks &k = *static_cast<Kicks *>(ctx);
        const size_t at = k.bytes.size();
        k.bytes.resize(at + 4u + bytes);
        std::memcpy(k.bytes.data() + at, &bytes, 4u);
        std::memcpy(k.bytes.data() + at + 4u, packet, bytes);
        if (k.next)
            k.next(k.nextCtx, packet, bytes);
    }

    // what a program leaves behind, everything in flight landed
    void settled(Vu1UntimedState &u)
    {
        u.t += 1000u;
        Vu1Untimed::commitQ(u);
        Vu1Untimed::commitP(u);
        Vu1Untimed::commitFlags(u);
    }

    // SA_UNTIMED_FAST=verify: the untimed version's result counts, the fast one runs on copies before it
    Vu1UntimedResult runBoth(Vu1FastFn fast, const Vu1UntimedProgram &program, Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)
    {
        static std::atomic<uint64_t> s_runs{0}, s_differ{0}, s_bytes{0};
        const auto copy = std::make_unique<Vu1UntimedState>(vu);
        std::vector<uint8_t> data(vu.data, vu.data + 0x4000);
        Kicks a, b;
        copy->data = data.data();
        copy->kick = &keepKick;
        copy->kickCtx = &a;
        const Vu1UntimedResult ra = runFast(fast, program, *copy, startPc, maxPairs);
        b.next = vu.kick;
        b.nextCtx = vu.kickCtx;
        vu.kick = &keepKick;
        vu.kickCtx = &b;
        const Vu1UntimedResult rb = program.fn(vu, startPc, maxPairs);
        vu.kick = b.next;
        vu.kickCtx = b.nextCtx;

        const auto left = std::make_unique<Vu1UntimedState>(vu);
        settled(*left);
        settled(*copy);
        const VU1State &x = copy->s, &y = left->s;
        // The untimed version keeps 16 flag results and drops the oldest when nothing reads them: its last CLIP can be lost that
        // way. Landed, the clip flags are the working ones (the fast version's are)
        const bool clipSame = x.clip == y.clip || x.clip == left->workingClip;
        const char *what = ra != rb ? "result"
                           : a.bytes != b.bytes ? "GS packets"
                           : std::memcmp(data.data(), vu.data, 0x4000) != 0 ? "data memory"
                           : std::memcmp(x.vf, y.vf, sizeof(x.vf)) != 0 || std::memcmp(x.acc, y.acc, sizeof(x.acc)) != 0 ? "VF registers"
                           : std::memcmp(x.vi, y.vi, sizeof(x.vi)) != 0 ? "VI registers"
                           : std::memcmp(&x.q, &y.q, 4) != 0 || std::memcmp(&x.p, &y.p, 4) != 0 || std::memcmp(&x.i, &y.i, 4) != 0 || x.r != y.r ? "Q / P / I / R"
                           : !clipSame || x.mac != y.mac || copy->workingClip != left->workingClip ? "flags"
                           : x.pc != y.pc || copy->t != left->t || copy->kickEnd != left->kickEnd ? "pc / time"
                                                                                                : nullptr;
        s_bytes += b.bytes.size();
        const uint64_t n = ++s_runs;
        if (what && ++s_differ <= 30u)
        {
            std::fprintf(stderr, "[sa-untimed-fast] %s start 0x%04x differs: %s (packets %zu / %zu bytes, t %llu / %llu, pc %04x / %04x)\n", program.name, startPc,
                         what, a.bytes.size(), b.bytes.size(), (unsigned long long)copy->t, (unsigned long long)left->t, x.pc, y.pc);
            for (int r = 0; r < 32; ++r)
                if (std::memcmp(x.vf[r], y.vf[r], 16) != 0)
                    std::fprintf(stderr, "    vf%02d %g %g %g %g / %g %g %g %g\n", r, x.vf[r][0], x.vf[r][1], x.vf[r][2], x.vf[r][3], y.vf[r][0], y.vf[r][1],
                                 y.vf[r][2], y.vf[r][3]);
        }
        if ((n & 0x3FFFu) == 0u)
            std::fprintf(stderr, "[sa-untimed-fast] %llu runs compared, %llu differ; %llu MB of packets; %llu ended by the untimed version\n", (unsigned long long)n,
                         (unsigned long long)s_differ.load(), (unsigned long long)(s_bytes.load() >> 20), (unsigned long long)g_vu1FastLeft.load());
        return rb;
    }
}

bool vu1RegisterFast(const Vu1FastProgram *programs, size_t count)
{
    registeredFast().assign(programs, programs + count);
    return true;
}

bool vu1UsedWordsMatch(const Vu1UntimedProgram &program, const uint8_t *vuCode)
{
    const Vu1FastProgram *const entry = findFast(program);
    if (!entry || !entry->used || !vuCode || program.vuAddress != 0u)
        return false;
    for (uint32_t pair = 0; pair * 8u < program.bytes; ++pair)
        if (((entry->used[pair >> 6] >> (pair & 63u)) & 1u) != 0u && std::memcmp(vuCode + pair * 8u, program.code + pair * 2u, 8u) != 0)
            return false;
    return true;
}

Vu1UntimedResult vu1RunUntimed(const Vu1UntimedProgram &program, Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)
{
    // written for MAX / MINI on raw bits and the model's own latencies
    if (g_vu1FastMode != 0 && g_vuMinMaxRaw && g_vu1UntimedFlagLat == 4u && g_vu1UntimedQAdj == 0u)
        if (const Vu1FastProgram *const entry = findFast(program))
        {
            ++g_vu1FastRuns;
            return g_vu1FastMode == 2 ? runBoth(entry->fn, program, vu, startPc, maxPairs) : runFast(entry->fn, program, vu, startPc, maxPairs);
        }
    return program.fn(vu, startPc, maxPairs);
}
