# Android

GTA Stories Recompiled is one app for both cities, Liberty City Stories and Vice City Stories. It is the same app project as San
Andreas' and Bully's (`android/app`, `launcher/`): docs/ANDROID.md says how the app, the game packs, the
touch controls, the settings, the custom GPU driver, safe graphics, crash reports and signing work. This page holds what is
Stories' own.

**Players**: the step-by-step guide is the [Player's guide](PLAYERS_GUIDE.md#android-step-by-step).

The app holds no game code. Each city's code is a **game pack** of its own that you make from your disc, in the app (Game pack > **Build
on this phone**) or on a computer
(`GTAStoriesRecompiled-vcs-pack.storiespack`, `...-lcs-pack.storiespack`). A pack is for your own phone only: never share it.

## Building

```
python3 games/stories/tools/android.py build                          the app (build/stories/android/out/)
python3 games/stories/tools/android.py pack "<your disc>.iso"         that city's game pack; the disc says which city
python3 games/stories/tools/android.py install                        the app on the connected phone
python3 games/stories/tools/android.py push-pack --game vcs|lcs       a pack to the phone; the app takes it at its next start
python3 games/stories/tools/android.py build --release                signed with your own key (docs/SIDELOAD.md)
```

This is `tools/android.py --game stories`; `--game vcs|lcs` is its `--title`. The older names `apk`, `build-game`, `push-game` and
`--debug-key` still work. The launcher's Mobile page on a computer runs the same commands, and `build-android-pack.bat` /
`.command` make a pack without it. `tools/games/stories.json` ("phone") says what the app is: its id, name, icon, titles, version
code and extra parts.

- **App id** `com.batinium.gtastories`, and it never changes: a phone only updates an app with the same id and signing key.
- **versionCode** `((X*100 + Y)*100 + Z)*1000 + N`: `X.Y.Z` is `games/stories/VERSION`, `N` is `games/stories/BUILD_NUMBER`
  (up by one for each release on the same version, back to 1 with a new one).
- **Needs** Android 10 or newer, 64-bit, Vulkan 1.3.

## What is Stories' own

| What | Where |
| --- | --- |
| Which city is shown, each city's disc, pack, data folder, saves | `games/stories/launcher/game.h` (`kTitles`), `launcher/core/game.h` (`Title`) |
| The pack's entry, the app's start | `games/stories/src/android/` |
| The first start after the old app, the disc and mod files handed to the game | `games/stories/android/java/`: `GamePart`, `OldApp` |
| The mod importer | `ModFormats`, `ModStore`, `ModStoreJson` in the same folder (the desktop's is `games/stories/tools/mods.py`) |
| Gyro aiming and phone vibration | shared: `src/android/feel.cpp`, `PhoneFeel.java`; switched on by the feature `phone_feel` |

**The pack made on the phone** is the shared builder's (docs/ANDROID.md): what it
needs of Stories is `pack_build` in `tools/games/stories.json`. Each city has a folder of its own, `files/phonebuild/vcs` and `.../lcs`,
with its progress, its files for the next build and its pack until the app has taken it over; the build tools are in
`files/phonebuild/tools` for both. One city is built at a time.

On the phone: `files/vcs.ini` (the settings, shared by both cities), `files/launcher.ini`, `files/pack/<city>/`,
`files/userdata` (Vice City's memory card, mods and caches), `files/userdata-lcs` (Liberty City's).

## Coming from version 0.3.4 or older

Until 0.3.4 this was another app inside, with the same id. The first start of the new one (`OldApp.java`, once) takes over what the
old one kept:

- **Saves and mods** stay where they were.
- **Settings** stay in `vcs.ini`. Gyro and vibration, which the old app kept elsewhere, are added to it.
- **The discs** you picked are found again, with their permission. The city shown last is shown again.
- **Touch buttons**: whether they show, their style, size and strength. Positions of your own old layouts are not taken over.
- **Your own GPU driver** stays installed and chosen. Compatibility mode becomes *Safe graphics*.
- **The game packs must be made once more**: the old library files do not fit the new app, which says so on the Play page. An old
  library is only deleted after that city's new pack is in.

Gone with the old app: the side panel in the game (its things are in the settings menu, the trainer and the buttons at the top),
Lossless Scaling frame generation (it may come back), `.cbs` and `.psv` saves, and "keep it where it
is" for newly added mods. Mods that were added that way keep working.

Checks: `python3 games/stories/tools/android_mods_check.py` (the mod importer, plain Java), `python3 tools/android.py device-check`.

## Device requirements

Vulkan 1.3 with dynamic rendering, synchronization2, demote-to-helper, depth clamp, clip distance and
`VK_KHR_push_descriptor` (`rhi_vulkan.cpp`, pickDevice). Dual-source blend is used when present and optional since
2026-11-21 (below). Checked 2026-11-17 on an Honor PNM-N49 (Snapdragon SM8850,
Adreno 840, Vulkan 1.4.295): all present, plus `VK_KHR_calibrated_timestamps`.

### Blending without dual-source (Arm Mali, 2026-11-21)

Mali drivers expose no `dualSrcBlend`; the device used to be refused (a Mali-G720 report: "Failed to initialize
runtime"). Now `usable()` does not ask for it, the device enables it only when present (log
`[rhi] Vulkan: dual-source blend present / absent`) and `rhi::Device::dualSourceBlend()` tells the GS renderer, which
logs `[gs-hw] blend path: dual-source (reference)` or `single-source (...)`.

The GS blend `(A - B) * C / 128 + D` needs C as a blend factor in 8 of its equations (`Cs*C + Cd*(1-C)`,
`Cs*(1+C) - Cd*C`, `(Cs-Cd)*C`, `Cs*(1-C) + Cd*C`, `Cd*(1-C)`, the `A=2 B=1 D=0` one, `Cs + Cd*C`, `Cd*C`). The
reference passes C as the shader's second output (`Src1Alpha`). The single-source form (ps2xRuntime `gs_blend.h`,
`toSingleSource`) keeps every colour factor and op and replaces only the source of C:
- C = As: the pixel shader writes `min(As/128, 1)` into the colour's alpha (`gs_draw.hlsl DUAL_SOURCE=2`, 14 more
  pixel shaders), colour factors `SrcAlpha` / `InvSrcAlpha`. The alpha channel would then store C, not As: its own
  factors are `Constant` (blend constant alpha 128/255) / `Zero`, so it stores `C * 128/255 = As` - exact for As up to
  0x80; above that 0x80 is stored (bit 7, DATE's, still right). Seen only where a later pass reads that alpha (Ad
  blends are taken as 1.0 anyway, render-target textures with alpha above 0x80).
