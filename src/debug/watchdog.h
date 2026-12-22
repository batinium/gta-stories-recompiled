// Debug aid: with SA_WATCHDOG=<seconds> set, prints the EE thread states
// (pc/ra/status/wait) periodically so hangs show where every thread is.
#pragma once

#include <cstdint>
#include <cstdio>

class PS2Runtime;

namespace gtasa
{
    void startWatchdog(PS2Runtime &runtime);

    // The EE's threads (pc, ra, status, wait) and the IOP's counters, one line each after `tag`. `lastCycle`: the EE clock of the
    // last call, for the difference. Any thread.
    void writeGuestState(std::FILE *out, PS2Runtime &runtime, const char *tag, uint64_t &lastCycle);
}
