// [sa] The game layer holds the game thread for a while (src/game/sa_unfocused.cpp: paused behind another window). The IOP then stops at
// once, not after the half second it gives a thread that may only be busy (ps2_iop_host.cpp) - in a cutscene the voices would be that
// much ahead afterwards - and the host's own sound streams wait too (ps2_audio_out.cpp).
#pragma once

#include <atomic>

inline std::atomic<bool> g_ps2GameHeld{false};