- C = Ad or FIX: one value for the draw (the shader takes Ad as 1.0 on both paths, FIX/128 at most 1): colour factors
  `Constant` / `InvConstant` with the blend constant rgb = C, the plain shader, alpha as the reference. Exact.

gs_blend_check.cpp (gone since the runtime is shared; host, no GPU) models both paths for every equation, C source and 8-bit input: colour
identical to the reference everywhere; at most 1 step off if a GPU rounds the shader's alpha to 8 bits before blending
(C = As only). Two differences from the PS2 belong to the reference itself, both paths: `Cs*(1+C) - Cd*C` saturates
`Cs*(1+C)` in the shader output, and `A=2 B=1 D=0` (`Cs - Cd*C`) is drawn with ReverseSubtract (`Cd*C - Cs`).

`PS2X_NO_DUAL_SOURCE=1` (files/env.txt) forces the single-source path on a GPU that has dual-source, to compare the two
on the Adreno. To check on a Mali phone: the game starts, the two log lines, and translucent surfaces (sky, water,
particles, HUD fades, shadows) as on the Adreno.

### Clipping without clip distances (Arm Mali, 2026-12-03, #28)

The next refusal on Mali (Mali-G720 MC7, Poco X7 Pro, 0.3.3: "not usable: needs a required feature, lacking: clip
distance"): no `shaderClipDistance`. The native world / lit draws pass the PS2 clip test's near and far planes as
`SV_ClipDistance0` (`gs_draw.hlsl`), which needs that feature in the vertex shader and in any pixel shader that reads it.

- `usable()` no longer asks for it; the device enables it only when present (`[rhi] Vulkan: clip distances present /
  absent`) and `rhi::Device::clipDistance()` tells the GS renderer (`[gs-hw] clip path: ...`).
- Without it the renderer takes the `NO_CLIP_DISTANCE=1` vertex shaders (4 more, Vulkan only: draw, point, world, lit):
  the planes go out as the `clipv` varying and `ps_main` discards a pixel behind either. The pixel shaders read
  `PSIn` (VSOut without the clip distances and the point size), so none of them needs the feature.
- The default vertex shaders still clip in hardware and write `clipv = 1`: the discard never fires there (the
  reference path; one more varying).
- Without z clipping (depth clamp is on for these draws) a triangle crossing the near plane is clipped per pixel
  instead of per primitive: the same pixels, and the x / y clip volume still removes points behind the eye.

`PS2X_NO_CLIP_DISTANCE=1` (files/env.txt) forces the pixel-shader path on a GPU that has clip distances (the Adreno),
to compare the two.

## The window's surface

Android destroys the activity's native window while it is in the background. The platform layer watches the window
itself (`SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER`, `watchNativeWindow` in `platform_sdl3.cpp`): SDL's app events alone
were not enough (2026-11-17, SDL 3.4.18 on the Honor: after Home and back, no `SDL_EVENT_DID_ENTER_FOREGROUND` reached
the loop and the picture stayed black). Gone -> `platform::inBackground()`; back after being gone, or another one ->
`platform::surfaceGeneration()` goes up. The presenter's `beginFrame` then calls `rhi::Device::recreateSurface()`, and
the Vulkan backend drops the swapchain and the surface and makes them again (the swapchain at the next frame's first
use, as after a resize). `VK_ERROR_SURFACE_LOST_KHR` from acquire / present is not reported as a lost device.

**Rotation**: the window is landscape (`SDL_HINT_ORIENTATIONS`: SDL sets the activity's orientation from the window, over
the manifest) and full screen. The panel is portrait, so the surface's `currentTransform` is a rotation while the
swapchain is identity: every acquire / present returns `VK_SUBOPTIMAL_KHR`. That alone no longer makes the swapchain
again (it did, every frame: 627 swapchains in 10 s); the compositor turns the picture. Pre-rotated rendering is on the
work list. Which way up the game may turn is the shared app's setting (Display > Orientation).

**Bars and insets** (issue #1: Retroid Pocket 6, Android 13, 3-button navigation: a permanent black bar at the bottom
after the bar hid; gone with gesture navigation). SDL hides the bars only with the legacy `SYSTEM_UI_FLAG_*` flags and
`FLAG_FULLSCREEN` (`SDLActivity.COMMAND_CHANGE_WINDOW_STYLE`, asynchronous, and re-applied 2 s after a change), while the
window stayed `decorFitsSystemWindows` (true): the content area keeps the 3-button bar's height when the legacy hide
does not take or only half takes on that ROM. (Inferred from the code, not reproduced; gesture navigation has no bar to
reserve.) The shared activity makes the window edge to edge
and hides the bars with `WindowInsetsController`.

Checked 2026-11-17 on the Honor (cover screen, 2420x1080): 60 fps, the test picture letterboxed 4:3, Dear ImGui on top
with touch, Home and back: surface generation 1, the picture back.

## Notes on Liberty City Stories

[LCS.md](LCS.md) is its own guide.

### LCS renderer (games/stories/lcs/lcs_render.cpp)

LCS draws through VCS's native renderer pieces where they apply (`lcs::render::install`, from `applyLcs`;
`LCS_RENDER=0` = none of it):
- **VU1 microcode**: every VCS VU1 upload is byte-identical in LCS's ELF except the skinning routine (VCS 0x3ABAA0 ->
  LCS 0x153110, VU 0x2D28-0x3528). So the world HLE (`vcs_hle_world.cpp`) drew LCS's prelit world natively from the
  start; the lit models (skinned, rigid, the env pass) now too: `vcs::hleworld::setOtherGameCode` (an `[lcs]` seam)
  accepts LCS's images of the reproduced routines. `PS2X_HLE_VERIFY=1`: 4.8M packets bit-exact; skinned packets under
  6 vertices stay on the VU1 (LCS's skinning writes 6 back). `LCS_HLE_LIT=0`: lit models on the VU1.
  `games/stories/lcs/data/vu1_uploads.txt`: LCS's uploads, so `recompile.py --game lcs` compiles the VU1 code (`<dir>/vu1`).
- **Textures**: LCS sends each texture before its draw into one VRAM area, level 0 in another format, mips and CLUT
  into the same pages; with page-level keys every draw decoded its texture again (~1,100 a frame). Block-level content
  keys (`gsHwSetBlockContentKeys`, runtime; `PS2X_HW_BLOCK_KEYS=0` off).
- **The flip's CSR read** (0x2D9678, VCS 0x370714) without the render-worker fence (`LCS_CSR_FENCE=1` = fence).
- Mac (M5 Pro, 1x, machine loaded by other builds): opening cutscene 10-17 -> 60 fps, gameplay ~20-30 -> 60 (cap);
  in gameplay game thread ~5 ms, GS stage 7-16 ms a frame (by load). Not measured on a phone yet.

**LCS's saves** (2026-11-18, desktop): LCS keeps GTA III's PS2 save code (CMemoryCard and the frontend's memory card
screens), not VCS's save menu, so `vcs_save_anywhere.cpp` does not apply; `games/stories/lcs/lcs_save.cpp` does the same things
with LCS's own functions, each address commented with its evidence: **Save game here** raises the frontend's save-menu
flag as the safehouse's ACTIVATE_SAVE_MENU does (the game's own Save screen, 8 slots, its questions), **quick save**
(F9, slot 8) chains the frontend's scan / saving flag / SaveSlot calls inside one scePadRead call, **quick load** (F10,
slot 8) makes the frontend's Load Game check and sets the load request the main loop acts on, and `VCS_LOAD_SLOT`
picks the boot's slot as on VCS. Slot files are `"<slot>: <last mission passed>"` (e.g. `1: In the beginning...`) in
`mc0/BASLUS-21423GTA30001`; the card layer's backups cover LCS too. Control channel `lcssave here | quick | load |
state | slots`; `LCS_SAVE=0` turns it off. LCS's load restores only the 541 globals MAIN.SCM lists and restarts every script; the main
script takes the loaded-game path only when global 6 is 1, which the save points' subroutine (SCM 0x177A3) sets with the
spawn (globals 7..9) before its ACTIVATE_SAVE_MENU, so SaveSlot's hook sets them before a quick save / Save game here
(without it a free-roam save loaded as a new game: the opening mission again, the money kept). The trainer menu's Save page uses it too.


### The trainer in LCS

The trainer menu (F5 / Back + RB, games/stories/docs/TRAINER.md) works in LCS too: `games/stories/lcs/lcs_trainer.{h,cpp}` is LCS's side
(its script commands, addresses and lists, each with its evidence), `games/stories/common/trainer_select.h` lets the menu
(`games/stories/src/ui/trainer_menu.cpp`, three `[lcs]` seams: which trainer, rows the game lacks, the title) call the game's
trainer. The actions run as short scripts on LCS's own script VM, as in VCS, but LCS's VM is laid out differently (GTA
III's command numbers, CRunningScript IP at +0x18, locals at +0x60, a local variable byte 0x0C + n, a player index
apart from the player's char handle), so `lcs_trainer.cpp` has its own StartNewScript; it runs before each
`CTheScripts::Process` (0x10A288), which is also where the rig's game-thread jobs (`poke`, `dump`, `pause`) and
`vcs::rig::gameFrames()` now run in LCS. The control channel's `trainer ...` command has the same verbs.

In LCS: Player (god mode, heal, never wanted, wanted level, money, sprint, police / everyone ignore), Weapons (34
weapons, three loadouts, unlimited ammo, no reload, fast reload, remove), Vehicles (every car, bike, boat and
aircraft but the train, ferry, airliner and RC toys; get in, invincible, repair, flip, boost, paint), Teleport
(24 districts of the three islands, save / return), World (time, freeze, weather, game speed), Camera and Missions
(below). Hidden: the save page's "put me back after loading". Save game is LCS's saves (`lcs_save.h` through
`game::saves` in trainer_select.h): save here, quick save and quick load of slot 8. The teleport spots lie in the
game's own zone boxes (CTheZones, read in a run) at a measured street height, and are reached without `LOAD_SCENE` (a
synchronous stream load hung the game thread once before the freeze fix): the player waits for the area's collision,
then lands. Checked in hidden runs through the control channel (`trainer ...`, memory read back, the game naming each
district on arrival).

- Wanted level: CWanted sits inside the player ped at +0x7F0 (level +0x20); CWanted::SetWantedLevel clamps to
  MaximumWantedLevel (0x3D829C, 4 early in the story), so "set wanted" raises that limit when asked for more (the
  notice says so). During the opening mission the mission's script clears the level every frame: it shows in free
  roam. The saves refuse with stars ("Lose your wanted level first"), as VCS's.
- Camera page: the free camera (`lcs_freecam.{h,cpp}`) replaces CCam::ProcessSpecialHeightRoutines (0x287020, right
  after the active CCam's update in CCamera::Process) and writes LCS's CCam Source / Front / Up / FOV (+0x1D0 / +0x1C0
  / +0x1F0 / +0xE8); `vcs::freecam::flying()` / `pose()` answer from it on LCS (`[lcs]` seam in vcs_freecam.cpp), so
  the input code and the menu are VCS's. "Teleport player here" puts him on the ground below it. Hide HUD skips
  CHud::Draw (lcs_hud.cpp). `LCS_FREECAM=0` leaves the camera unhooked.
- Missions: the list comes from the disc's `DATA/MAIN.SCM` (main.cpp `[lcs]` seam): its mission table (118 missions)
  and each mission's SCRIPT_NAME; a story mission's title is in the main text under that name (VIC1 "Home Sweet
  Home"). Side jobs: Taxi, Paramedic, Vigilante, Firefighter, Pizza Boy, Noodle Punk, started in their vehicle (one is
  spawned). Launched with LOAD_AND_LAUNCH_MISSION_INTERNAL as the game's markers do (Slacker checked in a run).

Later (not built): the app keeps one library per game (`files/game/<id>/`) and a game choice in the launcher instead
of one library at a time; Saves / Mods per game; the public runtime APK then needs nothing per game.

## The minimap's shake (issue 37, both games, all platforms)

**Measured in both games in the iOS Simulator (2026-12-20), not yet on a phone**: the same slow turn with the fix off and on,
the picture fitted against the first frame. The map's wobble went from 0.67 to 0.24 px (Vice City, worst 1.66 to 0.57) and
0.16 to 0.01 px (Liberty City); no seams. Liberty City shows a faint 1-pixel line at the map's top edge.

Both games turn and scale the map tiles' corners as floats, then cut each to a whole PS2 pixel for Im2D (VCS `FUN_003e0720`,
LCS `FUN_003215d8`), while the texture coordinates stay the uncut corners'. Each corner steps on its own, so the streets
shake by up to a pixel of 640x448 as the map turns or zooms. (VCS rounds to 1/16 pixel first, in `FUN_001171a8`; the cut
then throws that away.) `games/stories/common/radar_subpixel.cpp` / `.h`: for the radar's tile draws only (by return address), the
corners' sixteenths are kept and go into the packet's XYZ2 in place of the game's writer (VCS `FUN_002fb690`, LCS
`FUN_002b1390`). The game's vertices get the corners rounded down, which the HUD's anchoring still finds. Any other draw, or
one that doesn't match, goes to the game's writer. The hook goes in before `vcs_rsl_world.cpp`'s, which captures around it.

- **`VCS_RADAR_SUBPIXEL=0`** = as on the PS2 (on the phone in `files/env.txt`). `VCS_RADAR_LOG=<n>` logs n tiles.
- The HUD layer still moves the tiles' outer edges to whole PS2 pixels, with the texture coordinates worked out again there
  (`snapToPixels`): the streets move smoothly, a tile's border may repeat its last texel for under a pixel (the radar draws
  with the texture clamped).
- LCS clips its tiles to the radar's box instead of scissoring: the map's outer edge may lie one PS2 pixel further right or
  lower than before. The ring should cover it: look at the top and right of the ring.
- The blips and the ring are sprites on their own path and still step by whole pixels.
- The pause map is untouched.
- Check: `games/stories/tools/radar_subpixel_check.cpp` (the header says how; with your own generated code it compares with the games'
  recompiled functions): the same packets for whole-pixel corners, at most 1/16 pixel off otherwise (1 before).

To prove it on a phone: `VCS_RADAR_SUBPIXEL=0` and `VCS_RADAR_LOG=100000` in `files/env.txt`, play, turn slowly, read the
`[radar]` lines (smooth floats, stepping integers); then without the first switch, compare the picture.

## Mods

A first mod loader (`games/stories/vcs/vcs_mods.{h,cpp}`, `games/stories/vcs/vcs_modconv.{h,cpp}`, `ModFormats.java`) for PC mods of GTA III, Vice City and San Andreas, into the **existing** vehicle and weapon slots:
- **tuning**: `handling.cfg` and `weapon.dat` lines, converted to VCS's units and written into the game's tables;
- **models with their textures**: a mod's `.dff` + `.txd` is converted on the phone at game start into VCS's PS2
  formats and streamed in place of the slot's stock model. Weapons and cars both work (checked on the phone: VC's
  Cosmo Dragoon python in the Equalizer slot, GTA III's Ferrari F50 in the Stinger slot, both drawn textured in game).
Not used yet: collision and a mod's own wheel model (the slot's stays, sized to the mod's wheel). On LCS also: the
mod's light / seat / exhaust dummies, its hinges and its `carcols.dat` colours (below, "What converts").

**The mod manager (both launchers, both games, 2026-11-18).** The desktop launcher's *Mods* sheet (title bar;
`launcher/screens/sheets.cpp` modsSheet, all logic in `games/stories/tools/mods.py`) and the Android launcher's Mods category
(`ModStore.java` + `ModFormats.java`) do the same things on the same storage, per game (the shown game's data folder):
- **Import**: a `.zip`, a `.vcm`, loose files (Android: several picked together; desktop: a file or a folder) -
  `handling.cfg` / `weapon.dat` lines, readmes, a `.dff` with its `.txd`, a `.gxt` (`replace disc=TEXT/<NAME>.GXT`).
  `.rar` / `.7z` are refused with a hint (unpack, import the folder or zip it).
- **Installed**: each mod, On / Off, Remove, and per line or model: what it changes in the player's words (a
  `handling.cfg` / `weapon.dat` line changes how it **drives / fires**, a `.dff` + `.txd` how it **looks**), the slot it goes
  into, **how the slot was found** (*matched by name*, *alias*, *nearest equivalent (class)*, *picked by you*), its state
  from the game's `applied.txt` (applied / skipped and why / applies at the next start), and its values with the stock
  ones the game reported (`(was X)` lines; kept in `mods/stock.json`).
- **Slot picker** (*Change slot*): the shown game's own vehicles / weapons by name (LCS's from LCS, VCS's from VCS).
- **What is modified**: every slot changed, by which mods; **conflicts** (two enabled mods' entries on the same slot and
  kind - a car's handling and its model are different slots) say which wins (the later in load order, value by value)
  and let the player pick one: the others' entries on that slot are *set aside* (`"off": true`, left out of
  `active.txt`).
- **Import or keep where it is** (both launchers, asked each time a mod is added, like the disc image):
  - *Import (the app keeps a copy; you can delete the original)*: `mods/<id>/source/` holds ONE copy of every picked
    file (size and SHA-256 in the manifest). The game reads models and texts straight from there - a loose file, or
    the entry of a `.zip` (stored / deflated) or `.vcm` (`<id>/source/pack.zip!Box%20Pack/kuruma.dff`). `files/` only
    holds what it can't reach there (a `.vcm` inside a zip). Imports from before this kept a second copy in `files/`:
    the manager moves them over once (each `files/` file whose bytes are a source's file or entry gets
    `"from": {"source", "entry"}`, active.txt is rewritten, then the duplicate is deleted; the bytes are the same, so the
    converted-model cache stays valid).
  - *Keep where it is (the app only reads it; don't move or delete it)*: manifest `"storage": "in_place"`; nothing is
    copied, the app keeps the manifest and `converted/` only. Each source records where it is: Android `"uri"` (a
    persisted read permission, `takePersistableUriPermission`, released on Remove / switch), desktop `"path"`.
    Android (only mods added with 0.3.4 or older): `mods/places.txt` has (`<id>/<n> <uri>`), active.txt names `place:<id>/<n>`;
    `GamePart` opens each document at the game's start (as it does the disc) and passes `VCS_MODS_PLACES=<id>/<n>=<fd>
    ...`; the loader reads `/proc/self/fd/<fd>`. Desktop: the absolute path (`%XX` escapes) in active.txt.
  - *Original missing*: each in-place mod's active.txt block starts with `needs file=<path>` lines; one that can't be
    opened makes the game skip the whole mod (`<id>: skipped: original missing (...)` in applied.txt, never a crash).
    The menus show *original missing* (Android: permission gone or the document can't be queried; desktop: the file
    isn't there) or *original changed* (another size / hash) and offer *Find it again* (pick the same file - matched by
    SHA-256 - where it is now) and *Import a copy instead*. A different file is refused ("add it as a new mod").
  - *Switching*: an imported mod can be pointed at its original again (*Use the original instead…*: pick it; the copy is
    deleted after active.txt is rewritten), an in-place one imported (*Import a copy*: read, hash-checked, copied).
  - *Cache*: `converted/<game>-<id>.src` next to `.key` holds the sources' stamps (size, modification time, entry
    name) and the key; when they and the key's game / converter / stock lines still match, the converted model is
    taken without reading the `.dff` / `.txd` at all - a kept zip is not opened at a start that changes nothing
    (`cached (...; sources unchanged, not read)`). A missing source is never served from the cache.
  - Code: `games/stories/vcs/vcs_modfiles.{h,cpp}` (paths, zip / .vcm entries, stamps; zlib's inflate through
    `platform::inflate`).

**The slot tables are one file**, `games/stories/tools/modslots/mod_slots.txt` (plain text: `<game> vehicle|weapon <id> [<model id>] |
<model name> | <label> | <class> | <aliases> | <similar>`), read by `games/stories/tools/mods.py` and by `ModFormats.loadSlots()` (the
APK's `assets/mod_slots.txt`, `tools/games/stories.json` "assets" puts it there). Names are compared
lower-case without punctuation. Aliases: the same vehicle / weapon under GTA III / VC / SA names or the game's own text
key (LCS `LANDSTK`); *similar*: a vehicle / weapon the game lacks, into the nearest of the same class (SA `sultan` ->
VCS Sentinel XS / LCS Kuruma, `desert_eagle` -> Equalizer / .357). LCS's table was read from the game in a run
(model infos `*0x3D8720`, +0x10 type 6, +0x2E key; weapon info `*0x3D9B48` + 4, 0x70 per type, +0x60 model): vehicles
130-216, weapon types 1-36 with their models (pistol 17 / 274, .357 18 / 275, shotgun 19 / 277).
`games/stories/tools/android_mods_check.py` runs ModFormats on the PC against the same file (both games).

`games/stories/tools/mods.py --game lcs|vcs list|import [--in-place]|relocate [--copy]|store copy|in_place|enable|disable|remove|retarget|prefer|slots|loader|status [--json]`
(`--data DIR` for another folder; with `VCS_PROGRESS=json` its answer is an `@vcs {"result": ...}` event, which is how the
launcher reads it). Manifests are shared: `loader: 2` adds `game`, per entry `match` and `off`, and `sources` / `files`.

**The launcher's Mods category.** *Import a mod…* (the system file picker, `ACTION_OPEN_DOCUMENT`) takes a `.zip`, a
VC Mod Manager `.vcm` (also inside a zip), or a loose `handling.cfg` / `weapon.dat` / readme. `.rar` / `.7z` are
refused with a hint (unpack on a PC, zip the files). The importer scans every text file for lines in one of the three
`handling.cfg` dialects (told apart by column count: GTA III 31 values, VC 32, SA 34-35; the transmission letters must
sit in columns 15 / 16) and for `weapon.dat` lines (a fire-type word in column 2). It matches the line's name to a VCS
slot of the shown game (`games/stories/tools/modslots/mod_slots.txt`, above): model names, plus aliases like `police` -> `policem`
(207), `colt45` -> Pistol (19), `python` -> Equalizer (20), and nearest equivalents. When nothing matches (the Audi .vcm's `SABRETUR`, SA's `CADRONA`), the player picks a vehicle or weapon. A mod with
no usable line is refused, and the dialog lists what it holds and why it is unused. Each imported mod gets a row
(`Mod N`: name, On / Off, its slots). Its dialog offers Turn on / off, the slot for each line, Details (the values
used, the columns not used, the notes, and what the game did with it at its last start), and Remove (deletes the
app's copy only). *Mod loader* Off removes `active.txt`, which gives the stock game. *At the last start* shows the
game's `applied.txt`.

**Storage.** `files/userdata/mods/<id>/manifest.json` (name, source file, imported time, enabled, and per line: kind,
dialect, the original line, target slot, the values used, the columns skipped; plus notes; `storage`, `sources` with
`uri` / `path`, `files` with `from`). An imported mod's picked files are kept in `<id>/source/`; a mod kept where it is
has no copy (above). `mods/active.txt` is regenerated on every change: the enabled mods' lines in import order, in PC
units (format in `vcs_mods.h`). The game writes `mods/applied.txt` and logs `[mods]` lines. Mods are third-party files:
they never go into the repository, and `games/stories/tools/android_mods_check.py` tests the importer on lines made up for the test
(pass mod files as arguments to see what an import would find).

**Runtime.** `FUN_00324A50` relocates a loaded GTAG image. Once GAME.DTZ's image is relocated (recognised by its 7941
model infos at +0x38), `vcs_mods.cpp` reads `active.txt`, converts each value and writes it into the tables in guest
RAM. The first write to each word keeps the original in host memory (`vcs::mods::revert`). The tables come from the
image header: +0x3C model-info pointers (vehicle model info +0x38 = its handling record), +0x7C the streaming object
(+200 the streaming info array), +0xC0 a pair of pointers to the two weapon tables. Each is validated first: the record
is a vehicle's, with a drive letter and 1-5 gears; the weapon table is one whose pistol record holds the stock values.
Values outside a sane range are clamped and the clamp is logged. The GTAG image is loaded fresh every start, so a mod
turned off is simply not applied the next time.

**The handling field map** (offsets in the 0xE0-byte record; all 111 vehicle records were measured from the user's
GAME.DTZ):

| Off | Field | Conversion from handling.cfg | Evidence |
|---|---|---|---|
| +0x00..+0x47 | gear table, 6 x {max velocity, shift up, shift down} | rebuilt with VC's `InitGearRatios` (base = max / 2 / gears, step = (max - base) / gears; shift up = prev + diff x 0.6667, next shift down = prev + diff x 0.42) | reproduces all 111 stock tables from +0x50 / +0x58 / +0x5E to 2e-7 |
| +0x48 | engine acceleration | cfg / 2500 / 4 (4WD) or / 2 | x 2500 every stock value is a round number; with / 4 for 4WD the medians match (4WD 9.6, RWD 10, FWD 7.2); re3's formula |
| +0x50 / +0x54 | max velocity / cruise velocity (= max / 1.2) | **approximate**: both scaled by new cfg speed / the slot's cfg speed | max / cruise = 1.2 and cfg / 180 - cruise = 0.01 x an integer in all 111 records (VC's drag loop); the loop's drag input is not in the record, so it can't be recomputed |
| +0x58 | reverse velocity | kept (-0.2 in all) | |
| +0x5C / +0x5D / +0x5E | drive (F / R / 4), engine (P / D / E), gears | as is (gears 1-5) | ASCII letters in every record |
| +0x60 | brake deceleration | cfg / 2500 | x 2500 gives round cfg numbers (9.1, 8.0, 13.1...); read through the vehicle's handling pointer (vehicle +0x160) at 0x339EA4 |
| +0x64 / +0x68 | brake bias, steering lock (degrees) | as is | 0.44-0.6; 27-40 degrees; +0x68 read at 0x33A5A0 |
| +0x6C / +0x70 | traction loss, traction bias | as is | VC's field order after the steering lock; internals: +0x6C is what a skidding wheel loses |
| +0x74 / +0x78 | suspension force, damping | as is | read at 0x339434 / 0x339BA0 |
| +0x7C..+0x88 | suspension upper, lower, bias, anti-dive (VC only) | as is | VC order, values like VC's |
| +0x8C / +0x90 | seat offset, value ($, int) | as is | |
| +0xA0..+0xA8 | centre of mass | as is | |
| +0xB0 / +0xB4 | percent submerged (int) / buoyancy | buoyancy = 100 / submerged x 0.008 x mass | the formula reproduces all 111 records |
| +0xB8 | max speed in cfg units | as is | 180, 200, 160... in km/h-like cfg units |
| +0xBC / +0xC0 | mass / turn mass | turn mass: SA's column; GTA III / VC: (dimx^2 + dimy^2) x mass / 12 (VC); a new mass alone scales it | ADMIRAL 4056.4 and POLICEM 4351.7 come out of round dimensions (2.1 x 5.4, 2.2 x 5.0); internals: mass is read as such |
| +0xC4 | traction multiplier | as is | read at 0x33A380 and multiplied by 0.004 x 0.25: reVC's `0.004 * fTractionMultiplier / 4` |
| not written | +0x94 lights, +0x98 collision damage, +0xC8, +0xCC / +0xD0 flags, ABS | | units or bit meanings not confirmed |

Per mod the details list the columns not used (ABS, collision damage, flags, lights; SA's drag, inertia, high-speed
damping, anim group). Bikes, boats and aircraft have the same base record (their extra records were not looked at);
a car's line on a boat slot is allowed but makes little sense.

**Weapons.** Two tables of 40 x 0x70 bytes (GTAG +0x3D7530 / +0x3EE410, pointed to from header +0xC0); they differ
in a few values (unarmed range 30 / 10, some fire offsets), so both are written. Per record: +4 fire type, +8 range,
+0xC firing rate, +0x10 reload, +0x14 clip, +0x18 damage (ints from +0xC), +0x1C speed, +0x20 radius, +0x24
lifespan, +0x28 spread: `weapon.dat` columns C-K (the pistol record holds VC's range 30, clip 17, damage 25). Fire
type, offsets, animation timings, models, slot and flags are kept (they drive animations, sounds and the HUD). A float
field the weapon doesn't use (-1 in stock) is left alone.

**Save safety.** The loader only changes values in the GTAG tables, in RAM, after GAME.DTZ is loaded. It creates no
model id, weapon type or streaming index, and writes nothing to the disc, the memory card or GAME.DTZ. Handling and
weapon tables are not part of a save: the GTAG image is 6.5 MB of static game data and a slot file is 98,304 bytes of
game state. A save holds stock model ids and weapon types only (the slots exist with or without mods), so loading
it with mods off, or after a mod is removed, gives the stock car or weapon. Vehicles already spawned keep a pointer
to their handling record. Mass and turn mass are copied at creation (VC behaviour), so they show on new spawns.
Colours are not touched, so a garaged car's stored colour indices stay valid. A converted model only replaces the
bytes a stock entry streams; the slot's id, model info, collision and handling record stay, so a save that stores the
car or weapon loads the stock one when the mod is off.

**Models and textures.** VCS streams models (`ldm`, MDL) and texture lists (`xet`, XTX) from `GTA3PS2.IMG` through
the streaming info array: index = model id for models, **7534** + the model info's texture slot (+0x1E) for its texture
list (checked on the disc: ADMIRAL 0xA7 -> 7701, the pistol 0x125 -> 7827; MOD_LOADER_RESEARCH.md said 7539).
- *Serving.* An entry is repointed (+0x10 sector, +0x14 count) past the end of the disc, into a range a disc wrapper
  (`ModDisc` in vcs_mods.cpp, installed with `ps2_disc::setImage`) serves from host memory; every other read goes to
  the player's disc. The game reads the IMG through its own file layer (FUN_00220EC8, handle table 0x5058A8), which
  clamps a seek to the file's size: without more, a redirected entry hung the game when requested. So the IMG's size
  is raised in the disc index (0x5038A8) and in an open handle to cover the served range. Proven with stock data first
  (`stream index=347 copy=346`: the pistol's model and textures served from host memory in the Equalizer slot, loaded
  and held in game), then with converted models.
- *The converter* (`vcs_modconv.cpp`, plain C++; `games/stories/tools/modconv_check.cpp` runs it on the PC on the player's own
  stock entries and a mod's files and reads the result back) reads a RenderWare `.dff` (GTA III / VC / SA clumps: frame
  list with names, geometry with UVs / normals / materials / texture names; chunks that run past their parent, as in
  truncated mod files, are read as far as they go) and a `.txd` (D3D8 / D3D9: PAL4 / PAL8, 8888 / 888, 565 / 1555 /
  4444, DXT1 / 3 / 5). It is built around the slot's stock entry (the "donor", read from the player's disc at start):
  - *MDL.* A relocatable chunk {ident `ldm\0`, shrink 0, file size, data size, relocation table, count, global table,
    numFuncs}: every pointer is a chunk offset listed in the relocation table; the global table (right after the
    data, numFuncs entries) points at the render-callback field of each element (+0x24), which the game's loader
    fills in - a car has one per element, and keeping only one crashed the game on a JALR to 0x1. Weapon chunks
    (numFuncs 1): element pointer array, materials, element (0x30: node, link into the node's object list, geometry,
    model id at +40), node (0xB0, the donor's), geometry. Strings (texture names) after the relocation table.
  - *Geometry* (RslGeometry 0x20 + sPs2Geometry 0x40 + 0x30 per mesh + DMA): one mesh and one DMA packet (`ret`
    tag) per material. Each packet is VIF batches of at most 70 vertices, overlapping by 2, exactly as the stock
    ones: UNPACK V4-32 of {0, 0, n, 0x8000|n} to VU address 0; STMASK 0x40404040 / STROW 0 and UNPACK V3-16 of
    positions to 1; STMASK 0x50505050 / STROW (0, 0, 0xFF, 0) and UNPACK V2-8 unsigned UVs to 0x8D; UNPACK V3-8 normals
    to 0x47; MSCAL 6; padded to 16 bytes. Positions: int16 / 32767.5 x scale + centre, the scale a power of two per
    axis (as stock); UVs: uint8 / 127.5 x the mesh's uvScale, shifted by whole tiles; normals int8 / 128. Triangle
    strips (greedy, the start triangle tried in three rotations) joined by degenerate triangles, each strip starting
    on an even index so the winding holds; batches start on even indices too. Bounds: sphere, quantised box.
  - *Cars* keep the **whole stock chunk** (nodes with VC's names - chassis_dummy, door_lf_dummy, bump_front_dummy...,
    wheel_*_dummy -, the per-part elements with flag 4 = intact / 0 = damaged, the vehicle data {element group,
    extras, 30 primary / 25 secondary paint materials}) and append new geometries: each element gets the PC part of
    its name (`<part>_hi_ok` / `_hi_dam`, `chassis_hi` plus unnamed body panels, `chassis_vlo`), moved into the
    part node's space; parts the mod lacks get an empty geometry. Wheels are not in the car chunk (the slot's wheels
    stay, which also covers mods made for a PC wheel pack). Paint: materials coloured 60,255,0 / 255,0,175 (VC's
    convention) become the primary / secondary lists, with the stock paint's environment map.
  - *XTX.* The donor's textures (HUD icon...) are kept; the model's are box-filtered to powers of two (weapons <= 128,
    cars <= 64 px), median-cut to 256 colours, written PSMT8 with a CSM1 CLUT (index bits 3 / 4 swapped), alpha 0..0x80;
    raster {0, 0x250000 | width, data, flags = log2 w | log2 h << 6 | 8 << 12 | 1 << 20}.
  - *Budgets.* Quadric edge-collapse decimation (half-edge collapses, borders and UV seams kept) to 1500 triangles
    for a weapon, 3000 for a car (shared between the parts in proportion), the low-detail body 300-400. Sizes seen:
    the python 29.7 KB model + 19.8 KB textures (stock 8 + 4 KB), the F50 179 KB + 24 KB (stock 51 + 10 KB; the
    stock car's own geometry stays in the chunk unused). Both loaded and drew fine; no size limit was hit.
- *In the launcher* a mod's `.dff` / `.txd` become a "model" entry (a car when the model's frames say `chassis` or the
  name is a vehicle's, else a weapon), stored in `mods/<id>/files/`; `model id=<n> dff= txd=` in `active.txt`.
- *The converted-model cache* (both games, every platform): a model is converted at the first start that uses it and
  kept next to the mod, then read back on later starts (`[mods] ... model <n>: cached (...)` in the log and
  `applied.txt`; `converted (saved to ...)` when it was converted). Layout, in the data folder the runtime uses (its
  `mods/`, whatever the app's folder is named):
  `mods/<mod folder>/converted/<game>-<model id>.mdl` (the model chunk served for the slot), `.xet` (its texture list),
  `.txt` (the converter's report), `.key` (what the output depends on, text: `game`, `model`, `converter`
  (modconv::kVersion), `tris`, `tex`, `scale`, then `dff`, `txd`, `stock model`, `stock textures` each as an FNV-1a 64
  hash and a size). `<mod folder>` is the first path component of the `dff=` path; `<game>` is `vcs` or `lcs`. Any
  difference in the key (another source file, slot, budget, converter version or disc) converts again and rewrites
  the four files; the `.key` is written last, so a half-written cache is never used. The cache is enough to run the
  model only together with the `model` line and the `.dff` / `.txd` (the key hashes them): a mod manager can show the
  folder and its size and delete it (one conversion more on the next start), not replace the source files with it.
  `VCS_MODS_CACHE=0` converts again on every start. (Before this, the conversion ran at each start: 25 ms for the
  python on the phone.)
- *Device tests* (not for players): `test give=<weapon type>` / `test spawn=<vehicle model>` lines in `active.txt`
  hand the weapon / spawn the car once free play starts (no script camera for 3 s), logging `[mods] free play:
  testing`, and the served entry's load state is logged.

**Whole disc files** (`replace disc=TEXT/ENGLISH.GXT file=<mod>/ENGLISH.GXT`, both games): the game's own disc index
(VCS 0x5038A8, LCS 0x62AA70) gets the file's LSN and size repointed into ModDisc's host-memory range, so the next
open of that name reads the mod's bytes, any size. `games/stories/tools/gxt_edit.py` makes a text mod from the player's own GXT.
Checked on LCS; on VCS it is applied at GAME.DTZ's relocation, so only files opened after that (not checked in a run).

**Liberty City Stories.** The same loader runs on LCS from LCS's own data folder (`files/userdata-lcs/mods`, the
launcher's Mods screen's with LCS chosen): every directive works there. `handling` uses LCS's own 0xF0-byte record
(reached through a handling id in the model info; `maxspeed` is the new top speed, LCS keeps no cfg speed; `drag`,
`inertia`, `collision` are LCS-only fields), and `model` converts into LCS's chunk dialect (`Options::lcs`: 8-byte
rasters, 0x54-byte textures, texels at +0x40, node names at +0xA4, 25 + 25 paint materials). LCS's addresses, the
field map and the checks: games/stories/docs/LCS.md "Mods".

**Sounds and your own music (LCS only, 2026-11-18; games/stories/docs/LCS.md "Sound mods").** Both are done in LCS's native sound
driver, so they work the same on Android (not heard on a phone yet):
- `sound id=<n> file=<audio file>` (also `bank=<b> index=<i>`, or `name=<prefix of the sound's name on the disc>`,
  optional `gain=<percent>`): an effect sound - a gunshot, a horn, an engine - replaced by a `.wav` (or `.mp3`, `.ogg`,
  `.flac`). It plays at the original sound's own rate and must fit its slot: a longer file is cut to the original's
  length, a shorter one simply ends sooner; a looping sound (engines, sirens) loops. Speech can't be replaced.
  The pistol is ids 99 + 100, the shotgun 275 + 276 (`games/stories/tools/mods.py sounds <iso>` lists them all). The desktop's
  `games/stories/tools/mods.py sound FILE --id N` makes such a mod; the phone's Mods page has no entry for it.
