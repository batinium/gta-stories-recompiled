#include "profiler.h"
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include "util/clock.h"

#include "ps2_runtime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include "win_symbols.h"
#include <string>
#elif defined(__linux__)
#include <csignal>
#include <cxxabi.h>
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/syscall.h>
#elif defined(__FreeBSD__)
#include <csignal>
#include <cxxabi.h>
#include <dlfcn.h>
#include <link.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/thr.h>
#include <sys/user.h>
#include <ucontext.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <cxxabi.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <pthread.h>
#include <unistd.h>
#endif

namespace gtasa
{
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
    namespace
    {
        // [sa] The report lines both samplers (Windows, Linux / macOS) print (cleanup stage 3: were a copy in each).
        // the entries of a sample-count map, the biggest count first
        template <class Map>
        std::vector<std::pair<typename Map::key_type, uint64_t>> byCount(const Map &counts)
        {
            std::vector<std::pair<typename Map::key_type, uint64_t>> rows(counts.begin(), counts.end());
            std::sort(rows.begin(), rows.end(), [](auto &a, auto &b) { return a.second > b.second; });
            return rows;
        }

        // SA_PROFILE_SPIKES: the slow frame [from, to] and its 12 biggest sample groups; t= counts from the first spike
        // reported (`clock` is read then, once)
        void reportSpike(const std::unordered_map<std::string, uint64_t> &by, uint64_t n, int64_t from, int64_t to, int64_t (*clock)())
        {
            const auto rows = byCount(by);
            std::string line;
            for (size_t i = 0; i < rows.size() && i < 12; ++i)
                line += " | " + rows[i].first + " " + std::to_string(rows[i].second);
            static const int64_t startNs = clock();
            std::fprintf(stderr, "[spike] t=%.2f s: %.1f ms frame, %llu samples%s\n", (to - startNs) / 1e9, (to - from) / 1e6,
                         static_cast<unsigned long long>(n), line.c_str());
        }

        // a report window's guest part: the share of generated code, the 15 hottest guest functions, and
        // SA_PROFILE_GUEST_FILE=<path>: every guest function's samples, appended per report window ("window <s> total
        // N" then "0xADDR N" lines; s = seconds since the first report) - for summing by subsystem offline
        void reportGuest(const std::unordered_map<uint32_t, uint64_t> &hits, uint64_t total, std::chrono::steady_clock::time_point now)
        {
            const auto top = byCount(hits);
            uint64_t guestTotal = 0;
            for (const auto &[pc, n] : hits)
                guestTotal += n;
            std::fprintf(stderr, "[profile] %llu samples, %.1f%% in generated (guest) code\n", static_cast<unsigned long long>(total),
                         100.0 * guestTotal / total);
            for (size_t i = 0; i < top.size() && i < 15; ++i)
                std::fprintf(stderr, "[profile]   %5.1f%%  guest 0x%08x\n", 100.0 * top[i].second / total, top[i].first);
            static const char *guestFile = sa_env::rawValue("SA_PROFILE_GUEST_FILE");
            static const auto profileStart = std::chrono::steady_clock::now();
            if (guestFile && *guestFile)
                if (FILE *f = std::fopen(guestFile, "a"))
                {
                    std::fprintf(f, "window %.0f total %llu\n", std::chrono::duration<double>(now - profileStart).count(),
                                 static_cast<unsigned long long>(total));
                    for (const auto &[pc, n] : top)
                        std::fprintf(f, "0x%08x %llu\n", pc, static_cast<unsigned long long>(n));
                    std::fclose(f);
                }
        }

        // SA_PROFILE_STACKS=<file>: every sample's whole call stack, appended per report window as "window <seconds> total
        // <samples>" then "<samples> <outermost>;...;<innermost>" lines. A generated function is 0x<guest address>, a host
        // function its name, or @<module offset> when it has none here. tools/profile_tree.py reads it: inclusive time per
        // function and the frame split by game subsystem.
        constexpr int kMaxStack = 96;
        using StackCounts = std::map<std::vector<uintptr_t>, uint64_t>; // return addresses, innermost first -> samples

        const char *stacksFile()
        {
            static const char *path = sa_env::rawValue("SA_PROFILE_STACKS");
            return path && *path ? path : nullptr;
        }

        template <class Name> // Name: std::string(uintptr_t pc)
        void writeStacks(StackCounts &stacks, uint64_t total, double seconds, Name name)
        {
            if (stacks.empty())
                return;
            std::unordered_map<uintptr_t, std::string> names;
            std::map<std::string, uint64_t> folded;
            for (const auto &[frames, count] : stacks)
            {
                std::string line;
                for (size_t i = frames.size(); i-- > 0;)
                {
                    auto it = names.find(frames[i]);
                    if (it == names.end())
                    {
                        std::string n = name(frames[i]);
                        std::replace(n.begin(), n.end(), ';', ':');
                        it = names.emplace(frames[i], std::move(n)).first;
                    }
                    line += (line.empty() ? "" : ";") + it->second;
                }
                folded[line] += count;
            }
            if (FILE *f = std::fopen(stacksFile(), "a"))
            {
                std::fprintf(f, "window %.1f total %llu\n", seconds, static_cast<unsigned long long>(total));
                for (const auto &[line, count] : folded)
                    std::fprintf(f, "%llu %s\n", static_cast<unsigned long long>(count), line.c_str());
                std::fclose(f);
            }
            stacks.clear();
        }

        // generated functions are named FUN_<address> or fn_<ADDRESS>_0x<address> (the recompiler's two styles)
        bool generatedName(const char *name)
        {
            return std::strncmp(name, "FUN_", 4) == 0 || std::strstr(name, "::FUN_") != nullptr || std::strncmp(name, "fn_", 3) == 0 ||
                   std::strncmp(name, "fast_", 5) == 0 || // tools/fast_functions.py
                   std::strstr(name, "::fn_") != nullptr;
        }

