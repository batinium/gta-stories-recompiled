// [shared] A crash and a freeze leave a folder behind: <crashes>/crash-<time>/crash.txt (what happened, the host stack, the log's
// last lines) and <crashes>/freeze-<time>/freeze.txt (where every guest thread was). The launcher names the newest one and puts it
// into a problem report. For games without a report of their own; San Andreas has a fuller one (src/game/sa_diag.h).
#pragma once

#include "debug/crash.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

class PS2Runtime;

namespace sa_debug::crashfolder
{
    // Early in main(): the hooks for gtasa::installCrashHandlers. They do nothing until keepIn().
    gtasa::CrashHooks hooks();

    // Once the folders are known, after report::installLogTail: `crashes` is made when it is needed, `header` goes on top of every
    // file (the game, its version; a line each).
    void keepIn(const std::filesystem::path &crashes, const std::string &header);

    // Once per run, a freeze.txt when `frames` (the game's frame count, any thread) stood still for SA_FREEZE_SECONDS (20; 0: off)
    // while `waiting` (paused on purpose, a menu, in the background) said false. The game goes on if it can.
    void watchFreeze(PS2Runtime &runtime, std::function<uint64_t()> frames, std::function<bool()> waiting);
}