- **User tracks**: `.mp3`, `.ogg`, `.flac` or `.wav` files in the LCS data folder's `music` folder (Android
  `files/userdata-lcs/music`) play as a radio station, like Vice City's MP3 player but in a station's place: the setting
  Audio > User tracks picks which station (default LCFR, the talk station), every station, or Off. The station keeps its
  name on the wheel; its DJ and adverts go. News bulletins and mission music stay the game's. Nothing changes while the
  folder is empty. Android has no folder picker for it yet (the files have to be copied into the app's folder).

**What converts (2026-11-18; the manager's rules are shared: `games/stories/tools/mods.py` = `ModFormats.java`).**
- `handling.cfg`: each line in its own game's columns (gtamods.com wiki "Handling.cfg": GTA III 31 values, VC 32 with
  the anti-dive, SA 34 / 35 with turn mass, drag, engine inertia, high-speed damping, two hex flag words and the anim
  group). Passed on: every value with a place in the game - mass, turn mass (or the dimensions), drag, centre of mass,
  percent submerged, traction x 3, gears, max speed, acceleration, inertia, drive, engine, brakes, ABS, steering lock,
  suspension x 6, seat offset, collision damage, value, the light types and the flags. The flags travel as one word in
  VC's bit layout plus a mask (GTA III 16 bits, VC 27, SA its two words mapped bit by bit to the VC bit of the same
  meaning: IS_VAN, IS_LOW, REVERSE_BONNET, NO_DOORS, DBL_EXHAUST, HALOGEN_LIGHTS, NPC_ANTI_ROLL -> NONPLAYER_STABILISER,
  WHEEL_R_WIDE -> FAT_REARW, OFFROAD_ABILITY -> GOOD_INSAND ...; SA bits with no VC meaning - hydraulics, NOS, axles,
  LOW_RIDER - are reported). The game keeps the slot's vehicle-kind bits (bike, heli, plane, boat). Skipped and
  reported: GTA III / VC's z dimension, SA's high-speed damping and anim group. LCS writes them all (its record keeps
  VC's flag bits); VCS reports `collision`, `drag`, `inertia`, `abs`, the lights and the flags as not mapped (its
  record's places for them are not located).
- `weapon.dat`: GTA III (22 columns) and VC (26) lines: range, rate, reload, clip, damage, speed, radius, life span,
  spread and the fire offset (`firex/y/z`: where the shot and the muzzle flash leave the gun); SA's `$` gun lines: the
  damage range, clip, damage and muzzle flash offset of the std skill line (the poor / pro lines are noted, not used).
  Fire type, animations, models, slot and flags stay the slot's.
- `carcols.dat`: a car line becomes the slot's colour list when the mod brings its own `col` list (the numbers are
  indices into it): each colour goes to the nearest colour of the game's palette, up to 8 pairs (LCS; SA's `car4`
  lines use their first two colours). Without a `col` list the numbers mean the PC game's palette, which isn't here:
  reported as not applied.
