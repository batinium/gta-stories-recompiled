// [gta-recomp] One host hook called at every emulated VBlank start (EeScheduler::processEvent), on the EE thread (the thread that runs
// the guest code), with the new VBlank count. A function pointer in its own header so a game module can use it without the scheduler's
// header (which every generated file includes). Used by the achievements (src/game/sa_achievements.cpp): one evaluation per console frame.
#pragma once

#include <cstdint>

namespace ps2x
{
    using VBlankHook = void (*)(uint64_t vsyncTick);
    void setVBlankHook(VBlankHook hook); // nullptr: none (the default). Set before the guest runs.
}