        // a report window's host part: the 30 hottest host functions by name
        void reportHost(const std::unordered_map<std::string, uint64_t> &byName, uint64_t total)
        {
            const auto rest = byCount(byName);
            for (size_t i = 0; i < rest.size() && i < 30; ++i)
                std::fprintf(stderr, "[profile]   %5.1f%%  host %s\n", 100.0 * rest[i].second / total, rest[i].first.c_str());
        }
    }
#endif

#if defined(_WIN32)
    namespace
    {
        // SA_PROFILE_SPIKES: frame boundaries from the game thread, a slow frame's span for the sampler
        std::atomic<int64_t> g_lastFrameNs{0}, g_spikeFromNs{0}, g_spikeToNs{0};
        std::vector<std::string> g_threadNames; // of the sampled threads (sampler thread only)
        int64_t g_spikeMs = 0;
        using sa_clock::nowNs; // util/clock.h
        // the word at a suspended thread's stack pointer. Not inlined: clang's __try (clang-cl and llvm-mingw alike)
        // only catches a fault raised inside a call, not one in the __try body's own instructions.
        [[gnu::noinline]] DWORD64 stackWord(DWORD64 rsp)
        {
            return *reinterpret_cast<const volatile DWORD64 *>(rsp);
        }
        // up to n return addresses of a suspended thread's stack from its context. A fault while unwinding (a thread
        // caught where its unwind data does not describe the stack yet) ends the walk instead of the process.
        int unwindFrames(CONTEXT u, uintptr_t *out, int n)
        {
            int count = 0;
            __try
            {
                for (; count < n;)
                {
                    DWORD64 imageBase = 0;
                    PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(u.Rip, &imageBase, nullptr);
                    if (!fe)
                    {
                        u.Rip = stackWord(u.Rsp); // a leaf: the return address on top
                        u.Rsp += 8;
                    }
                    else
                    {
                        PVOID handlerData = nullptr;
                        DWORD64 establisher = 0;
                        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, u.Rip, fe, &u, &handlerData, &establisher, nullptr);
                    }
                    if (!u.Rip)
                        break;
                    out[count++] = static_cast<uintptr_t>(u.Rip);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
            return count;
        }

        struct HostFn
        {
            uintptr_t host;
            uint32_t guest; // lowest guest address mapped to this host function = its start
        };

        std::vector<HostFn> buildHostMap()
        {
            std::unordered_map<uintptr_t, uint32_t> lowest;
            for (uint32_t slot = 0; slot < g_ps2RecompiledFunctionTableSlotCount; ++slot)
            {
                if (auto fn = g_ps2RecompiledFunctionTable[slot])
                {
                    const uintptr_t host = reinterpret_cast<uintptr_t>(fn);
                    const uint32_t guest = g_ps2RecompiledFunctionTableBase + slot * 4u;
                    auto [it, inserted] = lowest.emplace(host, guest);
                    if (!inserted && guest < it->second)
                        it->second = guest;
                }
            }
            std::vector<HostFn> map;
            map.reserve(lowest.size());
            for (const auto &[host, guest] : lowest)
                map.push_back({host, guest});
            std::sort(map.begin(), map.end(), [](const HostFn &a, const HostFn &b) { return a.host < b.host; });
            return map;
        }

        std::vector<HANDLE> findGameThreads()
        {
            using GetThreadDescriptionFn = HRESULT(WINAPI *)(HANDLE, PWSTR *);
            auto getDesc = reinterpret_cast<GetThreadDescriptionFn>(
                GetProcAddress(GetModuleHandleW(L"Kernel32.dll"), "GetThreadDescription"));
            std::vector<HANDLE> out;
            if (!getDesc)
                return out;
            // SA_PROFILE_THREAD=RenderWorker: sample the render submission worker instead of the game thread; a list
            // (GameThread,RenderWorker) samples each (the spike reports say which)
            std::vector<std::wstring> wanted{L"GameThread"};
            if (const char *thread = sa_env::rawValue("SA_PROFILE_THREAD"))
            {
                wanted.clear();
                for (const char *p = thread; *p;)
                {
                    const char *comma = std::strchr(p, ',');
                    const char *e = comma ? comma : p + std::strlen(p);
                    wanted.emplace_back(p, e);
                    p = comma ? comma + 1 : e;
                }
            }
            g_threadNames.clear();
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 te{sizeof(te)};
            const DWORD pid = GetCurrentProcessId();
            for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
            {
                if (te.th32OwnerProcessID != pid)
                    continue;
                HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                if (!h)
                    continue;
                PWSTR name = nullptr;
                bool keep = false;
                std::string label;
                if (SUCCEEDED(getDesc(h, &name)) && name)
                {
                    for (const std::wstring &w : wanted)
                        keep |= w == name;
                    for (const wchar_t *c = name; *c; ++c)
                        label += static_cast<char>(*c);
                    LocalFree(name);
                }
                if (keep)
                {
                    out.push_back(h);
                    g_threadNames.push_back(label);
                }
                else
                    CloseHandle(h);
            }
            CloseHandle(snap);
            return out;
        }
    }