- Car models: the body (`chassis_hi`, SA `chassis`), every part the slot has by name - doors, bonnet, boot, bumpers,
  wings, windscreen - with its damaged twin (GTA III / VC `<part>_hi_ok` / `_hi_dam`, SA `<part>_ok` / `_dam`), the far
  model (`chassis_vlo`), the paint (materials in 60,255,0 / 255,0,175 take the car's primary / secondary colour; SA's
  third / fourth colours take those too, its light markers are drawn white). The mod's dummies: the slot's door /
  wheel / bonnet / boot / bumper / windscreen nodes move to the mod's frames of the same name (doors swing on the mod's
  hinges, wheels sit and steer where the mod puts them; the converter does it for both games, checked on LCS); on LCS
  `headlights`, `taillights`, `ped_frontseat`,
  `ped_backseat` and `exhaust` go into the model info, and the wheel's size becomes the wheel scale. Not converted: the
  mod's own wheel geometry (the slot's wheel model is shared with other cars), extras (`extra1..6`), collision, prelit
  colours, SA's extra plugins. Parts the slot has and the mod lacks are left empty (a 2-door mod in a 4-door slot has
  no rear doors).
- Weapon models: drawn in the hand at the PC model's size (both are in metres), the HUD icon stays the slot's (it lives
  in the same texture list and is kept). Cutscenes use their own objects (`cscolt45`, `cs9mm` ... named in LCS's
  ANIM/CUTS.IMG scripts), not the weapon slots, so a converted gun is not seen in cutscenes.

