// [sa] The input snapshot a game frame started with (ns, host clock), from the game thread's frame start to the renderer's frame end: what
// gsHwFrameBuildNs measures from. GS stage thread, right before GSHwBackendHandle::endFrame; 0 = not known. (Not in gs_hw.h: the text of
// the headers below include/ is the game packs' interface.)
#pragma once

#include <cstdint>

void gsHwSetFrameInput(int64_t inputNs);
