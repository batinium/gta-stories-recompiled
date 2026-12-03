<p align="center"><img src="launcher/launcher.png" width="128" alt="GTA Stories Recompiled icon"></p>

<h1 align="center">GTA Stories Recompiled: Liberty City Stories and Vice City Stories PC port</h1>

<p align="center"><b>GTA Liberty City Stories and Vice City Stories (PS2 versions) as native programs, made by static
recompilation, for Windows, macOS, Linux, Android and iPhone / iPad, with both cities joined into one world and a mod loader.</b><br>
Not an emulator: the games' own code, recompiled. Bring your own disc.</p>

<p align="center"><a href="https://recomplauncher.com/game/gta-stories-recompiled"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

<p align="center"><a href="https://youtu.be/OvINqoUC0Uo"><img src="https://img.youtube.com/vi/OvINqoUC0Uo/maxresdefault.jpg" alt="GTA Stories Recompiled trailer" width="640"></a></p>
<p align="center"><a href="https://youtu.be/OvINqoUC0Uo">Watch the trailer</a></p>

> **Built on [gothamor's gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp)** (the Vice City Stories static
> recompilation) and on the [PS2Recomp](https://github.com/ran-j/PS2Recomp) recompiler and runtime by ran-j. This project
> adds the Liberty City Stories recompilation, GTA Stories (both cities in one world), a mod loader, launcher changes and
> the Android and iPhone / iPad ports. Unofficial fan project, not affiliated with Rockstar Games or Take-Two Interactive. GPL-3.0.

![Liberty City Stories on PC: Portland at sunset, 1000% draw distance](docs/media/hero_portland_sunset.jpg)

## What it is

- **Liberty City Stories** (USA, SLUS-21423): this project's recompilation. Free roam and all 76 mission entries start
  and run; nobody has played the whole story through yet.
- **Vice City Stories** (USA, SLUS-21590): gothamor's recompilation, in the same launcher.
- **GTA Stories** (experimental, Windows): both cities in one world, joined by a bridge ([docs/STORIES.md](docs/STORIES.md)).
- **Enhancements:** draw distance up to 1000% (Vice City up to 300%), more traffic, higher resolution, MSAA, widescreen,
  up to 240 fps, keyboard, mouse and gamepad ([docs/CONTROLS.md](docs/CONTROLS.md)); in game F2 settings,
  F5 [trainer](docs/TRAINER.md), F6 free camera.
- **Mods** from GTA III, Vice City and San Andreas (cars, bikes, weapons, handling, sounds, text) through the launcher's
  Mods screen ([Mods](#mods)).

| Draw distance 100% vs 1000% | 4:3 vs 16:9 |
|---|---|
| ![Portland compared at 100% and 1000% draw distance in Liberty City Stories](docs/media/drawdist_portland.jpg) | ![The same scene in 4:3 and in 16:9 widescreen with the HUD at the screen edges](docs/media/widescreen.jpg) |

## Get it

**Bring your own disc.** Nothing from either game is in this repository or in the releases. You need a PS2 disc image
(`.iso`) of Liberty City Stories (SLUS-21423) and/or Vice City Stories (SLUS-21590), both USA. PSP versions cannot work.

There is **no ready-made program** for Windows, macOS, Linux or iPhone / iPad (antivirus flags unsigned programs, so the
project ships none). You download the source and one script sets everything up and builds your own launcher:

1. From [**Releases**](https://github.com/batinium/gta-stories-recompiled/releases), download
   `GTA-Stories-Recompiled-<version>-source.zip` (the same file for Windows, macOS and Linux; not GitHub's "Source code").
   Unpack it into a short folder, e.g. `C:\gta` or `~/gta` (about 4 GB are needed there).
2. Run **`start-windows.bat`** (Windows) or **`./start.sh`** (macOS, Linux, in a terminal). It **sets itself up**: on
   Windows it offers to install Python and git through winget when they are missing (after installing Python you may have
   to close the window and run it again) and fetches the libraries; on a Mac it asks for Apple's Command Line Tools; on Linux
   the launcher lists the packages to install. The first build downloads the compiler and build tools (on Windows about
   190 MB) and takes a few minutes. Then the launcher opens.
3. In the launcher, choose your `.iso` and press **Play**. The first time it **builds the game from your disc** (once;
   about 5 to 60 minutes depending on the PC).

Later, `start-windows.bat update` / `./start.sh update` (or Settings > Updates) brings new releases and keeps your build,
disc and settings. Antivirus or a blocked network in the way? [docs/MANUAL_INSTALL.md](docs/MANUAL_INSTALL.md) (allow
one folder, check the SHA-256, offline kit). Full steps: [Player's guide](docs/PLAYERS_GUIDE.md).

**Honest status:** the Windows first start from the plain source archive (Python and git through winget) has **not been
tested yet**; Windows was tested with a folder that brought its own Python. RecompLauncher support is not yet tried with
the real RecompLauncher (it needs Python and git installed: [docs/RELEASING.md](docs/RELEASING.md)).

| The launcher | Game settings |
|---|---|
| ![The GTA Stories launcher home screen](docs/media/launcher_home.jpg) | ![The launcher game settings screen](docs/media/launcher_world.jpg) |

## Phones and tablets: build your game from the launcher

The launcher's **Play on a phone** (Mobile) page walks you through building your game for Android and for iPhone / iPad
from your own disc, and installs it over a cable.

### Android

<img src="docs/images/android/android_vcs.jpg" alt="Vice City Stories on a phone, on a bike" width="480">

- **The app:** install the release's optional `GTA-Stories-Recompiled-<version>-android.apk` (runtime only, **no game
  code or data**, signed with the maintainer's key; check its sha256), or build and sign your own from the Mobile page.
- **The game:** the app needs a game library ("code pack") made from your own disc: build it on the PC (the Mobile page's
  Game pack step) and import it in the app, or build it on the phone itself (experimental; tried on one phone).
  A code pack is made from your disc: never share it.
- **Needs:** Android 13+, ARM64, Vulkan 1.3, about 3 GB free per game. Sideload only, not on Google Play. Tested on
  Snapdragon (Adreno) phones only; other chips are untested (send the log from *About > Log and crash report*).
- Steps and device reports: [Player's guide](docs/PLAYERS_GUIDE.md#android), [docs/ANDROID.md](docs/ANDROID.md),
  [docs/PHONE_BUILD.md](docs/PHONE_BUILD.md).

### iPhone / iPad (experimental)

One app holds both games. The Mobile page (or `python3 tools/ios.py`) recompiles your disc(s) on your Mac and builds and
signs the app with your own Apple ID; it needs a Mac with Apple silicon and Xcode. Nothing is offered for download (the app
holds code from your disc). Tried on one iPad: both games start and play their intros; an iPhone is untried.
Steps and limits: [docs/IOS.md](docs/IOS.md).

## GTA Stories: both cities in one world (experimental)

A bridge leaves Portland's east shore and lands on the airport road of Vice City's Escobar International. Cross by bridge,
boat or air; your car, money, health, armour and weapons come with you. It needs both discs, both games built, and Windows
for now: give the launcher both discs and use the **GTA Stories** tab. Limits and how it works: [docs/STORIES.md](docs/STORIES.md).

![GTA Stories: Vice City on the horizon seen from Portland Docks in Liberty City](docs/media/stories_docks.jpg)

## Mods

PC mods made for **GTA III, Vice City and San Andreas** load without PS2 tools or ISO patching. Open the launcher's
**Mods** screen, drop in a `.zip`, `.rar`, `.7z` or folder (Android: `.zip`, `.vcm` or loose files), pick the slot it
replaces and switch it on. Vehicles, weapons, handling and weapon stats, sounds and text work; PC plugins (`.asi` / `.dll`),
collision and animations do not. Details: [docs/LCS.md](docs/LCS.md) "Mods".

![Stock Banshee next to a Ferrari 458 car mod loaded in Liberty City Stories](docs/media/mod_real_ferrari.jpg)

## Status

Early, but playable. The whole Liberty City Stories story has not been played through by hand
([docs/LCS.md](docs/LCS.md) "Known issues"). Windows is the main PC target; macOS (Apple Silicon) and Linux get less
testing. GTA Stories is a prototype. Report Vice City Stories PC problems that are not about GTA Stories or mods to
[gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp); everything else to
[this project's issues](https://github.com/batinium/gta-stories-recompiled/issues).

## Docs

[Player's guide](docs/PLAYERS_GUIDE.md) · [Manual install](docs/MANUAL_INSTALL.md) · [Android](docs/ANDROID.md) ·
[iPhone / iPad](docs/IOS.md) · [Launcher](docs/LAUNCHER.md) · [Releasing](docs/RELEASING.md) ·
[Contributing](CONTRIBUTING.md). Building by hand: `python tools/build.py --recompile <your VCS .iso>` (Liberty City
Stories: `--game lcs`).

## Credits and legal

- **[gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp)**: the Vice City Stories static recompilation
  this project is built on. Thank you! ([their README](docs/UPSTREAM_README.md))
- **[PS2Recomp](https://github.com/ran-j/PS2Recomp)** by ran-j (GPL-3.0): the PS2 recompiler and runtime, vendored in
  [third_party/PS2Recomp](third_party/PS2Recomp); our patches are listed in
  [docs/PS2RECOMP_PATCHES.md](docs/PS2RECOMP_PATCHES.md).
- The GTA modding community's file-format references ([gtamods.com](https://gtamods.com)).
- Mods shown: *Ferrari 458 Italia - Undercover Cop* by N4SPEED and others by their authors; used only to test the converter.
- Libraries: FFmpeg, SDL3, volk, Vulkan Memory Allocator, Dear ImGui, sse2neon, FreeType, libadrenotools (BSD-2-Clause);
  frame generation from [Eden](https://git.eden-emu.dev/eden-emu/eden) / [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk)
  (`Lossless.dll` is not shipped: bring your own).

This is an **unofficial fan project**, not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
Grand Theft Auto and all game content belong to them. You bring your own legally obtained disc; nothing from the games
is distributed here. Licence: **GPL-3.0** ([LICENSE](LICENSE)).

**AI assistance.** I use Claude (Anthropic's AI assistant, through Claude Code) to help write and review code and docs for this project. I read and test what it produces, and the decisions are mine.
