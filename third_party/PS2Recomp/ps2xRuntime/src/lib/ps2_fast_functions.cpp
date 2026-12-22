// [sa] The second versions of busy recompiled functions: their place in the function table and the recorder that checks them against
// the first versions (runtime/ps2_fast_functions.h). EE thread only, but for the registration at load.
#include "runtime/ps2_fast_functions.h"

#include <cstdio>
#include <map>
#include <memory>
#include <vector>

PS2Runtime::RecompiledFunction ps2SetGeneratedFunction(uint32_t address, uint32_t end, PS2Runtime::RecompiledFunction fn,
                                                       PS2Runtime::RecompiledFunction before); // ps2_runtime.cpp

static const Ps2FastFunction *g_fastFunctions = nullptr; // constant initialised: set by the generated files' own start-up code

struct InstalledPair
{
    uint32_t address, end;
    PS2Runtime::RecompiledFunction first, second;
};
static std::vector<InstalledPair> g_installed;

bool ps2RegisterFastFunctions(const Ps2FastFunction *list)
{
    g_fastFunctions = list;
    return true;
}

size_t ps2InstallFastFunctions(PS2Runtime &, bool verify, bool (*skip)(uint32_t address))
{
    size_t n = 0;
    for (const Ps2FastFunction *f = g_fastFunctions; f && f->address; ++f)
    {
        const PS2Runtime::RecompiledFunction fn = verify ? f->both : f->fast;
        if (!fn || skip(f->address))
            continue;
        if (const PS2Runtime::RecompiledFunction first = ps2SetGeneratedFunction(f->address, f->end, fn, nullptr))
        {
            g_installed.push_back({f->address, f->end, first, fn});
            ++n;
        }
    }
    return n;
}

size_t ps2SwitchFastFunctions(bool fast)
{
    size_t n = 0;
    for (const InstalledPair &p : g_installed)
        n += ps2SetGeneratedFunction(p.address, p.end, fast ? p.second : p.first, fast ? p.first : p.second) ? 1u : 0u;
    return n;
}

namespace ps2fastverify
{
    namespace
    {
        struct Event
        {
            char kind; // r load, w store, s scheduler stop, c call
            bool result;
            uint32_t size, address; // a call: where from, the target
            uint64_t low, high;     // a call: index into contexts
        };
        struct Contexts
        {
            R5900Context before, after;
        };
        struct Record
        {
            std::vector<Event> events;
            std::vector<std::unique_ptr<Contexts>> contexts; // kept between uses
            size_t contextCount = 0, next = 0;
            bool replay = false, tooLong = false;
            uint32_t function = 0;
        };
        struct Differs
        {
            const char *what;
        };
        constexpr size_t kLongest = 3000000u;

        std::vector<std::unique_ptr<Record>> g_records; // one per nesting level
        size_t g_depth = 0;
        Record *g_now = nullptr;
        struct Counts
        {
            uint64_t runs = 0, differed = 0;
        };
        std::map<uint32_t, Counts> g_counts;
        uint64_t g_runs = 0, g_events = 0, g_differed = 0, g_dropped = 0;

        constexpr size_t kVu0From = offsetof(R5900Context, vu0_vf), kVu0To = offsetof(R5900Context, cop0_index);

        bool same(const R5900Context &a, const R5900Context &b, bool vu0, bool pc, size_t &at)
        {
            static R5900Context x, y;
            x = a;
            y = b;
            if (!pc)
                x.pc = y.pc = 0;
            x.insn_count = y.insn_count = 0;
            x.in_delay_slot = y.in_delay_slot = false;
            x.branch_pc = y.branch_pc = 0;
            x.vu0_tpc = y.vu0_tpc = 0; // set by the program call, its own event
            const auto *p = reinterpret_cast<const uint8_t *>(&x), *q = reinterpret_cast<const uint8_t *>(&y);
            at = vu0 ? kVu0From : 0u;
            const size_t end = vu0 ? kVu0To : sizeof(x);
            if (std::memcmp(p + at, q + at, end - at) == 0)
                return true;
            while (p[at] == q[at])
                ++at;
            return false;
        }

        void report(uint32_t address, const char *what, const Record &r, size_t at)
        {
            ++g_differed;
            if (++g_counts[address].differed <= 3u && g_differed <= 200u)
                std::fprintf(stderr, "[sa-eeverify] fast 0x%x differs: %s, event %zu of %zu, context byte %zu\n", address, what, r.next, r.events.size(), at);
        }
    }

    bool recording() { return !g_now->replay; }

