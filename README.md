<p align="center"><img src="launcher/launcher.png" width="128" alt="GTA Stories Recompiled icon"></p>

<h1 align="center">GTA Stories Recompiled</h1>

<p align="center"><b>Liberty City Stories and Vice City Stories, recompiled from PS2 to run natively on<br>
Windows · macOS · Linux · Android · iPhone / iPad</b></p>

<p align="center">
<a href="https://github.com/batinium/gta-stories-recompiled/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/batinium/gta-stories-recompiled?label=release"></a>
<a href="LICENSE"><img alt="Licence GPL-3.0" src="https://img.shields.io/badge/licence-GPL--3.0-blue"></a>
<img alt="Platforms" src="https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux%20%7C%20Android%20%7C%20iOS-555">
</p>

<p align="center"><a href="https://recomplauncher.com/game/gta-stories-recompiled"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

<p align="center"><a href="https://batinium.github.io/gta-sa-ps2-recompiled/discord.html"><b>Discord</b></a>: chat, help and screenshots. Bugs go to <a href="https://github.com/batinium/gta-stories-recompiled/issues">GitHub</a>, they get lost in a chat.</p>

<p align="center"><a href="https://youtu.be/OvINqoUC0Uo"><img src="https://img.youtube.com/vi/OvINqoUC0Uo/maxresdefault.jpg" alt="GTA Stories Recompiled trailer" width="640"></a><br>
<a href="https://youtu.be/OvINqoUC0Uo">Watch the trailer</a></p>

Not an emulator: the games' own code, recompiled to native code. **Bring your own disc**: nothing from the games is
included.

![Liberty City Stories: Portland at sunset, 1000% draw distance](docs/media/hero_portland_sunset.jpg)

## Features

- **Both games:** Liberty City Stories (SLUS-21423) and Vice City Stories (SLUS-21590), PS2 USA, in one launcher.
- **Better than the PS2:** up to 1000% draw distance, more traffic, higher resolution, MSAA, widescreen, up to 240 fps.
- **Keyboard, mouse and gamepad** ([controls](docs/CONTROLS.md)), in-game settings (F2), [trainer](docs/TRAINER.md) (F5),
  free camera (F6).
- **Mods** from GTA III, Vice City and San Andreas: cars, bikes, weapons, handling, sounds, text.
- **GTA Stories** (experimental): both cities in one world, joined by a bridge.
- **Phones and tablets:** Android and iPhone / iPad, with on-screen controls.

| Draw distance 100% vs 1000% | 4:3 vs 16:9 |
|---|---|
| ![Portland at 100% and 1000% draw distance](docs/media/drawdist_portland.jpg) | ![The same scene in 4:3 and in 16:9](docs/media/widescreen.jpg) |

## Get started

You need a PS2 disc image (`.iso`, USA) of Liberty City Stories and/or Vice City Stories. PSP versions don't work.

**PC and Mac**

1. Download `GTA-Stories-Recompiled-<version>-source.zip` from
   [**Releases**](https://github.com/batinium/gta-stories-recompiled/releases/latest) and unpack it into a short folder
   (for example `C:\gta` or `~/gta`, about 4 GB free).
2. Run **`start-windows.bat`** (Windows) or **`./start.sh`** (macOS, Linux). It sets itself up, installing what's missing,
   and builds your launcher.
3. Pick your `.iso` and press **Play**. The first time, the launcher builds the game from your disc.

Updates: Settings > Updates in the launcher, or `start-windows.bat update` / `./start.sh update`.

**Android**

1. Install the `-android.apk` from [Releases](https://github.com/batinium/gta-stories-recompiled/releases/latest) (no
   game inside), or build and sign your own with the launcher on your PC or Mac (**Mobile** page).
2. Add the game pack built from your disc: with the launcher on your PC or Mac (**Mobile** page), or on the phone itself
   (Disc > Build the library here).

Needs Android 13+, ARM64 and Vulkan 1.3.

**iPhone / iPad**

On a Mac with Xcode, the launcher's **Mobile** page builds one app for both games from your discs and installs it with your
own Apple ID. Experimental: [docs/IOS.md](docs/IOS.md).

Blocked network or antivirus warning? See [docs/MANUAL_INSTALL.md](docs/MANUAL_INSTALL.md). Step by step:
[Player's guide](docs/PLAYERS_GUIDE.md).

| The launcher | Game settings |
|---|---|
| ![The launcher home screen](docs/media/launcher_home.jpg) | ![The launcher game settings screen](docs/media/launcher_world.jpg) |

<img src="docs/images/android/android_vcs.jpg" alt="Vice City Stories on an Android phone" width="480">

## GTA Stories: both cities in one world

A bridge joins Portland's east shore to Vice City's airport road. Cross by bridge, boat or air, and your car, money,
health, armour and weapons come with you. Needs both discs and both games built; Windows for now.
[docs/STORIES.md](docs/STORIES.md)

![Vice City on the horizon, seen from Portland Docks](docs/media/stories_docks.jpg)

## Mods

Drop a `.zip`, `.rar`, `.7z` or folder onto the launcher's **Mods** screen, pick the slot it replaces and switch it on. No
PS2 tools or ISO patching. Vehicles, weapons, handling, sounds and text work; `.asi` / `.dll` plugins, collision and
animations don't. [Details](docs/LCS.md)

![Stock Banshee next to a Ferrari 458 car mod in Liberty City Stories](docs/media/mod_real_ferrari.jpg)

## Status

Playable. Liberty City Stories' free roam and all 76 missions start and run. Found a bug?
[Open an issue](https://github.com/batinium/gta-stories-recompiled/issues). Vice City Stories PC problems that aren't
about GTA Stories or mods can also go to [gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp).

## Docs

[Player's guide](docs/PLAYERS_GUIDE.md) · [Manual install](docs/MANUAL_INSTALL.md) · [Android](docs/ANDROID.md) ·
[iPhone / iPad](docs/IOS.md) · [Launcher](docs/LAUNCHER.md) · [Releasing](docs/RELEASING.md) ·
[Contributing](CONTRIBUTING.md)

## Credits

- **[gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp)**: the Vice City Stories recompilation this
  project is built on. Thank you! ([their README](docs/UPSTREAM_README.md))
- **[PS2Recomp](https://github.com/ran-j/PS2Recomp)** by ran-j (GPL-3.0): the PS2 recompiler and runtime
  ([our patches](docs/PS2RECOMP_PATCHES.md)).
- The GTA modding community's file-format references ([gtamods.com](https://gtamods.com)).
- Mods shown: *Ferrari 458 Italia - Undercover Cop* by N4SPEED and others by their authors, used only to test the converter.
- Libraries: FFmpeg, SDL3, volk, Vulkan Memory Allocator, Dear ImGui, sse2neon, FreeType, libadrenotools; frame generation
  from [Eden](https://git.eden-emu.dev/eden-emu/eden) / [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) (`Lossless.dll`
  not included: bring your own).

## Legal

Unofficial fan project, not affiliated with or endorsed by Rockstar Games or Take-Two Interactive. Grand Theft Auto and
all game content belong to them. You bring your own legally obtained disc; nothing from the games is distributed here.
Licence: **GPL-3.0** ([LICENSE](LICENSE)).

**AI assistance:** I use Claude (Anthropic's AI assistant, through Claude Code) to help write and review code and docs.
I read and test what it produces, and the decisions are mine.
