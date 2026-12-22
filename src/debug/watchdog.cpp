#include "watchdog.h"
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)

#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace gtasa
{
    void writeGuestState(std::FILE *out, PS2Runtime &runtime, const char *tag, uint64_t &lastCycle)
    {
        const EeKernelSnapshot snap = runtime.eeScheduler().snapshot();
        std::fprintf(out, "%s cycle=%llu (+%llu) running=%d pc=%08x ra=%08x\n", tag, static_cast<unsigned long long>(snap.eeCycle),
                     static_cast<unsigned long long>(snap.eeCycle - lastCycle), snap.runningThreadId,
                     runtime.m_debugPc.load(std::memory_order_relaxed), runtime.m_debugRa.load(std::memory_order_relaxed));
        lastCycle = snap.eeCycle;
        const ps2x::iop::DebugSnapshot iop = runtime.iopDebugSnapshot();
        std::fprintf(out, "%s iop cycles=%llu instructions=%llu modules=%u threads=%u rpcServers=%u\n", tag,
                     static_cast<unsigned long long>(iop.emulatorCycles), static_cast<unsigned long long>(iop.emulatorInstructions),
                     iop.emulatorLoadedModules, iop.emulatorThreads, iop.emulatorRpcServers);
        for (const std::string &d : iop.diagnostics)
            std::fprintf(out, "%s iop: %s\n", tag, d.c_str());
        for (const EeThreadSnapshot &t : snap.threads)
            std::fprintf(out, "%s   thread %d prio=%d status=%d wait=%d/%d pc=%08x ra=%08x entry=%08x\n", tag, t.id, t.currentPriority,
                         static_cast<int>(t.status), static_cast<int>(t.waitReason), t.waitId, t.pc, t.ra, t.entry);
    }

    void startWatchdog(PS2Runtime &runtime)
    {
        if (!sa_env::isNonEmpty("SA_WATCHDOG"))
            return;
        const double seconds = sa_env::doubleOr("SA_WATCHDOG", 0.0) > 0.0 ? sa_env::doubleOr("SA_WATCHDOG", 0.0) : 1.0;

        std::thread([&runtime, seconds]()
                    {
            const auto period = std::chrono::milliseconds(static_cast<int>(seconds * 1000.0));
            uint64_t lastCycle = 0;
            while (!runtime.isStopRequested())
            {
                std::this_thread::sleep_for(period);
                writeGuestState(stderr, runtime, "[watchdog]", lastCycle);
                std::fflush(stderr);
            } })
            .detach();
    }
}
