#pragma once

namespace gtasa
{
    // What the game adds to a crash report (all optional, each may be null). They run inside the crash handler: no allocation,
    // no lock another thread may hold. San Andreas: its crash folder (game/sa_diag.h onFatalSignal / onFatalException / crashLine).
    struct CrashHooks
    {
        // Linux, macOS, the phones: a fatal signal (0: std::terminate, SIGABRT: abort()), first, before the report is printed
        void (*onFatalSignal)(int sig, const void *hostPc, const void *faultAddress) = nullptr;
        // Windows: an unhandled exception, an invalid CRT parameter, std::terminate, abort(), first
        void (*onFatalException)(const char *what, unsigned long code, const void *hostPc, const void *faultAddress) = nullptr;
        // each piece of the report (the host stack as it is walked), before it goes to stderr
        void (*crashLine)(const char *line) = nullptr;
        // Windows: after the last line, before the program ends: whatever still passes stderr on (San Andreas: the pipe to its run log)
        void (*finishOutput)() = nullptr;
    };

    // Print a reason and symbolized stack on uncaught exceptions, abort() and crashes.
    void installCrashHandlers(const CrashHooks &hooks);
}
