// [sa] What the processor offers this process, and what kind of computer it is (docs/PLATFORM_RULES.md: no OS calls in game code).
// Any thread; asks the system each time.
#pragma once

namespace platform
{
    // Logical processors this process may run on (a limit set from outside counts: taskset, `start /affinity`, a container). At least 1.
    int usableCores();
    // A Steam Deck or another handheld PC: processor and graphics share one small power budget. Linux only, false elsewhere.
    bool handheldPc();
}