    void startProfiler(PS2Runtime &runtime)
    {
        if (!sa_env::isNonEmpty("SA_PROFILE"))
            return;
        const double reportSeconds = sa_env::doubleOr("SA_PROFILE", 0.0) > 0.0 ? sa_env::doubleOr("SA_PROFILE", 0.0) : 5.0;
        if (sa_env::isSet("SA_PROFILE_SPIKES"))
            g_spikeMs = sa_env::int64Or("SA_PROFILE_SPIKES", 0);

        std::thread([&runtime, reportSeconds]()
                    {
            const std::vector<HostFn> map = buildHostMap();
            SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            SymInitialize(GetCurrentProcess(), nullptr, TRUE);
            std::vector<HANDLE> threads;
            // is the host function at `host` generated code (FUN_*), not a hook installed with replaceFunction - and how
            // long is it? [gta-recomp] A sample counts for a generated function only within the function's own symbol
            // size: in a ThinLTO / PGO build the linker places hot runtime functions between generated ones, and
            // "the nearest generated function below, within 1 MB" counted them as guest code.
            struct GeneratedInfo
            {
                bool generated = false;
                uint64_t size = 1u << 20; // unknown size: the old 1 MB window
            };
            std::unordered_map<uintptr_t, GeneratedInfo> generatedCache;
            auto generatedInfo = [&generatedCache](uintptr_t host) -> const GeneratedInfo & {
                auto found = generatedCache.find(host);
                if (found != generatedCache.end())
                    return found->second;
                alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
                auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                DWORD64 displacement = 0;
                GeneratedInfo info;
                const bool known = symFromAddr(GetCurrentProcess(), host, &displacement, sym) != 0;
                info.generated = !known || generatedName(sym->Name);
                if (known && sym->Size && displacement == 0)
                    info.size = sym->Size;
                return generatedCache.emplace(host, info).first->second;
            };
            // pc inside the generated function that starts at `host`
            auto withinGenerated = [&generatedInfo](uintptr_t host, uintptr_t pc) {
                const GeneratedInfo &info = generatedInfo(host);
                return info.generated && pc - host < info.size;
            };
            // SA_PROFILE_CALLERS=name[,name...]: for samples in host functions whose name contains one of these, the call
            // stack (unwound up to the first generated function) - who calls memchr / memmove / the allocator
            std::vector<std::string> callersOf;
            if (const char *e = sa_env::rawValue("SA_PROFILE_CALLERS"))
                for (const char *p = e; *p;)
                {
                    const char *comma = std::strchr(p, ',');
                    callersOf.emplace_back(p, comma ? comma : p + std::strlen(p));
                    p = comma ? comma + 1 : p + std::strlen(p);
                }
            std::unordered_map<uintptr_t, bool> callerMatch; // host RIP -> its function is one of callersOf
            auto symbolName = [](uintptr_t addr) -> std::string {
                alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
                auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                DWORD64 displacement = 0;
                return symFromAddr(GetCurrentProcess(), addr, &displacement, sym) ? std::string(sym->Name) : std::string("?");
            };
            std::map<std::vector<uintptr_t>, uint64_t> stacks; // frames (innermost first) -> samples
            StackCounts wholeStacks;                           // SA_PROFILE_STACKS
            const auto startTime = std::chrono::steady_clock::now();
            std::unordered_map<uint32_t, uint64_t> hits;    // guest function -> samples
            std::unordered_map<uintptr_t, uint64_t> other;  // non-generated host RIP (page) -> samples
            uint64_t total = 0;
            auto lastReport = std::chrono::steady_clock::now();
            struct Timed // SA_PROFILE_SPIKES: recent samples with their time
            {
                int64_t ns;
                uint32_t guest; // 0: host code
                uintptr_t rip;
                uint32_t thread; // index in threads
                uint32_t chain;  // chainNames[chain - 1] (0: none)
            };
            std::vector<Timed> recent;
            std::map<std::vector<uintptr_t>, uint32_t> chainIds;
            std::vector<std::string> chainNames;
            int spikesReported = 0;
            while (!runtime.isStopRequested())
            {
                std::this_thread::sleep_for(std::chrono::microseconds(500));
                // until every thread asked for exists (the render worker starts after the game thread): look again each second
                static const size_t wantedCount = [] {
                    const char *t = sa_env::rawValue("SA_PROFILE_THREAD");
                    size_t n = 1;
                    for (const char *p = t; p && *p; ++p)
                        n += *p == ',';
                    return n;
                }();
                static auto lastLook = std::chrono::steady_clock::time_point{};
                if (threads.size() < wantedCount && std::chrono::steady_clock::now() - lastLook > std::chrono::seconds(1))
                {
                    lastLook = std::chrono::steady_clock::now();
                    for (HANDLE h : threads)
                        CloseHandle(h);
                    threads = findGameThreads();
                }
                if (threads.empty())
                    continue;
                for (size_t ti = 0; ti < threads.size(); ++ti)
                {
                    HANDLE h = threads[ti];
                    if (SuspendThread(h) == static_cast<DWORD>(-1))
                        continue;
                    uint32_t sampleChain = 0; // (SA_PROFILE_SPIKES with SA_PROFILE_CALLERS: its call chain, 1-based)
                    CONTEXT c{};
                    c.ContextFlags = callersOf.empty() && !stacksFile() ? CONTEXT_CONTROL : CONTEXT_FULL;
                    const bool got = GetThreadContext(h, &c) != 0;
                    uintptr_t whole[kMaxStack];
                    const int wholeCount = got && stacksFile() ? unwindFrames(c, whole, kMaxStack) : 0;
                    const uintptr_t rip = c.Rip;
                    auto it = std::upper_bound(map.begin(), map.end(), rip,
                                               [](uintptr_t v, const HostFn &f) { return v < f.host; });
                    auto inGenerated = [&](uintptr_t pc) {
                        auto f = std::upper_bound(map.begin(), map.end(), pc, [](uintptr_t v, const HostFn &fn) { return v < fn.host; });
                        return f != map.begin() && f != map.end() && withinGenerated(std::prev(f)->host, pc);
                    };
                    if (got && !callersOf.empty() && !inGenerated(rip))
                    {
                        auto m = callerMatch.find(rip);
                        if (m == callerMatch.end())
                        {
                            const std::string name = symbolName(rip);
                            bool match = false;
                            for (const std::string &want : callersOf)
                                match |= name.find(want) != std::string::npos;
                            m = callerMatch.emplace(rip, match).first;
                        }
                        if (m->second) // unwind while the thread is still suspended
                        {
                            uintptr_t raw[12];
                            const int n = unwindFrames(c, raw, 12);
                            std::vector<uintptr_t> frames{rip}; // the sampled function first, then its callers
                            for (int i = 0; i < n; ++i)
                            {
                                frames.push_back(raw[i]);
                                if (inGenerated(raw[i]))
                                    break;
                            }
                            ++stacks[frames];
                            if (g_spikeMs > 0) // a spike's report names the chain (SA_PROFILE_CALLERS)
                            {
                                auto found = chainIds.find(frames);
                                if (found == chainIds.end())
                                {
                                    std::string chain;
                                    for (size_t k = 1; k < frames.size() && k < 9; ++k)
                                    {
                                        auto f = std::upper_bound(map.begin(), map.end(), frames[k],
                                                                  [](uintptr_t v, const HostFn &fn) { return v < fn.host; });
                                        const bool gen = f != map.begin() && f != map.end() && withinGenerated(std::prev(f)->host, frames[k]);
                                        char guest[24];
                                        if (gen)
                                            std::snprintf(guest, sizeof(guest), "guest 0x%08x", std::prev(f)->guest);
                                        chain += " < " + (gen ? std::string(guest) : symbolName(frames[k]));
                                    }
                                    chainNames.push_back(chain);
                                    found = chainIds.emplace(frames, static_cast<uint32_t>(chainNames.size())).first;
                                }
                                sampleChain = found->second;
                            }
                        }
                    }
                    ResumeThread(h);
                    if (!got)
                        continue;
                    ++total;
                    if (stacksFile())
                    {
                        std::vector<uintptr_t> frames{rip};
                        for (int i = 0; i < wholeCount; ++i)
                            frames.push_back(whole[i] - 1); // a return address: the call before it
                        ++wholeStacks[frames];
                    }
                    // Generated functions are at most a few hundred KB of host code each.
                    // (not past the last one: whatever the linker placed after it - e.g. compiled VU1 code - was
                    // counted as that function before)
                    // (a replaced function's slot points at a host hook outside the generated code: a sample after it
                    // is host code, not that guest function - checked by the symbol name below)
                    const bool generated = it != map.begin() && it != map.end() && withinGenerated(std::prev(it)->host, rip);
                    if (generated)
                        ++hits[std::prev(it)->guest];
                    else
                        ++other[rip];
                    if (g_spikeMs > 0)
                    {
                        if (recent.size() >= 8192u)
                            recent.erase(recent.begin(), recent.begin() + 4096);
                        recent.push_back({nowNs(), generated ? std::prev(it)->guest : 0u, rip, static_cast<uint32_t>(ti), sampleChain});
                    }
                }
                if (g_spikeMs > 0 && g_spikeToNs.load(std::memory_order_acquire) != 0)
                {
                    const int64_t from = g_spikeFromNs.load(), to = g_spikeToNs.load();
                    g_spikeToNs.store(0, std::memory_order_release);
                    std::unordered_map<std::string, uint64_t> by;
                    uint64_t n = 0;
                    for (const Timed &t : recent)
                        if (t.ns >= from && t.ns <= to)
                        {
                            ++n;
                            char key[32];
                            if (t.guest)
                                std::snprintf(key, sizeof(key), "guest 0x%08x", t.guest);
                            const std::string who = threads.size() > 1 && t.thread < g_threadNames.size() ? g_threadNames[t.thread] + ": " : "";
                            by[who + (t.guest ? std::string(key) : "host " + symbolName(t.rip)) +
                               (t.chain && t.chain <= chainNames.size() ? chainNames[t.chain - 1] : std::string())]++;
                        }
                    if (n && spikesReported++ < 400)
                        reportSpike(by, n, from, to, nowNs);
                }
                const auto now = std::chrono::steady_clock::now();
                if (std::chrono::duration<double>(now - lastReport).count() < reportSeconds || total == 0)
                    continue;
                lastReport = now;
                reportGuest(hits, total, now);
                writeStacks(wholeStacks, total, std::chrono::duration<double>(now - startTime).count(), [&](uintptr_t pc) {
                    auto f = std::upper_bound(map.begin(), map.end(), pc, [](uintptr_t v, const HostFn &fn) { return v < fn.host; });
                    if (f != map.begin() && withinGenerated(std::prev(f)->host, pc))
                    {
                        char guest[16];
                        std::snprintf(guest, sizeof(guest), "0x%08x", std::prev(f)->guest);
                        return std::string(guest);
                    }
                    return symbolName(pc);
                });
                // Resolve non-generated samples to host symbols (needs the PDB; see SA_RUNTIME_DEBUG_INFO).
                std::unordered_map<std::string, uint64_t> byName;
                for (const auto &[rip, count] : other)
                {
                    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
                    auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
                    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                    sym->MaxNameLen = 255;
                    DWORD64 displacement = 0;
                    std::string name;
                    if (symFromAddr(GetCurrentProcess(), rip, &displacement, sym))
                        name = sym->Name;
                    else
                    {
                        HMODULE mod = nullptr;
                        char modName[MAX_PATH] = "?";
                        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                               reinterpret_cast<LPCSTR>(rip), &mod))
                            GetModuleFileNameA(mod, modName, MAX_PATH);
                        const char *leaf = std::strrchr(modName, '\\');
                        name = std::string(leaf ? leaf + 1 : modName) + "!?";
                    }
                    byName[name] += count;
                }
                reportHost(byName, total);
                // SA_PROFILE_LINES=<name>: the source lines of the host functions whose name contains it
                static const char *linesOf = sa_env::rawValue("SA_PROFILE_LINES");
                if (linesOf && *linesOf)
                {
                    std::unordered_map<std::string, uint64_t> byLine;
                    for (const auto &[rip, count] : other)
                    {
                        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
                        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
                        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                        sym->MaxNameLen = 255;
                        DWORD64 displacement = 0;
                        if (!symFromAddr(GetCurrentProcess(), rip, &displacement, sym) || !std::strstr(sym->Name, linesOf))
                            continue;
                        IMAGEHLP_LINE64 line{};
                        line.SizeOfStruct = sizeof(line);
                        DWORD lineDisplacement = 0;
                        std::string key = "?";
                        if (SymGetLineFromAddr64(GetCurrentProcess(), rip, &lineDisplacement, &line))
                        {
                            const char *leaf = std::strrchr(line.FileName, '\\');
                            key = std::string(leaf ? leaf + 1 : line.FileName) + ":" + std::to_string(line.LineNumber);
                        }
                        byLine[key] += count;
                    }
                    std::vector<std::pair<std::string, uint64_t>> lines(byLine.begin(), byLine.end());
                    std::sort(lines.begin(), lines.end(), [](auto &a, auto &b) { return a.second > b.second; });
                    for (size_t i = 0; i < lines.size() && i < 25; ++i)
                        std::fprintf(stderr, "[profile]     %5.1f%%  line %s\n", 100.0 * lines[i].second / total, lines[i].first.c_str());
                }
                if (!stacks.empty())
                {
                    // by caller chain, names resolved now (a guest function by its address)
                    std::unordered_map<std::string, uint64_t> byChain;
                    for (const auto &[frames, count] : stacks)
                    {
                        std::string chain;
                        for (uintptr_t pc : frames)
                        {
                            auto f = std::upper_bound(map.begin(), map.end(), pc, [](uintptr_t v, const HostFn &fn) { return v < fn.host; });
                            const bool gen = f != map.begin() && f != map.end() && withinGenerated(std::prev(f)->host, pc);
                            char guest[24];
                            if (gen)
                                std::snprintf(guest, sizeof(guest), "guest 0x%08x", std::prev(f)->guest);
                            chain += (chain.empty() ? "" : " < ") + (gen ? std::string(guest) : symbolName(pc));
                        }
                        byChain[chain] += count;
                    }
                    std::vector<std::pair<std::string, uint64_t>> chains(byChain.begin(), byChain.end());
                    std::sort(chains.begin(), chains.end(), [](auto &a, auto &b) { return a.second > b.second; });
                    for (size_t i = 0; i < chains.size() && i < 80; ++i)
                        std::fprintf(stderr, "[profile]     %5.1f%%  called from %s\n", 100.0 * chains[i].second / total, chains[i].first.c_str());
                    stacks.clear();
                }
                std::fflush(stderr);
                hits.clear();
                other.clear();
                total = 0;
            } })
            .detach();
    }
    void profilerFrame()
    {
        if (g_spikeMs <= 0)
            return;
        const int64_t now = nowNs(), last = g_lastFrameNs.exchange(now);
        if (last && now - last > g_spikeMs * 1000000 && g_spikeToNs.load(std::memory_order_acquire) == 0)
        {
            g_spikeFromNs.store(last);
            g_spikeToNs.store(now, std::memory_order_release);
        }
    }
