<h1 align="center">GTA Stories Recompiled</h1>

<p align="center"><img src="docs/media/stories/hero_portland_sunset.jpg" alt="Liberty City Stories: Portland at sunset, 1000% draw distance"></p>

<p align="center"><b>Liberty City Stories and Vice City Stories, recompiled from PS2 to run natively on<br>
Windows · macOS · Linux · Android · iPhone / iPad</b></p>

<p align="center"><a href="https://batinium.github.io/gta-sa-ps2-recompiled/discord.html"><b>Discord</b></a> · <a href="https://youtu.be/OvINqoUC0Uo"><b>Trailer</b></a> · <a href="https://github.com/batinium/gta-stories-recompiled/releases/latest"><b>Download</b></a></p>

<p align="center"><a href="https://recomplauncher.com/game/gta-stories-recompiled"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

> **Bring your own disc.** You need a PS2 disc image (`.iso`, USA) of **Liberty City Stories** (`SLUS-21423`), **Vice City
> Stories** (`SLUS-21590`) or both. PSP versions don't work.
> This project ships no disc image, no game code and no game assets, and does not help you get them.

> [!TIP]
> **New in 0.3.4:** save and load anywhere in both games, a steady minimap, touch driving fixed, 60 fps that stays at 60,
> and RecompLauncher updates again.
> [Download](https://github.com/batinium/gta-stories-recompiled/releases/latest)

## What is this?

The PlayStation 2 versions of Liberty City Stories and Vice City Stories, turned into native programs. It is not an emulator:
the games' own code is translated into C++ and compiled for your machine, from your own disc. It is built on gothamor's
[gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp), the Vice City Stories recompilation.

It is playable. Liberty City Stories' free roam and all 76 missions start and run. Expect bugs and keep copies of your saves.

<p align="center"><a href="https://youtu.be/OvINqoUC0Uo"><img src="https://img.youtube.com/vi/OvINqoUC0Uo/maxresdefault.jpg" alt="GTA Stories Recompiled trailer" width="640"></a><br>
<a href="https://youtu.be/OvINqoUC0Uo">Watch the trailer</a></p>

## What it adds

- **Both games** in one launcher: Liberty City Stories and Vice City Stories, PS2 USA.
- **Better than the PS2:** up to 1000% draw distance, more traffic, higher resolution, MSAA, widescreen, up to 240 fps.
- **Keyboard, mouse and gamepad** ([Controls](games/stories/docs/CONTROLS.md)), in-game settings (F2), a [trainer](games/stories/docs/TRAINER.md) (F5) and a
  free camera (F6).
- **Mods** from GTA III, Vice City and San Andreas: cars, bikes, weapons, handling, sounds, text.
- **GTA Stories** (experimental): both cities in one world, joined by a bridge.
- **Phones and tablets:** Android and iPhone / iPad, with on-screen controls.

| Draw distance 100% vs 1000% | 4:3 vs 16:9 |
|---|---|
| ![Portland at 100% and 1000% draw distance](docs/media/stories/drawdist_portland.jpg) | ![The same scene in 4:3 and in 16:9](docs/media/stories/widescreen.jpg) |

## Get playing

**Use a game launcher?** Get it on [RecompLauncher](https://recomplauncher.com/game/gta-stories-recompiled): pick your disc there
and it sets everything up. Or do it yourself:

**PC and Mac**

1. Download `GTA-Stories-Recompiled-<version>-source.zip` from the
   [Releases page](https://github.com/batinium/gta-stories-recompiled/releases/latest) and unpack it into a short folder
   (for example `C:\gta` or `~/gta`, about 4 GB free).
2. Run **`start-windows.bat`** (Windows) or **`./start.sh`** (macOS, Linux). It sets itself up, installs what is missing
   and builds your launcher.
3. Pick your `.iso` and press **Play**. The first time, the launcher builds the game from your disc.

Updates: **Settings > Updates** in the launcher, or `start-windows.bat update` / `./start.sh update`.

**Android**

1. Install the `-android.apk` from [Releases](https://github.com/batinium/gta-stories-recompiled/releases/latest) (no game
   inside), or build and sign your own with the launcher on your PC or Mac (**Mobile** page).
2. Make the game pack from your disc: in the app (**Build on this phone**), or with the launcher on your PC or Mac (**Mobile** page).

Needs Android 10 or newer, 64-bit, with Vulkan 1.3.

**iPhone / iPad**

On a Mac with Xcode, the launcher's **Mobile** page builds one app for both games from your discs and installs it with your
own Apple ID. Experimental: [iPhone / iPad](games/stories/docs/IOS.md).

Blocked network or antivirus warning? See [Manual install](games/stories/docs/MANUAL_INSTALL.md). Step by step:
[Player's guide](games/stories/docs/PLAYERS_GUIDE.md).

| The launcher | Game settings |
|---|---|
| ![The launcher home screen](docs/media/stories/launcher_home.jpg) | ![The launcher game settings screen](docs/media/stories/launcher_world.jpg) |

<p align="center"><img src="games/stories/docs/images/android/android_vcs.jpg" alt="Vice City Stories on an Android phone" width="480"></p>

## GTA Stories: both cities in one world

A bridge joins Portland's east shore to Vice City's airport road. Cross by bridge, boat or air, and your car, money,
health, armour and weapons come with you. Needs both discs and both games built; Windows for now.
[More about it](games/stories/docs/STORIES.md).

![Vice City on the horizon, seen from Portland Docks](docs/media/stories/stories_docks.jpg)

## Controls

Keyboard, mouse and a gamepad can be mixed. **F2** opens the settings, **F5** the trainer, **F6** the free camera. Every
binding can be changed in the settings, on the **Keyboard** and **Gamepad** pages. The default keys and free aim:
[Controls](games/stories/docs/CONTROLS.md).

## Mods

Drop a `.zip`, `.rar`, `.7z` or folder onto the launcher's **Mods** screen, pick the slot it replaces and switch it on. No
PS2 tools or ISO patching. Vehicles, weapons, handling, sounds and text work; `.asi` / `.dll` plugins, collision and
animations don't. [Details](games/stories/docs/LCS.md).

![Stock Banshee next to a Ferrari 458 car mod in Liberty City Stories](docs/media/stories/mod_real_ferrari.jpg)

## Help and feedback

- **Something broke?** [Open an issue](https://github.com/batinium/gta-stories-recompiled/issues). Attach the launcher's
  **Help > Make a report** zip or, when `start-windows.bat` / `./start.sh` stops before there is a launcher, the
  `setup-report.txt` it writes. Both hide your user name, home folder and disc path; nothing is sent.
- Vice City Stories PC problems that aren't about GTA Stories or mods can also go to
  [gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp).
- **Questions and ideas:** [Discussions](https://github.com/batinium/gta-stories-recompiled/discussions).
- **Chat, help and screenshots:** [Discord](https://batinium.github.io/gta-sa-ps2-recompiled/discord.html). Bugs go to GitHub,
  they get lost in a chat.
- Never attach or ask for disc images, game files or builds made from them.

## Documentation

[Player's guide](games/stories/docs/PLAYERS_GUIDE.md) · [Manual install](games/stories/docs/MANUAL_INSTALL.md) · [Android](games/stories/docs/ANDROID.md) ·
[iPhone / iPad](games/stories/docs/IOS.md) · [Launcher](games/stories/docs/LAUNCHER.md) · [Releasing](games/stories/docs/RELEASING.md) ·
[Debugging](games/stories/docs/DEBUGGING.md) · [Contributing](CONTRIBUTING.md). Every page: [the documentation index](docs/README.md).

## Credits and licence

- **[gothamor/gta-vcs-recomp](https://github.com/gothamor/gta-vcs-recomp)**: the Vice City Stories recompilation this
  project is built on. Thank you! ([their README](games/stories/docs/UPSTREAM_README.md))
- **[PS2Recomp](https://github.com/ran-j/PS2Recomp)** by ran-j (GPL-3.0): the PS2 recompiler and runtime
  ([our patches](docs/PS2RECOMP_PATCHES.md)).
- The GTA modding community's file-format references ([gtamods.com](https://gtamods.com)).
- Mods shown: *Ferrari 458 Italia - Undercover Cop* by N4SPEED and others by their authors, used only to test the converter.
- Libraries: FFmpeg, SDL3, volk, Vulkan Memory Allocator, Dear ImGui, sse2neon, FreeType, libadrenotools. The full list is in
  [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md).

Licensed under **GPL-3.0** ([LICENSE](LICENSE)). Unofficial fan project, not affiliated with or endorsed by Rockstar
Games or Take-Two Interactive. Grand Theft Auto and all game content belong to them. You bring your own legally obtained
disc; nothing from the games is distributed here.

## Contributing

Want to help? Start with [Contributing](CONTRIBUTING.md): small pull requests, one topic each, and no game files.

## Use of AI

I use Claude (Anthropic's AI assistant, through Claude Code) to help write and review code and docs. I read and test what it
produces, and the decisions are mine.
