# iOS and iPadOS (build from your own disc, on your own Mac)

Credit: this port is adapted from the sibling project gta-sa-ps2-recomp (same author, GPL-3.0): its `tools/ios.py`,
`src/ios/*`, `docs/IOS.md` and `docs/SIDELOAD.md`. Every file copied or adapted from it says so in its header. The
command line contract below keeps SA's shapes, so one launcher UI can drive both; only the event prefix differs
(`@vcs` here, `@sa` there).

Status (2026-12-03): **ONE app, both games: built, signed, installed on the iPad; the games' first run through the new app
is NOT yet verified** (the iPad was locked when the test was to start). `GTAStoriesRecompiled.app` is the runtime; each
game's code is a dylib built on the player's Mac and embedded + signed in the same bundle. `dlopen` of an embedded signed
dylib under this team's signing and entitlements was proved on the iPad with a probe app first (see "One app, two games");
what is verified and what is not is at the end.

## What it is, and why nothing is shareable

The goal: the player plugs an iPhone or iPad into their Mac, and the launcher builds the app from their own disc on
that Mac and installs it over the cable with Xcode's own tools (`xcodebuild`, `codesign`, `devicectl`). Their Apple ID
signs it.

iOS runs only code that is signed together with the app: no loading of a library made elsewhere (Android's game
library, docs/ANDROID.md, imported from a PC or built on the phone can't work), no JIT. A library **built on the player's
own Mac in the same build step as the app, put inside the bundle (`Frameworks/`) and signed with the same certificate**
is code signed together with the app, and `dlopen` of it works (proved on a device, below). So the code recompiled from
the player's disc is a **dylib inside the app**, and the app is signed with the player's certificate on their Mac. The app
is therefore personal, like `build/` on a desktop:

- **Never share the `.app`, never export an `.ipa`, never commit it, never upload it.** It contains code recompiled from
  the player's disc. `tools/ios.py` has no export, archive or `.ipa` command, on purpose. Someone else gets the game by
  building their own copy from their own disc.
- **No disc data inside it.** The app asks for the disc image and reads it in place (document picker + security-scoped
  bookmark); nothing from the disc is copied into the bundle or the repository.
- Nothing about the player is stored in the repository: team, certificate and device live in `build/ios/local.json`
  (gitignored with `build/`, this Mac only).

### Rule to add to AGENTS.md (hard rules, Legal)

`AGENTS.md` is untracked in this repository (`git ls-files AGENTS.md` is empty), so a worktree cannot change it. The
maintainer should paste this into the "Legal" list of its hard rules:

> 5. **iOS (personal build only).** The iOS app (`tools/ios.py`, `src/ios/`, `docs/IOS.md`) has the game code linked
>    into it and is built and signed on the player's own Mac. **Never share the iOS `.app`, never export an `.ipa`,
>    never archive it, never commit or upload it** (not the `build/ios/` tree, not a profile, certificate, team id or
>    device id either). `tools/ios.py` has no export command and must never get one. Never install to a device, boot a
>    simulator or run the app without the maintainer asking for it in that conversation (rule 10 also applies:
>    nothing runs on the development Mac).

(Renumber to taste; it is a sibling of the existing "never share an APK built with `generated/` present" rule.)

## What the player needs

- A Mac with Apple silicon and **full Xcode** (27.2 tested for compiling) with the iOS platform installed. Unlike the
  macOS build, the Command Line Tools alone are not enough: `codesign` identities, `xcodebuild`, `devicectl` and the iOS
  SDK come with Xcode. CMake 3.21+, Ninja, Python 3, git.
- An **Apple ID** signed in to Xcode (Settings > Accounts). A free Personal Team works with limits: the app and its
  profile **expire after 7 days** (build and install again; saves stay), 3 apps on a device, 10 new app ids a week, no
  increased-memory-limit or extended-virtual-addressing entitlement. A paid membership removes these.
- A physical **iPhone or iPad** with a 64-bit Apple chip and **iOS / iPadOS 16 or newer**, connected by cable,
  unlocked, trusted, with **Developer Mode** on (Settings > Privacy & Security > Developer Mode; it appears after the
  first attempt to install a development app).
- The player's disc image(s): Vice City Stories USA (`SLUS_215.90`) and/or Liberty City Stories USA (`SLUS_214.23`): one for
  each game that should be in the app. `tools/ios.py build "<disc>.iso" ["<other disc>.iso"]` recompiles each
  (`tools/recompile.py --game <game> <iso>`: `generated/` for Vice City, `generated-lcs/` for Liberty City; skipped when
  already current) on the Mac, never on the device.

## What is ported, what is different

| SA's piece | Here | Notes |
|---|---|---|
| `tools/ios.py` | `tools/ios.py` | same commands and event shapes; `@vcs` prefix; builds the runtime once and a game library per disc (below) |
| `src/ios/ios.cmake`, `Info.plist.in` | same names | one bundle id / name / executable; the runtime app and, in a tree of its own per game, `libvcs_game_<game>.dylib`; included from the root `CMakeLists.txt` inside the `VCS_BUILD_GAME_RUNNER` block when `IOS` |
| `src/ios/ios_main.mm` | same | SDL_main -> log, `env.txt`, launcher (game, disc), the game's library, then `vcs_game_main` (main.cpp's `main`, renamed as on Android) |
| `src/ios/ios_game_library.{h,cpp}`, `ios_game_stamp.cpp` | new (Android's `game_library.cpp` / `game_library_stamp.cpp` for Mach-O) | `dlopen` by path, the interface stamp read as a symbol, the function table handed to the runtime (`ps2xAttachGameTable`), `loadedGameId()` for `main.cpp`'s `game()` |
| `ios_app.{h,mm}`, `ios_env.mm` | same | Documents / Application Support, log tee, `env.txt`, disc bookmark. The `sa_env` / `sa_util` helpers don't exist here: plain `getenv` and a small `env.txt` parser in the file |
| `ios_launcher.mm` (shared C++ launcher) | **UIKit launcher** (SA's retired `ios_launcher_legacy.mm`, adapted) | this repository's `launcher/` is a desktop program (Win32 / X11 / Cocoa), not an embeddable SDL3 library; the phone build's launcher is a small UIKit screen: the Vice City Stories / Liberty City Stories switch, each game's disc, Play. No mods page |
| `ios_mods.mm`, `ios_share.mm` | not ported | no mod installer / share sheet here yet |
| iOS branches in `platform_sdl3.cpp` | `[ios]` full-screen window flag (`VCS_IOS`, set by the root `CMakeLists.txt` for `IOS`) | SDL3 `release-3.4.18` as fetched by `src/platform/CMakeLists.txt` |
| iOS branches in `rhi_metal.mm` | `[ios]` guards: `MTLCopyAllDevices` (iOS 18+) and `displaySyncEnabled` (not on iOS), `@available(... iOS 18.0 ...)` for `mathMode` | the macOS Metal RHI otherwise compiled unchanged for the iOS SDK |
| FFmpeg cross-build for iOS in `ps2xRuntime/CMakeLists.txt` | same `if(IOS)` branch, a row in `docs/PS2RECOMP_PATCHES.md` | MPEG-2 only, as on macOS |
| touch controls (`src/platform/touch`) | `src/ios/ios_touch.{h,mm}`, `ios_touch_state.cpp` (UIKit overlay) | v1 ported from Android's `TouchControls.java`, over the native state `src/android/touch_controls.{h,cpp}` shared with Android. See "Touch controls" below |

### One app, two games (2026-12-03)

Stories builds two different games from one source tree (`VCS_GAME=vcs|lcs`, `generated/` and `generated-lcs/`), each
with its own generated code. Until 2026-12-02 the iOS port built one app per game with the code linked in. The maintainer
decided on **one app that hosts both**, as the Android app does (docs/ANDROID.md "Runtime / game split": one runtime, the
game code of each game separate, the game picked in the launcher). iOS differs in one way: it only runs code signed together
with the app, so the game library cannot be made elsewhere. It is **built on the player's Mac and embedded and signed
into the bundle**:

```
GTAStoriesRecompiled.app/
  GTAStoriesRecompiled            the runtime: SDL, the PS2 runtime (whole archive, all symbols exported), our code, no game code
  Frameworks/libvcs_game_vcs.dylib  Vice City Stories' recompiled code (only when its disc was given to `build`)
  Frameworks/libvcs_game_lcs.dylib  Liberty City Stories' (likewise)
  Info.plist  (VCSGames: per game built / not built and why), embedded.mobileprovision, icons
```

- **Mechanism** (`PS2X_SPLIT_RUNTIME`, as Android): the runtime tree has no generated code; a game library tree is configured
  per game with `-DVCS_IOS_GAME_LIBRARY=ON` and builds only `ps2GameLibrary` (the generated code + `vu1_compiled.cpp` +
  `src/ios/ios_game_stamp.cpp`). The library leaves the runtime's symbols undefined (`-undefined dynamic_lookup`); the
  executable links the runtime archives whole (`-force_load`) and exports every symbol (`-export_dynamic`), so `dlopen` binds
  them by flat lookup, and the runtime's inline globals (weak definitions: the scratchpad pointer, the fast-access limits)
  coalesce with the executable's, which is what the Android build needed `-z global` for. The ELF stamp
  (`.vcs_game_stamp`) became an exported symbol (`vcs_game_library_stamp`): the library is always built together with the
  app, so it is read after the load. Same text (`VCS_GAME_ABI`, `game=<id>`), same checks. Only one game's library is loaded
  in a process; the other stays unloaded, so the two never clash (same symbol names in both).
- **Signing**: `tools/ios.py` signs every `Frameworks/*.dylib` with the player's identity first, then the app (with the
  provisioning profile and its entitlements: `increased-memory-limit`, `extended-virtual-addressing` when the profile
  allows). The libraries carry no entitlements.
- **Proof first** (2026-12-03, iPad Pro 13-inch M4, iPadOS 27.2.1, a development team with the explicit profile that has the
  two memory entitlements): a throwaway app (an executable exporting a function and a weak inline global, a dylib in
  `Frameworks/` with `-undefined dynamic_lookup`, signed with `codesign` exactly as `tools/ios.py` does and the same
  entitlements) was installed with `devicectl` and started. `dlopen(RTLD_NOW | RTLD_GLOBAL)` of the embedded library
  succeeded, its static initialiser ran, `dlsym` found its exported symbols and stamp, its call into the executable's
  exported function worked, and its write to the executable's inline global was seen by the executable (weak-definition
  coalescing across the two images). Only after that was the real build moved to this design.
