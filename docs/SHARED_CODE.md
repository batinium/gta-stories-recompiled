# Shared code: one copy for every game

This repository builds San Andreas, Bully and GTA Stories (Liberty City Stories and Vice City Stories) from one code base. They share the recompiler, the runtime, the
renderer, the menus, the settings, the recorder and the launcher. The rule that keeps it that way:

**Code that does not depend on one game is written once, lives in a shared folder, and every game uses it.** A fix or a new
feature there reaches every game the same day. No game keeps its own copy of something another one has.

So before you write something for one game, look whether another game has it. If it does, use that code. If that code
sits in another game's folder, move its neutral part to a shared folder first, then call it from every game.

## Where things go

| Folder | Holds | Rule |
|---|---|---|
| `src/ui/`, `src/settings/`, `src/render/`, `src/rhi/`, `src/platform/`, `src/util/`, `src/debug/`, `src/disc/`, `src/net/`, `src/sound/` | menus, settings registry, renderer, window and input, helpers, reports | shared: no game's addresses, no game's files, no "which game is this" test |
| `src/core/` | what used to be San Andreas' own but serves every game: guest memory and hooks, RenderWare files and pacing, recording and captures, input and prompts, display and upscaling settings, timing, models of another version of the game drawn in place of the console's (`src/core/models/`: Gamebryo `.nif` meshes, found by the geometry the VU1 gets); and modules a game takes when it has the feature (the launcher uses them for its pages): the mod manager's files (`src/core/mods/`) and RetroAchievements (`src/core/achievements/`), which `src/core/core.cmake` leaves out of `RECOMP_CORE_SOURCES` (a game takes them in with `recomp_core_achievements()` and its own list of mod files: San Andreas and Bully do) | shared, like the folders above. Names without `sa_`; namespaces `core::...` |
| `launcher/` | the launcher of every game | shared; a game's descriptor (`launcher/core/game_sa.h`, `launcher.h`, `games/stories/launcher/game.h`) names it and lists its titles, one or several; what only one game has plugs in through `launcher/model/game_part.h` from its own folder; no launcher file includes one of `src/game/` (a page only one game has is switched by `launcher/model/caps.h`) |
| `tools/` | build, checks, hidden runs | shared; a tool that knows one game takes the game as an argument |
| `src/ios/` | the iPhone / iPad app: its bundle, start-up, launcher, game pack (`IOS.md`) | shared; what a game adds is `src/ios/ios_game.h`, its `ios.cmake` and its `ios_pack.json`. San Andreas' own there: `ios.cmake`, `ios_game_sa.mm`, `pack_abi_sa.h` |
| `src/android/`, `android/app/` | the Android app of San Andreas and Bully: start-up, game pack, the launcher's Java side (`ANDROID.md`, "One app project, two games"). `android/shared/` is also in Stories' app | shared; what a game adds is `src/android/android_game.h`, its `android.cmake` and `phone` in `tools/games/<game>.json`. San Andreas' own there: `android_game_sa.cpp`, `pack_entry.cpp`, `pack_overlays_sa.cpp`, `https_android.*`, and the Java classes behind `BuildConfig.HAS_MODS` and `HAS_ACHIEVEMENTS` |
| `src/game/`, `main.cpp` | San Andreas: its addresses, hooks, trainer, mods, HUD | San Andreas' own (one day `games/sa/`) |
| `games/<name>/` | one game: its addresses, hooks, function map, its host file, its settings and touch layout, its build (`game.cmake`) | that game's own; it may use every shared folder, never another game's folder |

`src/core/` (without those two modules), `src/ui/`, `src/settings/`, `src/util/`, `src/debug/` and `src/disc/` are built once per game
as the object library `recomp_core` (`src/core/core.cmake`: `RECOMP_CORE_SOURCES`; the runtime makes it from `PS2X_RUNNER_CORE_SOURCES`
with the runner's flags and links it into the game, on the desktop, Android's libmain.so and the iOS app alike). Every file there
links into every game: a new file in those folders is in every game at once, so it may only ask its game through a host function.
San Andreas takes these files out of its `src/*.cpp` list; a game's `game.cmake` lists only its own files.