#elif defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
    // Linux and FreeBSD: the sampler thread sends SIGPROF to each sampled thread (tgkill / thr_kill); the handler hands its RIP back. macOS: the
    // sampler suspends each sampled thread (a Mach thread port), reads its PC and resumes it. Same reports as on Windows
    // (guest functions, host symbols, [spike] frames, SA_PROFILE_GUEST_FILE); SA_PROFILE_CALLERS and
    // SA_PROFILE_LINES are Windows only - `perf record -g` / Instruments cover them here (docs/LINUX.md, MACOS.md).
    namespace
    {
#if defined(__APPLE__)
        using SampledThread = thread_act_t;
#else
        using SampledThread = pid_t; // FreeBSD: the thread id (lwpid_t, the same type)
#endif
        std::atomic<int64_t> g_lastFrameNs{0}, g_spikeFromNs{0}, g_spikeToNs{0};
        int64_t g_spikeMs = 0;
        std::atomic<uintptr_t> g_sampledRip{0};
        std::atomic<bool> g_sampleReady{false};

        using sa_clock::nowNs; // util/clock.h

#if defined(__linux__) || defined(__FreeBSD__)
        void onSample(int, siginfo_t *, void *context)
        {
            const ucontext_t *uc = static_cast<const ucontext_t *>(context);
#if defined(__FreeBSD__)
            g_sampledRip.store(static_cast<uintptr_t>(uc->uc_mcontext.mc_rip), std::memory_order_relaxed);
#elif defined(__aarch64__) // [android] arm64 Linux: mcontext.pc
            g_sampledRip.store(static_cast<uintptr_t>(uc->uc_mcontext.pc), std::memory_order_relaxed);
#else
            g_sampledRip.store(static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]), std::memory_order_relaxed);