**Not done / limits.** VCS: the colour list is in the model info (+0x161 count, +0x163 pairs of palette indices) but
its RGB palette is not located, so `colours` is LCS only (searched 2026-11-18 in a run: no table of 4-byte colours
with one alpha, 100+ entries and a taxi yellow at index 6 in 0x100000-0x2000000; the per-car pairs reach index 241).
VCS's vehicle model info (read in a run, all 111): +0x54 the class (0 car, 6 bike, 8 BMX), +0x58 / +0x5C the front /
rear wheel scale (SA's two, equal in every stock one: Admiral 0.7, Faggio 0.46, Linerunner 1.1, Rhino 1.5), +0x60 ..
+0xC0 SA's dummy positions 0x10 apart (headlights, tail lights, two secondary lights, front seat +0xA0, back seat
+0xB0, exhaust +0xC0): the converter's light / seat / exhaust positions and wheel size now apply on VCS too (the
"(was X)" values in applied.txt are those read). Not located on VCS: the shared wheel model id (no int16 with a few
wheel ids for the cars and -1 for the bikes in the first 0x200 bytes), so a mod's own wheel is LCS only. VCS's stock
car textures are 4-bit (16 colours, up to 128 x 128); converted ones (8-bit, 64 px) look mottled on some VCS cars
(a III taxi, an SA sedan; a VC sports car's paint-only body looks right), not yet explained.
Max speed is approximate on VCS. Values apply at the next start (no live toggling). Models: collision, prelit /
night colours and SA's extra plugins are not converted; a mod's own wheel is used on LCS only (elements on the car's
wheel nodes, games/stories/docs/LCS.md "Mods: real PC mods"); bikes convert (their forks / handlebars / wheels onto the bike's own
nodes), boats map `boat_hi` / `boat_vlo` (no boat mod tried); peds, flyable aircraft (LCS has none) and add-on (new)
slots are not done. On Android `.rar` / `.7z` are still refused (the desktop manager unpacks them with 7-Zip or
bsdtar), and ModFormats.java lacks the desktop's newer import rules (IDE lines, weapon-loader .xml, weapon packs,
readme slot hints, versions in folders: games/stories/tools/mods.py). The strips are about 2.1 vertices a triangle (stock ~1.8), so models are larger than stock. Add-on vehicles or
weapons are not possible without breaking save safety (internal research notes).
