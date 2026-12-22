# Releasing

How a release of GTA Stories Recompiled is made, what is in it, and which lines installed copies read. The maintainer makes the release
page; nothing here posts or uploads by itself. The notes start from [releases/TEMPLATE.md](releases/TEMPLATE.md), and the notes of older
releases are in [releases/](releases/).

## What a release contains

The same kinds of files as San Andreas' releases. None of them holds game code or anything from the discs, and none but the Android app holds
a built program of ours: every player's computer builds the game from their own discs.

| File (`GTA-Stories-Recompiled-<version>-...`) | Made by | For whom |
|---|---|---|
| `Windows-x64.zip` | `python3 tools/package_bundle.py windows` | Windows: the source with the libraries and Python; `start-windows.bat` builds the launcher |
| `macOS.zip` | `python3 tools/package_bundle.py macos` | Mac: the source with the libraries; `./start.sh` or `Start setup.command` |
| `Linux-x64.AppImage`, `Linux-arm64.AppImage` | `python3 tools/package_appimage.py build`, on Linux | Linux and Steam Deck: the source with a compiler |
| `source.zip` | `python3 tools/package_source.py` | **every installed copy updates from it**, and any system can start from it. In every release |
| `recomplauncher.zip`, `macOS-arm64.zip` | the same command: the same bytes under two more names | RecompLauncher's Windows and Mac rows (below) |
| `android.apk` | `python3 games/stories/tools/android.py build --release` with the project's key | Android: the app alone, without a game |

Each file has a `<file>.sha256` next to it (`<digest>  <file name>`): **attach them too, unchanged**. A source install refuses an update without one.

- Try every package on its system before it goes into a release. The first four are new after 0.3.4.
- Packages are made in a copy of the source that holds this one game (the public repository).
- Never in a release: a personal Android build or an iPhone app with a game in it, a built Windows program, a `.dmg`, a file whose name ends in
  `-windows.zip` (0.3.2's updater would take it for its own and lose its launcher), `Lossless.dll`, GPU drivers, keys.
- A release without a new APK is fine for small fixes: say in the notes that the Android app is unchanged.

## What installed copies read

| Who | Reads | Without it |
|---|---|---|
| Source installs (`start-windows.bat update`, `./start.sh update`: `games/stories/tools/update.py`) | the highest `vX.Y.Z` release that is no draft and no pre-release and has a `-source.zip`, and that file's `.sha256` | the release is not seen, or the update is refused and nothing changes |
| The launcher's Settings > Updates | the notes' line `SHA256 (source tarball): <64 hex>`: the digest of GitHub's own tarball of the tag, so it is added after publishing | the launcher asks before it installs without a checksum |
| The Android app after 0.3.4 | the same release and `.apk`, and in the notes `Pack interface: <16 hex>` (docs/RELEASING.md) | players are not told whether their game packs still fit |
| The Android app of 0.3.4 and older | the first `.apk` of a `vX.Y.Z` release, and in the notes, each on a line of its own: `sha256: <64 hex>` of the APK, `game-abi: 3` (every number but theirs says that the pack has to be made again), and `build: <N>` when `games/stories/BUILD_NUMBER` is above 1 | only the size is checked; players are not told that they need new game packs |

- The APK has two lines: `sha256: <hex>  <file name>`, so no launcher takes it for the source's, and the bare `sha256: <hex>`. Nothing may follow
  the digest on the bare one. `APK sha256: ...` does not match.
- A phone is only offered a higher version code (from `VERSION` and `BUILD_NUMBER`). Phones on 0.3.3 and older look for `android-v...` tags
  only: their players install a newer APK by hand once.
- Old prebuilt installs (a Windows program, a DMG, an old AppImage) are told how to move to a source install, nothing is downloaded for them.

## The Android app

- The runtime alone, with no game code: the build refuses otherwise and `games/stories/tools/prepublish_check.py --apk` checks it again.
- Always signed with the project's release key (certificate SHA-256 `3b2bc668caec71674cad65dc0502446aa403b2d355ab86663a3d709bfa2bb73f`). Android
  refuses an update signed with another key, so a new key would cut off everyone who has the app.
- Players compare the checksum, open the file and allow "Install unknown apps" once. Play Protect may warn about an unknown developer: what to
  do then is the player's choice. Never tell anyone to turn Play Protect or an antivirus off, and send no forms to their makers.
- `recompa.json` for the [Recompa catalog](https://recompa.app/sdk/) is inside the APK's assets. After an edit:
  `check-jsonschema --schemafile https://recompa.app/schema/recompa.json games/stories/android/assets/recompa.json`.

## RecompLauncher

- It never installs a file with `source` in its name, and its developer hub assigns one file per system: Windows `-recomplauncher.zip`, Mac
  `-macOS-arm64.zip`, Android the APK. Linux has no row until the AppImage was tried there: a plain zip has no compiler in it.
- `recomplauncher.json` at the top of the source describes the setup. It starts `games\stories\tools\prepare.cmd` on Windows (written with
  backslashes on purpose: on other systems that is a file that does not exist) and `games/stories/tools/prepare.sh` elsewhere. Keep the second
  one's executable bit and the first one's CRLF line ends. Both run `prepare.py`, which builds the launcher and the games and only then writes
  `{data}/prepare-done.json`.
- Its settings rows write `display.*` into `{install}/build/vcs.ini` and `{install}/build/lcs/vcs.ini`: keep the choices in step with the game.
- Only the file inside a published release counts. After an edit: `check-jsonschema --schemafile
  https://recomplauncher.com/schema/recomplauncher.json recomplauncher.json`.
- Checked by reading its source (2026-12-20) and by running the setup by hand as it does it, on macOS. A real run of RecompLauncher on Windows
  and on Linux is still open.

## In order

1. `games/stories/VERSION` has the new number, `games/stories/BUILD_NUMBER` is 1 again. Everything is committed.
2. The export to the public repository is made and checked; the packages and the source archive are made from it, the APK is built and signed.
3. Every package was tried on its system, the APK on a phone over the last release: saves, settings, discs and mods stay.
4. The notes: short, for players, with issue numbers, known problems and what was not tested. Checksums and VirusTotal links of all files.
5. The maintainer uploads the files to VirusTotal, pushes the export and makes the release as a draft, looks at it and publishes it. The tag
   is `v<VERSION>`. Then the source tarball's line is added to the notes.
6. Check like a player: download one file, compare its checksum, set it up; run `update` in an older copy; look for the update on a phone.

One or two engines with a generic machine-learning name are normal for a new unsigned program. Files are never packed or disguised to avoid
a detection, and every download our tools make is pinned to a checksum or a tag. How players deal with a blocked file:
[MANUAL_INSTALL.md](MANUAL_INSTALL.md).
