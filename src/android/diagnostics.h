// [android] The game's heartbeat and stall watchdog (docs/ANDROID.md "Diagnostics"): lines in game.log that a crash
// report carries, so a freeze or a device loss can be read without the player doing anything technical.
//   [hb] t=<s> frames=<n> fps=<x> frame_ms_max=<x> thermal=<s> battery=<pct>/<C> mem_free=<MB> game=<g> driver=<d>
//   [hb+] game_fps=<x> cooling=<0|1> headroom=<x> refresh=<Hz>   (the game's own rate; the heat step-down; the panel)
//   [hb-threads] <s> s: <thread> <cpu %>[(runq <%>)]<state> ...   (busiest first; runq = runnable but not running)
//   [hb-hw] cpu MHz cur/max ...; gpu MHz ...; temp C ...; io read <MB/s> (storage <MB/s>, <n> calls)   (what the phone allows)
//   [slow] episode <n> begins ... / +<s> s ... / over after <s> s: the host or the game under 10 fps for 3 s while in the
//          foreground (the watchdog below only sees no frame at all); a thread dump, then the same -threads / -hw lines
//          every 2 s (every 10 s after a minute)
//   [watchdog] no frame for <n> s (last hb ...) + one line per native thread (name, state, wchan)
// The render worker's own counters ([render-worker] ... every 5 s) are switched on here too (PS2X_RENDER_THREAD_LOG).
// The phone's side (thermal status, battery, free memory, in the foreground or not) comes from Java (Diag.java) as a few
// numbers every few seconds. VCS_WATCHDOG=0 (files/env.txt) turns the watchdog off; the heartbeat stays.
#pragma once

namespace vcs_android
{
    // Once, from the game's main after env.txt is read. A detached thread that wakes every second; never touches the game.
    void startDiagnostics();
}
