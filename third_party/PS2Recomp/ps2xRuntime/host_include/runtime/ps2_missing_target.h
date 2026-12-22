// [sa] One host hook asked before a guest call or jump to an address without a function is reported ("[guest-branch:missing-target]";
// the guest thread then ends). In its own header, like ee_vblank_hook.h: the generated files do not include it.
#pragma once

#include <cstdint>

struct R5900Context;

namespace ps2x
{
    // True: the hook has put ctx (pc too) where the guest goes on; the host frames unwind to the dispatcher.
    using MissingTargetHook = bool (*)(uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc);
    void setMissingTargetHook(MissingTargetHook hook); // nullptr: none (the default). Set before the guest runs.
}