What belongs to a game: addresses and struct offsets, hooks of its functions, its scripts and mission logic, its trainer
pages, what its pad buttons mean in each situation, its texts and data files. Everything around that is shared: how a key
setting is stored and shown, how a video is written, how a frame is timed, how a texture file is read, how the menus look.

## How a game plugs in

Shared code never asks which game it runs in. The game hands in what differs, in one of three ways:

1. **A host interface.** A header in a shared folder declares a few functions; each game defines them once, in a host file
   of its own. The menus work this way today: `src/ui/menu_host.h` declares `ui::host::say`, `drawOthers`, `sessionRows` ...,
   San Andreas defines them in `sa_menu_host.cpp`, Bully in `menu_host.cpp` (`returnToTab`: the F5 menu a page goes back to). The code in `src/core/`
   asks through `src/core/host.h` (`core::host::keyboardInUse`, `sayFor`, `promptKeyName`, `problemState`, `upscaleJitters`, ...): San Andreas defines it in
   `sa_core_host.cpp`, Bully in `menu_host.cpp`. A game that forgets one does not link, which is what
   we want. Use this for questions the shared code asks while running ("what is the player doing", "what goes into a
   problem report about the game"). A new `core::host` function is defined in every game in the same change.
   `core::host::game()` returns what the game is (`src/core/game_info.h`: data folder and its variable, file prefix, control port, settings file); the constants are `gtasa::kGameInfo` (`src/util/sa_game_info.h`) and `bully::kGameInfo` (`game.h`), and the launcher's descriptors read the same ones.
2. **Values handed to install().** Addresses and other numbers go in as arguments: the shared RenderWare pacing gets the
   addresses of its functions from the game that installs it, in a small struct; the write watch (`debug/watch.h`) gets the
   game's code range, the crash handler (`debug/crash.h`) the game's report hooks. The shared code holds no address.
   The start of every game's `main` is `src/core/boot/start.h`: the program's folder, finding the disc image (first argument,
   a variable, `iso=` in an ini, the first image in given folders), the disc image with a layer of replaced files over it
   (`MappedDisc`, `DiscLayer`), copying out and checking the executable (`stageElf`, with the game's name, file name and
   sha1 in a `Disc`), the window's last place and `--dump-settings-json`. Moving the runtime's own heap and RPC pools out of
   the game's heap, and the game's EndOfHeap ceiling, is `src/core/guest/heap.h`: each game hands in its addresses and its
   memory top in a `Layout` (San Andreas, Bully, both Stories games). The data folder stays each game's own.
   A host-side allocator over guest memory, for a game that takes over one of its allocators (Bully's Lua for script mods), is
   `src/core/guest/arena.h`: the game hands it a function that gets more guest memory.
3. **The settings registry.** Each game adds its settings with `settings::add` (`src/settings/settings.h`); shared features
   register their own rows. The menu, the file, the environment switches and the profiles then work the same in every game.

The game's names, its disc, its data folder and the start of its file names come from its descriptor (`game.h`
for Bully; the launcher's descriptors use them).

Do not use `#ifdef` per game, `if (game == ...)`, or a game's environment prefix (`BULLY_...`) inside a shared folder.

## Moving a file to core

When a game needs a file from another game's folder, or two games carry the same thing:

1. Split the file into the part that knows the game (addresses, hooks, the game's state) and the part that does not.
2. Put the neutral part into `src/core/<topic>/` without the `sa_` prefix and with a `core::` namespace. Keep its comment
   and its switches (a `SA_...` variable a player may already use keeps its name).
3. Turn what the neutral part asked of the game into a host function or an install() argument (above).
4. Change the first game to use it and keep its game part in its own folder. Then the second game. Remove the copy.
5. Build the games that use it and run the check each step names; they must behave as before.
6. Shrink the baseline (`python3 tools/check_shared_code.py --update`, by whoever merges) and say in the commit message
   which entries are gone.

One move per change: a reviewer must be able to see that nothing else changed.

## Before you commit

- [ ] I looked in every game for what I was about to write (`python3 tools/find_helper.py <words>` searches them all and says whose
      each place is).
- [ ] Nothing in my change copies code from another game; a fix in shared code is not made in only one game's copy.
- [ ] A new file more than one game can use is in a shared folder, not in a game folder.
- [ ] No shared file got an address, a game's include or a "which game" test.
- [ ] `sh tools/hooks/pre-merge-gates.sh` passes (the gate `shared_code` is part of it).
- [ ] If I changed shared code, the games that use it still build.

## Exceptions

Some things look alike and are not copies (two tables of different data, two games' different physics fixes with the same
name). The gate knows the ones that existed when it came in: `tools/shared_code_baseline.json`, every entry with its reason.
`python3 tools/check_shared_code.py --list` prints them; the ones marked "to migrate" are the work list, in the order of
the steps they name.

A new deliberate exception carries a marker on its line or one of the three lines above it:

```cpp
// shared-ok: Bully's dorm list is its own data; the table shape is all it has in common
```

The reason is a sentence. A marker without one fails the gate. The baseline only shrinks: a new entry needs
`--update --allow-growth --reason '<sentence>'`, run by the person who merges, after a look at the change.

## Parked paths

A game that joins the repository with its own copies of the shared code cannot move onto it in one change. GTA Stories
(Liberty City Stories and Vice City Stories) joined on 2026-12-21 that way: its code sits in `games/stories/`, as it
was in the Stories repository. It is **parked**: listed in
`tools/parked_paths.txt`, one folder per line, in brackets the gates that still leave it out, then the reason. All other
gates cover it: today Stories' folders are parked for `shared_code` only. Nothing in a parked folder is built into San Andreas or Bully.

Done so far: Stories builds on the shared runtime, recompiler, recompile tools and `src/platform`, `src/rhi`, `src/render`,
`src/util` (`games/stories/game.cmake`, 2026-12-21); its `VCS_*` environment names reach the shared code as `SA_*`
(`games/stories/common/env_alias.h`). On the desktop it also uses recomp_core: settings, F2 menu, trainer window, prompts,
captures, recorder, crash handler, debug and disc helpers, and the shared start (`src/core/boot/start.h`, 2026-12-22); its side of them is `games/stories/common/stories_menus.cpp`,
`stories_trainer.cpp` and `stories_capture.cpp`. Its launcher is the shared one with a part of its own (`games/stories/launcher/`). On phones it uses the shared touch controls, the GPU driver
loader, the orientation setting and the iOS shell and game packs. The Android app is the shared one too (2026-12-21). Still its own: sound.

Stories is ported stage by stage, smallest risk first: each stage moves one part onto the shared code (or into `src/core/`),
makes the gates pass on it, and in the same change takes its paths off the list (or narrows a line to what is still left).
When the list is empty, Stories follows every rule on this page.

The list only shrinks. The gate `parked` (`python3 tools/parked.py`, commit set) fails on a line that is not in the list as
it was committed or names a gate more than before, unless its reason ends with `grow-ok: <why>`, and on a line that names a
folder no longer in the tree. `python3 tools/parked.py --list` prints the list.

## The gate

`python3 tools/check_shared_code.py` (gate `shared_code`, in the commit set of `sh tools/hooks/pre-merge-gates.sh`) fails on:

| Rule | What it means |
|---|---|
| `shared-clone` | code copied between `games/<name>/` and any other place (the clone rule of `tools/check_duplicates.py`) |
| `shared-name` | a helper in a game folder with the name of one outside it (one plain word such as `read` does not count) |
| `shared-body` | a function in a game folder with the same body as one outside it |
| `game-uses-sa` | a game folder includes, or its `game.cmake` builds, a file of `src/game/` |
| `shared-uses-game` | a shared file includes a file of `src/game/` or `games/` |
| `shared-game-check` | a shared file tests which game it is (`BULLY_...`, `== "bully"`) |
| `shared-address` | a game address on a guest-memory line of a shared file |
| `shared-reason`, `shared-ok-reason` | a baselined entry or a marker without a reason |

It takes about 3 seconds. Inside `src/` the older gate `tools/check_duplicates.py` still finds copies between San Andreas'
own files ([Search before you write](HELPERS.md)).