#endif
            g_sampleReady.store(true, std::memory_order_release);
        }
#endif

        // one sample of a thread's PC; false when the thread is gone. With `stack` (macOS, SA_PROFILE_STACKS): its return
        // addresses too, innermost first, by the frame pointer chain every arm64 macOS function keeps
        bool samplePc(SampledThread thread, uintptr_t &pc, bool &got, uintptr_t *stack = nullptr, int *depth = nullptr)
        {
            got = false;
            (void)stack, (void)depth;
#if defined(__APPLE__)
            if (thread_suspend(thread) != KERN_SUCCESS)
                return false;
            arm_thread_state64_t state{};
            mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
            if (thread_get_state(thread, ARM_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state), &count) == KERN_SUCCESS)
            {
                pc = static_cast<uintptr_t>(arm_thread_state64_get_pc(state));
                got = true;
                if (stack)
                {
                    // nothing here may allocate or lock: the thread is suspended and may hold the allocator
                    uintptr_t fp = arm_thread_state64_get_fp(state), low = arm_thread_state64_get_sp(state);
                    int n = 0;
                    stack[n++] = arm_thread_state64_get_lr(state); // a leaf's caller; the caller drops it when stale
                    while (n < kMaxStack && fp >= low && fp - low < (64u << 20) && (fp & 7u) == 0u)
                    {
                        const uintptr_t *frame = reinterpret_cast<const uintptr_t *>(fp);
                        const uintptr_t next = frame[0], ret = frame[1] & 0x0000FFFFFFFFFFFFull;
                        if (!ret)
                            break;
                        stack[n++] = ret;
                        low = fp + 16;
                        fp = next;
                    }
                    *depth = n;
                }
            }
            thread_resume(thread);
            return true;
