# GTA Stories: its own changes

The changes made for Liberty City Stories and Vice City Stories in their own code (`games/stories/`) that a reader of the runtime should
know about. Changes to the recompiler, the runtime and `src/core/`, which every game gets, are in
[PS2RECOMP_PATCHES.md](../../../docs/PS2RECOMP_PATCHES.md): the ones made for GTA Stories have the marker `[stories]` there.
How the games work inside is in [game-internals.md](game-internals.md) (Vice City Stories) and [LCS.md](LCS.md) (Liberty City Stories).

| File | Change | Why |
|---|---|---|
| `src/debug/crash.*`, `src/debug/crash_folder.*` (new), `src/debug/watchdog.*` (`writeGuestState`), `games/stories/main.cpp` | [stories] A crash or a freeze of GTA Stories leaves `crashes/crash-<time>/crash.txt` or `freeze-<time>/freeze.txt` (reason, log's end, host stack or guest threads). The crash report's pieces go to `CrashHooks::crashLine` on every system, not on Windows only | "The game crashed, not sure why" with nothing on disk to say why. `SA_FREEZE_SECONDS=0`: no freeze report |