- **One bundle id**: `io.github.batinium.gtastories.<teamid lowercase>` (an app id is unique across all teams, hence the
  suffix; one app id for the player's team instead of two). `--bundle-id` overrides it. App name under the icon: "GTA
  Stories Recomp" (no Rockstar art or logos: the icon is the launcher's own, `launcher/make_icon.py`). Free Personal Team
  limits (3 apps, 10 new app ids a week) now cost one app id, not two.
- **Launcher screen** (`src/ios/ios_launcher.mm`): a Vice City Stories / Liberty City Stories switch (the last played game
  first), and for the game shown its own disc (document picker + security-scoped bookmark, one per game:
  `Application Support/GTAStoriesRecomp/disc-<game>.bookmark`; else the first `.iso` in Documents that holds that game's
  boot executable), the disc check against `disc/known_games.h` (`SLUS_215.90` / `SLUS_214.23`; the game still checks the
  executable's sha1 at start) and Play. The truncation check stays (`IsoImage::open` refuses an image shorter than its
  volume: "the image is incomplete"). A game whose library is not in the bundle is shown "Not built into this app: <reason>"
  (the reason is `VCSGames` in Info.plist, written by `tools/ios.py`) and cannot be played.
- **Test switches** in Documents/`env.txt`: `VCS_IOS_AUTOPLAY=1` presses Play when the shown game is built and its disc usable;
  `VCS_IOS_GAME=vcs|lcs` picks the game the launcher shows first (and so the one autoplay plays); `VCS_IOS_DISC=<name or
  path>` skips the launcher (the game comes from the disc, or `VCS_IOS_GAME`).
- **The Stories dual-world feature** (both cities at once) is Windows-only and stays off on iOS.
- **Data**: `main.cpp` puts saves and caches in `<HOME>/Library/Application Support/GTAStoriesRecomp/VCS` or `/LCS`
  (HOME is the app's container); `vcs.ini` (shared by both games, as on Android) and logs go to `Documents/` (`VCS_APP_DIR`),
  visible in the Files app.
- **Memory limits and entitlements to re-measure.** SA recorded about 5.1 GB available on a 16 GB iPad Pro without the
  entitlement, and asks for `increased-memory-limit` and `extended-virtual-addressing` when a paid team allows it.
  The disc image is memory-mapped whole (`src/disc/iso_image.cpp`), which needs 4+ GB of address space. Re-measure on a
  phone (6-8 GB devices) before promising iPhone support; iPads with 8+ GB are the safe target. Only one game runs at a time.

## Building and installing (the player's side)

```sh
python3 tools/ios.py setup                         # Xcode, signing identity and team, profile, device; says what to fix
python3 tools/ios.py provision                     # once: lets Xcode create the app's provisioning profile
python3 tools/ios.py build "<VCS>.iso" "<LCS>.iso" # -> build/ios/out/GTAStoriesRecompiled.app (signed); one disc is enough
python3 tools/ios.py install                       # onto the device (devicectl)
python3 tools/ios.py run --console                 # start it, show its output here
python3 tools/ios.py push-disc --game lcs "<LCS>.iso"   # development: copy a disc into the app's Documents over the cable
```

`build` with no disc builds the games whose generated code is already there (`generated/`, `generated-lcs/`); `--game
vcs|lcs|both` says which. A game that was not built shows "Not built into this app" in the launcher; add it by building
again with its disc (the runtime is not rebuilt; the other game's library is reused when nothing changed).

Signing: the bundle is built by Ninja and then signed with `codesign` using the player's Apple Development identity
and a provisioning profile Xcode made for their team. `provision` makes the profile with Xcode's automatic signing:
it generates a one-file stub Xcode project with the app's bundle id, team and the entitlements, and builds it once
with `xcodebuild -allowProvisioningUpdates`. That registers the app id and the device with the team, as building in
Xcode would; nothing is installed. Without it the team's wildcard profile is used when there is one (it cannot carry
the memory entitlements).

## For the launcher: the `tools/ios.py` command line

Contract, identical to SA's except the event prefix and the one-app shape. Every command exits 0 on success, non-zero on
failure; with `--progress json` (or `VCS_PROGRESS=json`) it prints one `@vcs {...}` JSON line per event on stdout; the human
text goes on as before.

| Command | Does | Events |
|---|---|---|
| `setup [--provision] [--team T] [--bundle-id B] [--device D] [--game G] [--generated [GAME=]DIR]` | checks Xcode, iOS SDK, tools, identity, profile, device, which games have recompiled code; writes `build/ios/local.json` | `stage` ("setup", "provision"), then `result: "ok"` with `team`, `bundle_id`, `device`, `generated: {vcs: bool, lcs: bool}`, or `result: "problems"` with `problems: [text...]` (exit 1). A game without recompiled code is not a problem: `build` makes it from the disc |
| `provision [--team T] [--bundle-id B] [--device D]` | only the profile step of `setup --provision` | `stage: "provision"`, then `result: "ok"` with `team`, `bundle_id` |
| `devices [--json] [--simulators]` | the iPhones / iPads Xcode knows (simulators only with `--simulators`) | `result: "ok"` with `devices: [{id, udid, name, model, os, kind: "physical"\|"simulator", state, why, paired}]`; `--json` also prints just the list. `state`: `ready`, `available`, `offline` or `unpaired` (a simulator: `ready` or `available`); `why` says in words what to do |
| `build [DISC ...] [--game vcs\|lcs\|both] [--simulator] [--generated [GAME=]DIR] [--no-sign] [--opt quick\|lto] [--no-lto]` | recompile each given disc's game when its generated code is missing or old, configure + compile the runtime once, configure + compile each game's library, package, sign | `stage`: "recompile" (per game that needed it), "configure", "build" (the runtime), "configure-game" + "build-game" (per game), "package", "sign"; one `progress` bar 0..100 over all of it (`{progress, total: 100, eta, note}`); `result: "ok"` with `path`, `size`, `games: [ids built into the app]` |
| `install [--device D]` | `devicectl device install app` of the signed app | `stage: "install"`, `result: "ok"` with `device` |
| `run [--console] [--simulator] [--device D]` | starts the app (device: devicectl; simulator: simctl) | none (the command's own output) |
| `log [--follow] [--device D]` | copies `Documents/logs/game.log` off the device and prints it | none |
| `push-disc ISO [--game vcs\|lcs] [--device D]` | copies a disc image into the app's Documents as `GTA Vice City Stories.iso` / `GTA Liberty City Stories.iso` (the game from `--game`, else from the disc) | `stage: "push"` |

Errors are `{"error": code, "message": text, "log": path or null}` and exit 1, with `code` one of:
`no_xcode`, `no_ios_sdk`, `not_set_up`, `no_profile`, `provision_failed`, `no_device`, `many_devices`, `device_locked`,
`no_generated_code`, `disc_not_found`, `wrong_disc`, `recompiler_failed`, `no_app`, `configure_failed`, a build failure
class (`disk_full`, `path_too_long`, `file_locked`, `out_of_memory`, `file_dates`, `build_failed`:
`toolchain.build_failure`), `not_macos`, `ios_failed`.

Choosing the device: `--device ID|NAME` is accepted by every command that targets a device. Without it, the one
physical device is used; with several, the one chosen earlier (`build/ios/local.json` "device", or `tools/phone.py
select` when this repository gets it) or the command stops with `many_devices`. Simulators are never picked on their
own. A locked device: `install`, `run`, `push-disc` and `log` stop with `device_locked`; `provision` retries for
`generic/platform=iOS`. The launcher should run `setup` first and show its `problems`, offer `provision` as an explicit
step (it changes the team's registered app ids and devices), then `build <discs>` and `install`.

## Touch controls

An on-screen PS2 pad as a UIKit overlay over the game's window, ported from Android's `TouchControls.java`
(docs/ANDROID.md "Touch controls"); the numbers (radii, margins, hit slop, 3 mouse counts per point of camera drag) are
Android's, in points.

- **Files**: `src/ios/ios_touch.h` (the API), `ios_touch.mm` (the view: layout, multi-touch, drawing with CoreGraphics),
  `ios_touch_state.cpp` (the game state bits, plain C++), listed in a block of their own at the end of `src/ios/ios.cmake`.
- **Shared native side**: `src/android/touch_controls.{h,cpp}` stay where they are (so Android is unchanged); the JNI half
  is `#if defined(__ANDROID__)` and the rest also builds for iOS (`src/platform/CMakeLists.txt`). `platform_sdl3.cpp`'s
  `[ios]` branch merges `touchPadBound()` with a real controller exactly as on Android (a button held on either, the
  stick tilted further; a PlayStation pad family while the overlay is the only pad), reports `noteRealGamepad`, skips
  SDL's finger-as-mouse motion and adds the camera drags to `takeMouseMotion`. The settings and trainer buttons use the
  same `takeMenuToggle` / `takeTrainerToggle` as Android's. `main.cpp` calls `vcs_ios::touchHostFrame()` each host frame:
  it publishes `GameStateBits` (in a vehicle, near a vehicle, aiming, settings menu, trainer, free camera, pause menu: the
  same sources as Android's `panelHostFrame`) and installs the overlay once the game's window exists.
- **Behaviour**: Auto shows the controls while no game controller is connected (Auto: hidden with one), On always, Off
  never. A floating left stick under the thumb on the free left half, the D-pad (eight ways), the face diamond, L1 L2 R1 R2,
  Start, Select, AIM (latched R1 + L3) on foot; the free right half is the mouse camera. Fingers slide between buttons.
  While the game's settings menu or the trainer is open only the D-pad and the face buttons stay; touches outside the
  controls go through to SDL (a click for Dear ImGui) except while the game wants the camera. Top centre: show / hide
  (long press: a small settings alert), the settings menu, the trainer. Safe areas are respected; landscape and portrait
  layouts (the latter a handheld's, below an assumed 4:3 picture); an iPad's larger screen grows the controls a little
  and sits the shoulders in the top corners.
- **Vehicle rule** (same as Android, commit ee9f8eb): the diamond keeps its shape; with `pad.pedals` (Documents/vcs.ini,
  default on, read at each layout) the on-screen cross / square press R2 / L2 in a vehicle outside menus and the pause
  menu; with it off they stay Cross / Square. A LOCK button below the diamond holds Gas (Cross, so R2 with the pedals)
  until Brake (Square) or a second tap; it and AIM are released in menus, cutscenes and on leaving the vehicle.
- **Haptics**: `UIImpactFeedbackGenerator` (light) for each new press, "Vibrate on press", on by default.
- **Settings (v1)**: mode Auto / On / Off, opacity (0.2 - 1, default 0.6), size (0.6 - 1.6, default 1), haptics, in
  NSUserDefaults (`vcs.touch.mode`, `.opacity`, `.scale`, `.haptics`; the show / hide state `.shown`). In the game, a long
  press on the show / hide button opens an alert that cycles them. `vcs_ios::touchMode()` / `setTouchMode()` and the other
  getters / setters in `ios_touch.h` are for the launcher screen. `VCS_IOS_TOUCH=auto|on|off` in Documents/env.txt wins
  over the saved mode (a test switch; no launcher needed).
- **Layout editor**: tap the small gamepad button at the top, between the gear and the trainer
  spark (the alert of a long press on the top-left button has "Edit layout" too; its caption "hold: touch settings" shows for
  the first 12 seconds). The game's pad is let go and input to the game is off; every control is shown with a dashed
  box and a dim veil. Tap a control to select it (yellow box), drag it to move it (a tap under 4 points does not nudge), pinch
  anywhere or use the toolbar's slider (50 - 200 %) to resize it. Toolbar: **Reset** (the selected one), **Reset all** (tap
  twice, "Sure?"), **Move bar** (middle / top / bottom, so it never hides the control you want), **Done**. Groups: LSTICK,
  DPAD, FACE (the four face buttons together, moved and scaled about the diamond's centre), L1 L2 R1 R2, SELECT, START,
  LOCK, AIM (both are shown in the editor, whatever the game is doing). Controls are kept inside the safe area.
  Saved in NSUserDefaults as `vcs.touch.layout.<L|P>.<w>x<h>` (landscape / portrait, the overlay's size in points: an iPad
  and an iPhone, or two window sizes, each have their own) = `{NAME: [dx, dy, scale]}` in points from the default place, only
  what differs; applied at every layout, on top of the global Size. One layout for on foot and in a vehicle (there are no
  separate Gas / Brake buttons here, as the pedal rule reuses Cross / Square). Not done: per-control opacity, the HUD
  boxes, a launcher entry.
- **Look**: the same palette roles as Android's (dusk pink / teal on violet glass for VCS, amber / steel blue on navy for
  LCS), drawn here: no console or game artwork.

## Risk list

1. **Memory (jetsam).** iOS ends an app over its limit without a crash report. Unmeasured for both games; a free team
   cannot have the increased limit. iPhone may not fit at all. Log `os_proc_available_memory()` at start (done in
   `ios_main.mm`).
2. **Address space for the mapped disc** (4+ GB): needs `extended-virtual-addressing` on small devices (paid team only).
3. **Free-team limits**: 7-day expiry, 3 apps, 10 app ids a week (two games = two app ids).
4. **Touch controls are v1**: Auto / On / Off, the pad, the camera drag, the vehicle rules; no gestures or remap yet; the layout editor is in ("Touch controls") (below). They have not been tried on a device or in the simulator; a controller (MFi, Xbox, DualSense) or
   keyboard also works and hides them in Auto.
5. **Launcher** is minimal UIKit, not the desktop launcher; no settings page. Settings come from `vcs.ini` in
   Documents (Files app) and `env.txt`.
6. **Metal RHI never ran on iOS here.** SA's iOS guards were carried over by analogy; this tree's Metal code has
   diverged. It compiles for the SDK (below); behaviour is unknown (MetalFX, presented handlers, `@available`).
7. **Generated-code compile time and size**: the whole game is one executable, ~110 MB for SA. ThinLTO link takes
   minutes; the first build ~10-15 minutes on an M-series Pro Mac, more with two games.
8. **JIT-like tricks**: the runtime must not need executable memory it makes itself. The recompiled code is AOT, so this
   should hold; any `mmap(PROT_EXEC)` use in the runtime would fail on a device (check `ps2xRuntime`).
9. **Signing flow depends on Xcode's behaviour** (`xcodebuild -allowProvisioningUpdates`, `devicectl` JSON). Tested
   here only against a fake toolchain (`tools/ios_check.py`), not a real device.
10. **Xcode and SDK drift**: only Xcode 27.2 / iPhoneOS 27.2 SDK compiled here; minimum iOS 16 is a promise, untested.
11. **Legal**: a built `.app` holds the game's code. See the rule above; nothing in this tree builds, exports or
    uploads it for anyone else.
12. **Both-cities mode, mods, update check, recording, share sheet**: not on iOS.

## What is verified

Headless on a Mac with Xcode 27.2 (iPhoneOS / iPhoneSimulator 27.2 SDKs), 2026-12-01. Nothing was run, installed or
signed with a real identity; no game files, disc or generated code were used (a stub `register_functions.cpp` with
the four function-table symbols stood in for `generated/ee`).

- `tools/ios_check.py` (fake `xcodebuild`, `xcrun` devicectl / simctl, `security`, `openssl`, `codesign`, `cmake`,
  `ninja`, `git`): every command's events and error codes (`no_xcode`, `no_ios_sdk`, `not_set_up`... see the list
  above; `not_macos` needs a non-Mac), both games' bundle ids and app paths, device states, ad-hoc simulator signing,
  `many_devices` / `no_device`, and that nothing exports or archives an `.ipa`. Exit 0.
- Real CMake + Ninja + Apple clang: the whole app (runtime, SDL3, Dear ImGui, FFmpeg cross-built for iOS, Metal RHI,
  renderer, `src/ios/*`) compiles and links as `GTALCSRecompiled.app` for **iphonesimulator** and **iphoneos**
  (arm64, minos 16.0, `LC_BUILD_VERSION` platform 7 / 2) against the stub; `Info.plist` lints. The Vice City tree
  compiles everything except five files that include the generated `ps2_recompiled_functions.h`, which only the
  player's recompile makes.
- `tools/ios.py build --simulator --game lcs --generated <stub>` with the real toolchain (no fakes): configure, Ninja
  with the `@vcs` progress events, packaging with the nine icon PNGs, ad-hoc `codesign`; `build/ios/lcs/out-sim/
  GTALCSRecompiled.app` is 13 MB, `codesign --verify --strict` passes, bundle id `io.github.batinium.gtastories.lcs`.
  The first build took about 10 minutes here (FFmpeg and SDL included).
- The desktop macOS configure and the platform / RHI / render libraries still build with the same CMake files;
  `python3 tools/build.py --launcher` still builds the desktop launcher. (The Android and Windows trees were not
  configured here: no NDK / Windows; every change to the shared CMake files is inside `if(IOS)`.)

## What is not verified

Everything that needs the generated code, a device, the player's Apple ID or a run: the Vice City link, signing with a
real identity and profile (`provision`, `codesign`, `embedded.mobileprovision`), `devicectl` install / launch / copy,
the launcher screen and the document picker, Metal rendering and presenting on iOS, memory (jetsam), audio, FFmpeg movies,
controllers, a free team's 7-day flow.

## Remaining work, in order

1. **Run the app in the simulator and on a device** (maintainer, with their own disc): the launcher, Play, the first
   frames. Everything below assumes this works.
2. **Memory**: measure `os_proc_available_memory()` and the peak for both games; decide iPhone support; try the
   `increased-memory-limit` and `extended-virtual-addressing` entitlements with a paid team.
3. **Touch controls, the rest**: v1 is in ("Touch controls" below). Missing: the gesture layer (double-tap fire, two-finger
   aim, weapon swipe), the gyro, button remap, the fast-forward and side-panel buttons, the look latch
   and sprint toggle, L3 / R3 and the floating right stick, the HUD-avoiding nudge of the layout, the game's picture
   rectangle for the portrait layout (display.aspect is not read: 4:3 is assumed), and a settings row in the launcher.
4. **Settings UI without a keyboard**: the F2 menu reached by touch or a controller button; a launcher settings page.
5. **Leave the game**: a menu entry that ends the process (`std::exit`), as SA's.
6. **Launcher integration** (the other agent): the Mobile page calling `tools/ios.py` with `--game`.
7. **Cleanups**: share sheet for debug files, a mods page, MetalFX, orientations and iPad multitasking
   (`VCS_IOS_MULTITASKING`), the update check, an icon pass (the Stories logo from `launcher/make_icon.py` is used as is).
8. **AGENTS.md**: paste the proposed rule (above) into the maintainer's copy.

## Verified: the one-app build (2026-12-03)

- Probe on the iPad (see "One app, two games"): `dlopen` of an embedded, same-identity-signed dylib, flat-lookup binding to the
  executable's exports, weak-global coalescing: all worked with the `increased-memory-limit` / `extended-virtual-addressing`
  profile.
- `python3 tools/ios.py build <VCS iso> <LCS iso>` on the real toolchain: cold build 791 s (runtime ~5 min with SDL, FFmpeg
  and the renderer, VCS library ~5 min mostly the ThinLTO link, LCS ~3 min), `build/ios/out/GTAStoriesRecompiled.app` 101 MB
  (runtime 12 MB, `libvcs_game_vcs.dylib` 52 MB, `libvcs_game_lcs.dylib` 36 MB; no disc data), `codesign --verify --strict
  --deep` passes. Installed on the iPad with `devicectl` (replacing the probe, same bundle id). Both discs copied with
  `push-disc --game vcs|lcs` (complete: 4.1 and 4.0 GB). `tools/ios_check.py`, `GTAStoriesLauncher --self-test` and
  `tools/launcher_mobile_page_check.py` (flow states, every page offscreen, task return, error table) pass.
- **Not yet verified: either game booting from the one app** (launcher on the device, Play, `dlopen` of the real
  libraries - their undefined runtime symbols resolving at load - intro and rendering, no failed reads). The iPad was
  locked, so `devicectl process launch` refused (`device_locked`) and the test stopped there. To run it: unlock the iPad,
  write `VCS_IOS_AUTOPLAY=1` and `VCS_IOS_GAME=vcs` (then `lcs`) into Documents/env.txt (`devicectl device copy to`),
  `python3 tools/ios.py run`, `python3 tools/ios.py log`; expect `[game-library] vcs loaded`, then the intro movies. Reset
  env.txt afterwards (a file with only a comment line).

## Verified on real hardware tooling (2026-12-01)

- `provision` (explicit profile with increased-memory-limit and extended-virtual-addressing), `build --game vcs` with the real
  generated code (870 steps, 241 s with a warm SDL/shader cache; 77 MB .app, no ISO inside), `codesign --verify --strict`: all pass.
- A locked iPad is not an xcodebuild destination: `provision` retries for `generic/platform=iOS`; `install` / `run` report
  error code `device_locked`. Install, run, push-disc and log still need an unlocked, trusted iPad (not yet tested).

## Verified on the iPad: loading screen after the intro (2026-12-03)

- Report: after INTRO.PSS the game sat on the loading screen and the log was full of `[stream] read of ... failed` and
  `[sound] disc read of ... failed`. Those messages mean `IsoImage::readBytes` returned false, which only happens for an
  offset at or past the size the image was mapped with (or no mapping): the file is mapped once, at its size when opened.
  The failing LSNs (~1.4-1.8 M) are inside the final 2,025,968-sector disc, so the mapping was shorter than the file: the
  disc was still being copied to the iPad (push-disc / Files) when Play was pressed. The launcher only needs the directory
  at the start of the image, so it accepted the partial file as a USA disc.
- Re-run with the complete 4,149,182,464-byte disc, both through the launcher (Play, via the new test switch
  `VCS_IOS_AUTOPLAY=1` in Documents/env.txt) and with `VCS_IOS_DISC` set: STINGS and INTRO movies play (84.3 s), then the
  game renders its world with no `failed` line in the log at all (0 of ~330 lines), frame pacing settles at 60 fps.
- Fix: `IsoImage::open` now compares the file with the volume size in the primary volume descriptor and refuses a shorter
  image ("the image is incomplete (N of M sectors): is the copy still running?"), so the launcher shows that instead of
  starting a game that cannot read its disc. Plus `[iso] read failed` diagnostics (first three failures: mapping, size,
  offset). The cause is inferred from the size evidence, not reproduced: the earlier failing log was overwritten.

## Touch controls: what was checked (2026-12-03)

- Compiled and linked for iphoneos (`tools/ios.py build --game lcs --no-sign --opt quick` against the existing generated
  code, read-only), `tools/ios_check.py` passes, `src/android/touch_controls.cpp` compiles for Android with the NDK
  (`-fsyntax-only`; the full Android build was not run, nor was `platform_sdl3.cpp` compiled for Android: its Android
  branches are untouched, only `|| defined(VCS_IOS)` was added to three guards).
- **Not run**: nothing was installed, launched or looked at (the iPad was in use by another change, and no simulator run of
  the overlay alone is possible without the game's window). The drawing, the multi-touch handling, the haptics, whether
  UIKit delivers touches to the overlay while SDL pumps its events, the safe-area values and the iPad layout are untested.

Device test steps: build and install as usual, `VCS_IOS_TOUCH=on` in Documents/env.txt (or Auto without a controller).
1. Start the game: the pad appears (log: `[touch] screen WxH ...: landscape layout`, `[touch] on-screen controls shown`).
2. Left half: drag anywhere, the stick follows the thumb; with a second finger press Cross / Circle at once (several
   fingers). Right half empty area: drag turns the camera.
3. Tap the gear (top centre): the game's settings menu opens and the pad shrinks to D-pad + face buttons; a tap in the
   menu clicks it (touch goes to SDL). Tap the gear again to close.
4. Get in a car: log `[touch] in a vehicle`, LOCK appears under the diamond, cross accelerates (R2), square brakes (L2);
   LOCK holds Gas; AIM is gone. Out of the car: AIM returns.
5. Connect a controller with `VCS_IOS_TOUCH` unset: the overlay hides (Auto); disconnect: it returns.
6. Long press the top-left dots: the settings alert (mode, opacity, size, vibrate).
7. Rotate / use an iPhone: the layout follows the safe areas; on a portrait phone the pad sits below the picture.

## Game window: landscape only (verified on the iPad, 2026-12-03)

With every orientation allowed, the iPad turned the game's window to portrait (1200x1600) a few seconds after the start, every
launch, and did not come back when rotated: the picture followed the window's shape ("Match window", display.aspect 0) and was cut
off, and the controls were laid out for portrait. The game's window now allows landscape only (`src/ios/ios_main.mm`); the
launcher keeps every orientation. The portrait layout of the touch controls stays in the code for a phone that is allowed to turn;
the cause of the turn itself was not found. Even pacing (Settings) can lock the frame rate to 30 on the iPad: switch it off there.