#else
            g_sampleReady.store(false, std::memory_order_relaxed);
#if defined(__FreeBSD__)
            if (thr_kill(thread, SIGPROF) != 0)
                return false;
#else
            if (syscall(SYS_tgkill, getpid(), thread, SIGPROF) != 0)
                return false;
#endif
            const int64_t deadline = nowNs() + 2000000;
            while (!g_sampleReady.load(std::memory_order_acquire) && nowNs() < deadline)
                std::this_thread::yield();
            if (!g_sampleReady.load(std::memory_order_acquire))
                return true;
            pc = g_sampledRip.load(std::memory_order_relaxed);
            got = true;
            return true;
#endif
        }

        struct HostFn
        {
            uintptr_t host;
            uint32_t guest; // lowest guest address mapped to this host function = its start
        };

        std::vector<HostFn> buildHostMap()
        {
            std::unordered_map<uintptr_t, uint32_t> lowest;
            for (uint32_t slot = 0; slot < g_ps2RecompiledFunctionTableSlotCount; ++slot)
                if (auto fn = g_ps2RecompiledFunctionTable[slot])
                {
                    const uintptr_t host = reinterpret_cast<uintptr_t>(fn);
                    const uint32_t guest = g_ps2RecompiledFunctionTableBase + slot * 4u;
                    auto [it, inserted] = lowest.emplace(host, guest);
                    if (!inserted && guest < it->second)
                        it->second = guest;
                }
            std::vector<HostFn> map;
            for (const auto &[host, guest] : lowest)
                map.push_back({host, guest});
            std::sort(map.begin(), map.end(), [](const HostFn &a, const HostFn &b) { return a.host < b.host; });
            return map;
        }

        // the threads named in SA_PROFILE_THREAD (default GameThread): Linux by /proc/self/task/*/comm, macOS by the
        // task's threads' pthread names
        std::vector<std::pair<SampledThread, std::string>> findThreads()
        {
            std::vector<std::string> wanted{"GameThread"};
            if (const char *thread = sa_env::rawValue("SA_PROFILE_THREAD"))
            {
                wanted.clear();
                for (const char *p = thread; *p;)
                {
                    const char *comma = std::strchr(p, ',');
                    const char *e = comma ? comma : p + std::strlen(p);
                    wanted.emplace_back(p, e);
                    p = comma ? comma + 1 : e;
                }
            }
            std::vector<std::pair<SampledThread, std::string>> out;
#if defined(__APPLE__)
            thread_act_array_t list = nullptr;
            mach_msg_type_number_t n = 0;
            if (task_threads(mach_task_self(), &list, &n) != KERN_SUCCESS)
                return out;
            for (mach_msg_type_number_t i = 0; i < n; ++i)
            {
                char name[64] = {};
                bool keep = false;
                if (pthread_t pt = pthread_from_mach_thread_np(list[i]))
                {
                    pthread_getname_np(pt, name, sizeof(name));
                    for (const std::string &w : wanted)
                        keep = keep || w == name;
                }
                if (keep)
                    out.emplace_back(list[i], name); // the send right is kept: sampled until the run ends
                else
                    mach_port_deallocate(mach_task_self(), list[i]);
            }
            vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(list), n * sizeof(thread_act_t));
            return out;
#elif defined(__FreeBSD__)
            const int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID | KERN_PROC_INC_THREAD, getpid()};
            size_t bytes = 0;
            if (sysctl(mib, 4, nullptr, &bytes, nullptr, 0) != 0)
                return out;
            std::vector<kinfo_proc> list(bytes / sizeof(kinfo_proc) + 16); // threads may start in between
            bytes = list.size() * sizeof(kinfo_proc);
            if (sysctl(mib, 4, list.data(), &bytes, nullptr, 0) != 0)
                return out;
            list.resize(bytes / sizeof(kinfo_proc));
            for (const kinfo_proc &kp : list)
                for (const std::string &w : wanted)
                    if (w == kp.ki_tdname)
                        out.emplace_back(kp.ki_tid, w);
            return out;
#else
            DIR *dir = opendir("/proc/self/task");
            if (!dir)
                return out;
            while (dirent *e = readdir(dir))
            {
                if (e->d_name[0] == '.')
                    continue;
                char path[64], name[32] = {};
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/comm", e->d_name);
                if (FILE *f = std::fopen(path, "r"))
                {
                    if (std::fgets(name, sizeof(name), f))
                        name[std::strcspn(name, "\n")] = 0;
                    std::fclose(f);
                }
                for (const std::string &w : wanted)
                    if (w == name)
                        out.emplace_back(static_cast<pid_t>(std::atoi(e->d_name)), name);
            }
            closedir(dir);
            return out;
