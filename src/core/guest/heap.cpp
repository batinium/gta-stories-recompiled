// See heap.h.
#include "core/guest/heap.h"

#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_syscalls.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_write_watch.h" // usableBytes: what Windows could commit of the RAM block

#include <algorithm>
#include <cstdio>

namespace core::guestheap
{
    namespace
    {
        Layout g_layout;
        PS2Runtime::RecompiledFunction g_afterSetupHeap = nullptr; // the game's own

        PS2_GUEST_CC void afterSetupHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            runtime->configureGuestHeap(g_layout.runtimeHeapBase, g_layout.runtimeHeapLimit);
            std::fprintf(stderr, "[%s] runtime guest heap at 0x%x-0x%x\n", g_layout.tag, g_layout.runtimeHeapBase, g_layout.runtimeHeapLimit);
            g_afterSetupHeap(rdram, ctx, runtime);
        }

        // newlib's sbrk refuses to grow past what this says: the main thread's stack base, below the top the game asked for (not the
        // runtime's own small heap's end, its answer otherwise)
        PS2_GUEST_CC void endOfHeap(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            setReturnU32(ctx, g_layout.ramTop() - g_layout.mainStack);
            ctx->pc = GPR_U32(ctx, 31);
        }
    }

    void install(PS2Runtime &runtime, const Layout &layout)
    {
        g_layout = layout;
        if (layout.poolBase)
            ps2_syscalls::setRuntimePoolBase(layout.poolBase); // before the first SifBindRpc
        if (layout.afterSetupHeap && layout.runtimeHeapLimit > layout.runtimeHeapBase)
        {
            if (const PS2Runtime::RecompiledFunction own = runtime.lookupFunction(layout.afterSetupHeap); own != &afterSetupHeap)
                g_afterSetupHeap = own; // (installed twice: the game's own stays the one we had)
            if (!g_afterSetupHeap || !runtime.replaceFunction(layout.afterSetupHeap, &afterSetupHeap))
                std::fprintf(stderr, "[%s] cannot hook 0x%x: the runtime's guest heap stays at the game's _end\n", layout.tag, layout.afterSetupHeap);
        }
        if (layout.endOfHeap && layout.ramTop)
            runtime.replaceFunction(layout.endOfHeap, &endOfHeap);
    }

    uint32_t ramTop(int megabytes)
    {
        uint64_t top = static_cast<uint64_t>(std::max(megabytes, 32)) << 20;
        top = std::min<uint64_t>(top, PS2_RAM_SIZE);
        if (const size_t usable = ps2writewatch::usableBytes(); usable && usable >= (32u << 20))
            top = std::min<uint64_t>(top, usable & ~static_cast<size_t>(0xFFFFF));
        return static_cast<uint32_t>(top);
    }
}
