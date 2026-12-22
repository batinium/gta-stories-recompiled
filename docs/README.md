# Documentation

The pages of GTA Stories Recompiled: Liberty City Stories and Vice City Stories. Start with the [README](../README.md).

## Playing

| Page | What it covers |
|---|---|
| [PLAYERS_GUIDE.md](../games/stories/docs/PLAYERS_GUIDE.md) | everything about installing and running both games, on a computer, an Android phone, an iPhone or iPad |
| [MANUAL_INSTALL.md](../games/stories/docs/MANUAL_INSTALL.md) | building your own launcher from the source archive, and what to do when an antivirus or a network blocks something |
| [OFFLINE_SETUP.md](../games/stories/docs/OFFLINE_SETUP.md) | every file the build downloads, to save by hand when downloads are blocked |
| [CONTROLS.md](../games/stories/docs/CONTROLS.md) | keyboard, mouse and gamepad, and changing the bindings |
| [TRAINER.md](../games/stories/docs/TRAINER.md) | the F5 trainer: player, weapons, vehicles, teleports, the world, the mission launcher |
| [LAUNCHER.md](../games/stories/docs/LAUNCHER.md) | what the launcher has that is Stories' own |
| [STORIES.md](../games/stories/docs/STORIES.md) | GTA Stories: both cities in one world, joined by a bridge (experimental) |
| [ANDROID.md](../games/stories/docs/ANDROID.md) | the Android app: what is Stories' own |
| [IOS.md](../games/stories/docs/IOS.md) | iPhone and iPad: one app for both games, built on your Mac |
| [MACOS.md](../games/stories/docs/MACOS.md) | the Mac build: Apple Silicon, Metal |
| [LINUX.md](../games/stories/docs/LINUX.md) | the Linux build: Vulkan, the distribution's own compiler |
| [PRIVACY.md](PRIVACY.md) | what the launcher and the apps send, and when |
| [releases/](../games/stories/docs/releases/) | the notes of every release |

## Working on the code

| Page | What it covers |
|---|---|
| [DEBUGGING.md](../games/stories/docs/DEBUGGING.md) | switches, rules for hooks, and faults seen before |
| [game-internals.md](../games/stories/docs/game-internals.md) | how Vice City Stories works inside |
| [LCS.md](../games/stories/docs/LCS.md) | Liberty City Stories: how it works inside, its switches and its state |
| [DISC.md](../games/stories/docs/DISC.md) | the Vice City Stories disc: what is on it |
| [PERFORMANCE.md](../games/stories/docs/PERFORMANCE.md) | frame rate: what was measured, what was done |
| [NATIVE_RENDERER.md](../games/stories/docs/NATIVE_RENDERER.md) | the native renderer: the plan and its stages |
| [RSL_SUBMISSION.md](../games/stories/docs/RSL_SUBMISSION.md) | drawing at the level of the game's own render layer (RSL): the plan |
| [FULLY_NATIVE.md](../games/stories/docs/FULLY_NATIVE.md) | the steps left before nothing goes through the emulated GS, VU1 or IOP |
| [RELEASING.md](../games/stories/docs/RELEASING.md) | how a release is made, what is in it |
| [UPSTREAM_README.md](../games/stories/docs/UPSTREAM_README.md) | the README of gothamor's gta-vcs-recomp, which this project is built on |
| [PATCHES.md](../games/stories/docs/PATCHES.md) | Stories' own changes that a reader of the runtime should know about |
| [PS2RECOMP_PATCHES.md](PS2RECOMP_PATCHES.md) | every change to the recompiler, the runtime and the shared code, with its switch and why it exists |
| [SHARED_CODE.md](SHARED_CODE.md) | one copy of game-neutral code for every game: where it lives, how a game plugs in, the check |
| [PLATFORM_RULES.md](PLATFORM_RULES.md) | where code lives so every platform gets a feature the same day |
| [HELPERS.md](HELPERS.md) | where shared helpers live, and the ones that are still copied around |
| [SHADERS.md](SHADERS.md) | shaders written once in HLSL and compiled for D3D11, Vulkan and Metal |
| [ANALYZER_SYMBOLS.md](ANALYZER_SYMBOLS.md) | the analyzer's optional table of SDK names (not shipped) |
| [OFFLINE_SETUP.md (shared)](OFFLINE_SETUP.md) | the shared list of downloads the build tools fetch, for every game (Stories' own page is above) |
| [Contributing](../CONTRIBUTING.md) | the rules for a pull request |