#endif
        }

        // A host address's symbol (demangled) and its function's size, from the exe's dynamic symbols (-rdynamic)
        bool hostSymbol(uintptr_t addr, std::string *name, uintptr_t *start, uint64_t *size)
        {
            Dl_info info{};
#if defined(__APPLE__) || defined(__ANDROID__) || defined(__FreeBSD__) // [android] bionic has no dladdr1 either
            // Mach-O's (and FreeBSD's) dladdr has no symbol size: the caller bounds a generated function by the next one (0 here)
            if (!dladdr(reinterpret_cast<void *>(addr), &info) || !info.dli_sname)
                return false;
            const struct
            {
                uint64_t st_size;
            } *sym = nullptr;
#else
            void *entry = nullptr;
            if (!dladdr1(reinterpret_cast<void *>(addr), &info, &entry, RTLD_DL_SYMENT) || !info.dli_sname)
                return false;
            const ElfW(Sym) *sym = static_cast<const ElfW(Sym) *>(entry);
#endif
            if (name)
            {
                int status = 0;
                char *plain = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
                *name = status == 0 && plain ? plain : info.dli_sname;
                std::free(plain);
            }
            if (start)
                *start = reinterpret_cast<uintptr_t>(info.dli_saddr);
            if (size)
                *size = sym ? sym->st_size : 0;
            return true;
        }
    }

    void startProfiler(PS2Runtime &runtime)
    {
        if (!sa_env::isNonEmpty("SA_PROFILE"))
            return;
        const double reportSeconds = sa_env::doubleOr("SA_PROFILE", 0.0) > 0.0 ? sa_env::doubleOr("SA_PROFILE", 0.0) : 5.0;
        if (sa_env::isSet("SA_PROFILE_SPIKES"))
            g_spikeMs = sa_env::int64Or("SA_PROFILE_SPIKES", 0);
        if (sa_env::isSet("SA_PROFILE_CALLERS") || sa_env::isSet("SA_PROFILE_LINES"))
            std::fprintf(stderr, "[profile] SA_PROFILE_CALLERS / SA_PROFILE_LINES are Windows only: use perf record -g on Linux, pmcstat on FreeBSD\n");
#if defined(__linux__) || defined(__FreeBSD__)
        struct sigaction sa{};
        sa.sa_sigaction = &onSample;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGPROF, &sa, nullptr);