    void note(char kind, uint32_t size, uint32_t address, uint64_t low, uint64_t high)
    {
        if (g_now->tooLong)
            return;
        if (g_now->events.size() >= kLongest)
            g_now->tooLong = true;
        else
            g_now->events.push_back({kind, true, size, address, low, high});
    }

    void expect(char kind, uint32_t size, uint32_t address, uint64_t &low, uint64_t &high)
    {
        Record &r = *g_now;
        if (r.next >= r.events.size())
            throw Differs{"more accesses than the first version"};
        const Event &e = r.events[r.next];
        if (e.kind != kind || e.size != size || e.address != address)
            throw Differs{kind == 'r' ? "another load" : kind == 'w' ? "another store" : "another scheduler stop"};
        if (kind == 'w' && (e.low != low || e.high != high))
            throw Differs{"a stored value"};
        low = e.low;
        high = e.high;
        ++r.next;
    }

    bool call(uint32_t target, uint32_t from, bool vu0, R5900Context *ctx, bool (*run)(void *), void *what)
    {
        Record &r = *g_now;
        if (!r.replay)
        {
            if (r.tooLong || r.events.size() >= kLongest)
            {
                r.tooLong = true;
                return run(what);
            }
            if (r.contextCount == r.contexts.size())
                r.contexts.push_back(std::make_unique<Contexts>());
            const size_t index = r.contextCount++;
            const size_t event = r.events.size();
            r.events.push_back({'c', false, from, target, index, 0u});
            r.contexts[index]->before = *ctx;
            const bool result = run(what);
            g_now = &r; // calls inside have their own records
            r.events[event].result = result;
            r.contexts[index]->after = *ctx;
            return result;
        }
        if (r.next >= r.events.size() || r.events[r.next].kind != 'c' || r.events[r.next].address != target || r.events[r.next].size != from)
            throw Differs{"another call"};
        const Event &e = r.events[r.next];
        const Contexts &c = *r.contexts[e.low];
        size_t at = 0;
        if (!same(*ctx, c.before, vu0, false, at))
        {
            std::fprintf(stderr, "[sa-eeverify] 0x%x calls 0x%x from 0x%x with another context byte %zu\n", r.function, target, from, at);
            throw Differs{"registers at a call"};
        }
        if (vu0)
            std::memcpy(reinterpret_cast<uint8_t *>(ctx) + kVu0From, reinterpret_cast<const uint8_t *>(&c.after) + kVu0From, kVu0To - kVu0From);
        else
            *ctx = c.after;
        ++r.next;
        return e.result;
    }

    void check(uint32_t address, PS2Runtime::RecompiledFunction first, PS2Runtime::RecompiledFunction second, uint8_t *rdram, R5900Context *ctx,
               PS2Runtime *runtime)
    {
        struct Level // also on the way of an exception (a thread that goes to sleep)
        {
            Record *outer = g_now;
            Level() { ++g_depth; }
            ~Level()
            {
                --g_depth;
                g_now = outer;
            }
        } level;
        if (g_depth > g_records.size())
            g_records.push_back(std::make_unique<Record>());
        Record &r = *g_records[g_depth - 1u];
        r.events.clear();
        r.contextCount = r.next = 0;
        r.replay = r.tooLong = false;
        r.function = address;
        g_now = &r;
        R5900Context mine = *ctx;
        first(rdram, ctx, runtime);
        if (r.tooLong)
        {
            ++g_dropped;
            return;
        }
        r.replay = true;
        size_t at = 0;
        try
        {
            second(rdram, &mine, runtime);
            if (r.next != r.events.size())
                report(address, "fewer accesses than the first version", r, 0);
            else if (!same(mine, *ctx, false, true, at))
                report(address, "registers at the end", r, at);
        }
        catch (const Differs &d)
        {
            report(address, d.what, r, at);
        }
        ++g_counts[address].runs;
        g_events += r.events.size();
        if (++g_runs % 2000000u == 0u)
        {
            std::fprintf(stderr, "[sa-eeverify] fast functions: %llu runs of %zu functions, %llu loads, stores and calls compared, %llu differed, %llu too long to check\n",
                         static_cast<unsigned long long>(g_runs), g_counts.size(), static_cast<unsigned long long>(g_events),
                         static_cast<unsigned long long>(g_differed), static_cast<unsigned long long>(g_dropped));
            for (const auto &[a, c] : g_counts)
                if (c.differed)
                    std::fprintf(stderr, "[sa-eeverify]   0x%x: %llu of %llu differed\n", a, static_cast<unsigned long long>(c.differed), static_cast<unsigned long long>(c.runs));
        }
    }
}
