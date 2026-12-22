# GTA Stories on iPhone and iPad

One app for Vice City Stories and Liberty City Stories, made from your own discs. What is the same for every game (signing, free and
paid Apple IDs, the memory limits, the files in Documents, the game pack's format) is in `IOS.md`; this page has what is Stories' own.

## One app, two games

`GTAStoriesRecompiled.app` is built without any game code. Each game's code, recompiled from your disc, is a pack in its `Frameworks/`
(`librecomp_game_vcs.dylib`, `librecomp_game_lcs.dylib`), and the app may hold one or both. You choose the game in the app; only that
one is loaded, so the two never meet in one process. Playing both cities at once is not possible here.

- **Never share the app with a pack inside, a pack, or the personal `.ipa`.** Only the shell may be given to others.
- Interface number and headers hash: `games/stories/src/android/game_abi.h`, the same as Android's game library.

## Building

```sh
python3 games/stories/tools/ios.py setup                    # Xcode, your signing identity, a profile, the device; says what to fix
python3 games/stories/tools/ios.py provision                # once: lets Xcode make the app's provisioning profile
python3 games/stories/tools/ios.py build "<VCS>.iso" "<LCS>.iso"   # signed app; one disc is enough
python3 games/stories/tools/ios.py install
python3 games/stories/tools/ios.py ipa --game vcs           # the same without a signature, as an .ipa for a sideload tool
python3 games/stories/tools/ios.py pack --game vcs          # only your pack, to put into the shell
python3 games/stories/tools/ios.py shell                    # the app without game code; refused when any is found inside
python3 games/stories/tools/ios.py insert --shell SHELL.ipa "<disc>.iso"   # your game put into that shell: no Mac, no Xcode
```

Everything is written to `build/stories/ios/`. Without discs, `build` takes the games whose recompiled code (`generated-vcs/`,
`generated-lcs/`) is there. `--opt quick` leaves out link-time optimisation. The tool is a thin one over `tools/ios.py`.

The bundle id is `io.github.batinium.gtastories.<your team id>`, as in every version, so an update keeps your saves.

## For the launcher

The commands, events and error codes are `tools/ios.py`'s (`IOS.md`), with the prefix `@vcs`. What differs:

| Command | Differs in |
|---|---|
| `setup` | the ok event also has `generated: {vcs: bool, lcs: bool}`; a game without recompiled code is no problem, `build` makes it |
| `build [DISC ...] [--game vcs\|lcs\|both]` | stages `recompile` (a game that needs it), `configure`, `build`, `configure-game`, `build-game` (each game), `package`, `sign`; progress starts again at each stage; the ok event has `games` |
| `provision`, `pack` | only here |
| `insert --shell FILE.ipa [DISC ...] [--out FILE]` | any computer. Stages `recompile`, `pack-<game>` (with progress), `ipa`; the ok event has `path`, `size`. The other game goes in too when its code was made before and is current |
| `push-disc ISO [--game vcs\|lcs]` | the disc is named for its game in Documents |

More error codes: `disc_not_found`, `wrong_disc`, `recompiler_failed`, `ios_locked`, `not_a_shell`, `cpu_too_new`, `no_app_file`, `app_file`.
`games/stories/tools/ios_check.py` checks all this against a made-up Xcode.

## In the app

- **Launcher** (`games/stories/src/ios/ios_launcher.mm`): a small UIKit screen of its own, until the shared launcher knows two games in one
  app. A switch for the game, its disc (picked in place, or found in Documents), and Play. A game without a pack says so.
- **Controls, menus, settings, trainer, orientation**: the shared ones, as on Android. The app starts in landscape; Settings > Display >
  Orientation changes it.
- **Files**: `vcs.ini`, `env.txt`, `logs/` in Documents; saves in Library/Application Support/GTAStoriesRecomp/`VCS` or `LCS`; each
  disc's bookmark is `disc-<game>.bookmark` there.
- **Test switches** in Documents/`env.txt`: `VCS_IOS_AUTOPLAY=1` presses Play, `VCS_IOS_GAME=vcs|lcs` picks the game, `VCS_IOS_DISC=<name>`
  skips the launcher.

## What is verified

- 2026-12-21, iOS 26.5 simulator (iPhone 17 Pro): the app with a Liberty City pack from `tools/ios_pack.py` (plain LLVM, no Xcode files)
  loads it, plays the films and runs the opening scene. The device pack is the same file from Windows, Linux and a Mac. **Not run**: a
  pack made this way on a real iPhone or iPad.
- 2026-12-21: the shell and both packs for the A9 have no instruction an ARMv8.0 chip lacks; `insert` with both cities gives a 33 MB `.ipa`
  (on the Mac; the parts were run on Windows and Linux by themselves).
- 2026-12-21: the shell, a Vice City pack and the personal `.ipa` build with Xcode for the device, unsigned. Every symbol the pack leaves
  open is one the stripped shell exports or one of `libSystem` / `libc++`. **Not run**: this version has not been started on a device.
- 2026-12-03, iPad Pro 13" M4, a probe app: `dlopen` of a library in `Frameworks/`, signed by the same identity, with its open symbols
  found in the app and shared inline variables joined, works with the memory entitlements.
- 2026-12-03, the iPad, the version before: with every orientation allowed the game's window turned to portrait by itself. The shared
  code now corrects SDL's view on iPad; whether that was the cause here is not checked.
- Never tried: an iPhone, a free Apple ID, a sideload tool.