#endif

        std::thread([&runtime, reportSeconds]() {
            const std::vector<HostFn> map = buildHostMap();
            // is the host function at `host` generated code (FUN_*, not a hook), and how long is it (symbol size)
            struct GeneratedInfo
            {
                bool generated = false;
                uint64_t size = 1u << 20; // unknown size: a 1 MB window
            };
            std::unordered_map<uintptr_t, GeneratedInfo> generatedCache;
            auto withinGenerated = [&generatedCache, &map](uintptr_t host, uintptr_t pc) {
                (void)map; // macOS bounds a function by the next one
                auto found = generatedCache.find(host);
                if (found == generatedCache.end())
                {
                    GeneratedInfo info;
                    std::string name;
                    uintptr_t start = 0;
                    uint64_t size = 0;
                    const bool known = hostSymbol(host, &name, &start, &size);
                    // generated functions are exported (-rdynamic): one dladdr cannot name is a hook (an anonymous
                    // namespace's replaceFunction target) - counting it as generated with a 1 MB window charged the host
                    // code after it to the hooked guest function (FUN_003298D8's 5%, PERFORMANCE.md 28)
                    info.generated = known && generatedName(name.c_str());
                    if (known && size && start == host)
                        info.size = size;
#if defined(__APPLE__) || defined(__FreeBSD__)
                    // no symbol sizes in this dladdr: up to the next generated function
                    if (known && start == host)
                    {
                        auto next = std::upper_bound(map.begin(), map.end(), host, [](uintptr_t v, const HostFn &f) { return v < f.host; });
                        if (next != map.end())
                            info.size = std::min<uint64_t>(info.size, next->host - host);
                    }
#endif
                    found = generatedCache.emplace(host, info).first;
                }
                return found->second.generated && pc - host < found->second.size;
            };
            auto symbolName = [](uintptr_t addr) {
                std::string name;
                if (hostSymbol(addr, &name, nullptr, nullptr))
                    return name;
                Dl_info info{};
                if (dladdr(reinterpret_cast<void *>(addr), &info) && info.dli_fname)
                {
                    const char *leaf = std::strrchr(info.dli_fname, '/');
                    return std::string(leaf ? leaf + 1 : info.dli_fname) + "!?";
                }
                return std::string("?");
            };
            std::vector<std::pair<SampledThread, std::string>> threads;
            std::unordered_map<uint32_t, uint64_t> hits;   // guest function -> samples
            std::unordered_map<uintptr_t, uint64_t> other; // host RIP -> samples
            uint64_t total = 0;
            StackCounts wholeStacks; // SA_PROFILE_STACKS
#if !defined(__APPLE__)
            if (stacksFile())
                std::fprintf(stderr, "[profile] SA_PROFILE_STACKS: Windows and macOS only (Linux: perf record -g)\n");
#endif
            const auto startTime = std::chrono::steady_clock::now();
            auto lastReport = std::chrono::steady_clock::now(), lastLook = std::chrono::steady_clock::time_point{};
            struct Timed
            {
                int64_t ns;
                uint32_t guest; // 0: host code
                uintptr_t rip;
                uint32_t thread;
            };
            std::vector<Timed> recent;
            int spikesReported = 0;
            size_t wantedCount = 1;
            for (const char *p = sa_env::rawValue("SA_PROFILE_THREAD"); p && *p; ++p)
                wantedCount += *p == ',';
            while (!runtime.isStopRequested())
            {
                std::this_thread::sleep_for(std::chrono::microseconds(500));
                if (threads.size() < wantedCount && std::chrono::steady_clock::now() - lastLook > std::chrono::seconds(1))
                {
                    lastLook = std::chrono::steady_clock::now();
                    threads = findThreads();
                }
                for (size_t ti = 0; ti < threads.size(); ++ti)
                {
                    uintptr_t rip = 0;
                    bool got = false;
                    uintptr_t raw[kMaxStack];
                    int depth = 0;
                    if (!samplePc(threads[ti].first, rip, got, stacksFile() ? raw : nullptr, &depth))
                    {
                        threads.clear(); // gone: looked for again
                        break;
                    }
                    if (!got)
                        continue;
                    ++total;
                    if (depth > 0)
                    {
                        // the link register is the caller only in a leaf (or before the prologue saved it): not when it points
                        // into the sampled function itself (left by a call it made) or repeats the first saved return
                        std::vector<uintptr_t> frames{rip};
                        Dl_info here{}, link{};
                        const uintptr_t lr = raw[0] & 0x0000FFFFFFFFFFFFull;
                        const bool known = dladdr(reinterpret_cast<void *>(rip), &here) && dladdr(reinterpret_cast<void *>(lr - 1), &link);
                        if (known && here.dli_saddr != link.dli_saddr && (depth < 2 || raw[1] != lr))
                            frames.push_back(lr - 1);
                        for (int i = 1; i < depth; ++i)
                            frames.push_back(raw[i] - 1); // a return address: the call before it
                        ++wholeStacks[frames];
                    }
                    auto it = std::upper_bound(map.begin(), map.end(), rip, [](uintptr_t v, const HostFn &f) { return v < f.host; });
                    const bool generated = it != map.begin() && it != map.end() && withinGenerated(std::prev(it)->host, rip);
                    if (generated)
                        ++hits[std::prev(it)->guest];
                    else
                        ++other[rip];
                    if (g_spikeMs > 0)
                    {
                        if (recent.size() >= 8192u)
                            recent.erase(recent.begin(), recent.begin() + 4096);
                        recent.push_back({nowNs(), generated ? std::prev(it)->guest : 0u, rip, static_cast<uint32_t>(ti)});
                    }
                }
                if (g_spikeMs > 0 && g_spikeToNs.load(std::memory_order_acquire) != 0)
                {
                    const int64_t from = g_spikeFromNs.load(), to = g_spikeToNs.load();
                    g_spikeToNs.store(0, std::memory_order_release);
                    std::unordered_map<std::string, uint64_t> by;
                    uint64_t n = 0;
                    for (const Timed &t : recent)
                        if (t.ns >= from && t.ns <= to)
                        {
                            ++n;
                            char key[32];
                            if (t.guest)
                                std::snprintf(key, sizeof(key), "guest 0x%08x", t.guest);
                            const std::string who = threads.size() > 1 && t.thread < threads.size() ? threads[t.thread].second + ": " : "";
                            by[who + (t.guest ? std::string(key) : "host " + symbolName(t.rip))]++;
                        }
                    if (n && spikesReported++ < 400)
                        reportSpike(by, n, from, to, nowNs);
                }
                const auto now = std::chrono::steady_clock::now();
                if (std::chrono::duration<double>(now - lastReport).count() < reportSeconds || total == 0)
                    continue;
                lastReport = now;
                reportGuest(hits, total, now);
                writeStacks(wholeStacks, total, std::chrono::duration<double>(now - startTime).count(), [&](uintptr_t pc) {
                    // the executable's own functions by offset: dladdr only knows the exported ones and would name the
                    // nearest of them (tools/profile_tree.py asks nm); a library's by name
                    char text[24];
                    Dl_info info{};
                    static Dl_info self{};
                    if (!self.dli_fbase)
                        dladdr(reinterpret_cast<const void *>(&stacksFile), &self);
                    if (dladdr(reinterpret_cast<void *>(pc), &info) && info.dli_fbase == self.dli_fbase)
                    {
                        std::snprintf(text, sizeof(text), "@%llx", static_cast<unsigned long long>(pc - reinterpret_cast<uintptr_t>(info.dli_fbase)));
                        return std::string(text);
                    }
                    return symbolName(pc);
                });
                std::unordered_map<std::string, uint64_t> byName;
                for (const auto &[rip, count] : other)
                    byName[symbolName(rip)] += count;
                reportHost(byName, total);
                // SA_PROFILE_RAW=<file>: the samples dladdr could not name, as "module offset count" lines appended per
                // report - for `llvm-symbolizer --obj=<module>` (functions in anonymous namespaces, static libraries)
                static const char *rawPath = sa_env::rawValue("SA_PROFILE_RAW");
                if (rawPath && *rawPath)
                    if (FILE *f = std::fopen(rawPath, "a"))
                    {
                        for (const auto &[rip, count] : other)
                        {
                            std::string name;
                            if (hostSymbol(rip, &name, nullptr, nullptr))
                                continue;
                            Dl_info info{};
                            if (dladdr(reinterpret_cast<void *>(rip), &info) && info.dli_fname && info.dli_fbase)
                                std::fprintf(f, "%s 0x%llx %llu\n", info.dli_fname,
                                             static_cast<unsigned long long>(rip - reinterpret_cast<uintptr_t>(info.dli_fbase)),
                                             static_cast<unsigned long long>(count));
                        }
                        std::fclose(f);
                    }
                std::fflush(stderr);
                hits.clear();
                other.clear();
                total = 0;
            }
        }).detach();
    }

    void profilerFrame()
    {
        if (g_spikeMs <= 0)
            return;
        const int64_t now = nowNs(), last = g_lastFrameNs.exchange(now);
        if (last && now - last > g_spikeMs * 1000000 && g_spikeToNs.load(std::memory_order_acquire) == 0)
        {
            g_spikeFromNs.store(last);
            g_spikeToNs.store(now, std::memory_order_release);
        }
    }
#else
    void startProfiler(PS2Runtime &) {}
    void profilerFrame() {}
#endif
}
