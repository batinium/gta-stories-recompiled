// [shared] Where a game's heap ends and where the runtime's own guest memory goes, for every game (docs/SHARED_CODE.md).
//
// crt0 calls SetupHeap(_end, -1), and the runtime then hands out its own guest allocations (guestMalloc: a GS reset packet, IOP host
// buffers, thread stacks) from the game's _end, where the games' own heaps start too. Its other pools (SIF RPC packets and server
// descriptors, TLS, boot-mode entries) sit at 0x1F00000 by default, inside any heap that runs up to the stack. Both landed in Liberty
// City Stories' models and froze it. install() moves them to the part of memory the PS2's kernel kept for itself, below every game's
// ELF, right after SetupHeap, and answers EndOfHeap with the top the game hands in, less its main thread's stack: San Andreas' and
// Bully's heaps grow past the PS2's 32 MB there, the room mods need.
// The game hands in its own function addresses, the top and the places in the kernel area (it may use part of that area itself).
#pragma once

#include <cstdint>

class PS2Runtime;

namespace core::guestheap
{
    struct Layout
    {
        const char *tag = "game";          // the log line's "[tag]"
        uint32_t afterSetupHeap = 0;       // the game's function crt0 calls right after SetupHeap (0: the runtime's heap stays at _end)
        uint32_t runtimeHeapBase = 0;      // where guestMalloc's heap goes from then on, [base, limit)
        uint32_t runtimeHeapLimit = 0;
        uint32_t poolBase = 0;             // the runtime's pools, 0x31000 bytes (ps2_syscalls::setRuntimePoolBase; 0: where they are)
        uint32_t endOfHeap = 0;            // the game's EndOfHeap (the syscall's stub; 0: the runtime's own answer)
        uint32_t (*ramTop)() = nullptr;    // the top of the RAM the game's heap may grow to, asked at the call
        uint32_t mainStack = 0;            // bytes of the main thread's stack below that top
    };

    // When the game's ELF is loaded (its overrides), before the game runs. One layout per process.
    void install(PS2Runtime &runtime, const Layout &layout);

    // The top of `megabytes` MB of RAM (32: the PS2's), never past the runtime's RAM block or what the system could give of it.
    uint32_t ramTop(int megabytes);
}
