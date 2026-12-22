# The launcher

GTA Stories uses the project's one launcher (`launcher/`, docs/LAUNCHER.md) with a face and a part of
its own. Everything in that file holds here too, unless it names a page only San Andreas has: the look, the languages, saves, game
settings, reports and logs, manual setup, updates, the command line. This file has what is Stories' own.

```sh
python3 games/stories/stories.py launcher     # GTAStoriesLauncher in the repository root (.app on a Mac, .exe on Windows)
```

Players run `start-windows.bat` or `./start.sh`, which do the same and start it. No disc is needed to build it.

| File | What |
|---|---|
| `games/stories/launcher/game.h` | the descriptor: two titles with a disc each, their names, build and data folders, the update source |
| `games/stories/launcher/stories_part.*` | what only Stories has: the GTA Stories tab's settings, the packs made before Play, the build type |
| `games/stories/launcher/screens/` | the tab, the Mods page, the pictures behind Home and the name (all drawn in code) |
| `games/stories/launcher/icon.py` | the icon (our own drawing) |

A new page, a fix or a speed-up that another game could use goes into `launcher/`, not here.

## Three tabs

- **Liberty City Stories** and **Vice City Stories**: a disc, a game, saves and game settings each. The colours and the picture follow
  the city. The first disc found or chosen decides which tab opens at the first start; later it is the last one used (`game=` in
  `build/stories/launcher.ini`). A disc of the other city chosen here goes to its own tab.
- **GTA Stories**: both cities as one world (experimental, [STORIES.md](STORIES.md)). It shows both discs, builds what is missing one
  city after the other, makes the packs that come from your own discs before Play, and has the choices of that mode: who you play as,
  the border during a mission, Vice City's saves on their own card, one window for both.

Play starts the city's program with the disc named in its `vcs.ini`; a slot on the Saves page starts from that save. The settings are
in `vcs.ini` next to each program (`build/stories/vcs.ini`, `build/stories/lcs/vcs.ini`), the saves in `GTAStoriesRecomp/VCS` and `/LCS`.
Settings > Your data can keep `GTAStoriesRecomp` somewhere else (`tools/data_dir.py`: it copies, and deletes nothing).

An install of 0.3.4 or older that was updated in place had its settings in `build/` and `build/lcs/`. The first tool that runs copies
`vcs.ini`, `env.txt`, `launcher.ini` and the chosen build folder's name to the new places and leaves the old files alone
(`games/stories/tools/toolchain.py`).

**Settings > Build type**: *Normal* (link-time optimisation), *Quick to build* and *Fastest game* (also trained by a background run
of Vice City Stories). The next build uses it.

## Mods

The page runs `games/stories/tools/mods.py`: a zip, folder or single file for a car, a weapon or how one drives and fires. Pick the
slot it replaces, switch it on, and choose between two mods that change the same thing. The game reads the changes at its next start.

## Mobile

The page builds the phone app, makes a city's game pack and puts both on a connected phone, as for the other games
(docs/LAUNCHER.md). `games/stories/tools/android.py`, `ios.py` and `phone.py` do the same from a terminal
([ANDROID.md](ANDROID.md), [IOS.md](IOS.md)). On the phone the same launcher runs inside the app, with the city chosen at the top of Play.

## The release files (decisions 2026-12-01 and 2026-12-03)

Antivirus flags the unsigned prebuilt exe and the project files no vendor forms, so Windows players get **no prebuilt
program** (the one built file a release may carry is the optional Android APK, below):

| File | What | Who |
|---|---|---|
| `...-source.zip` | the source only, `"platform": "source"`; `tools/package_source.py` | every PC player: Windows runs `start-windows.bat`, macOS / Linux `./start.sh`, which build their own launcher; and updates of every source install (it is what `games/stories/tools/update.py` downloads) |
| `...-recomplauncher.zip` | the same bytes under another name, written by the same command | RecompLauncher on Windows, which never installs a file with `source` in its name ([RELEASING.md](RELEASING.md)) |
| `...-macOS-arm64.zip` | the same bytes under a third name | RecompLauncher on a Mac (its developer hub wants one file per system) |

The other packages the tools can make (San Andreas' own, `tools/package_bundle.py` and `tools/package_appimage.py`) hold the same source
and no built program of ours: `...-macOS.zip` and `...-Windows-x64.zip` bring the libraries (Windows: Python too) along,
`...-Linux-x64.AppImage` brings a compiler. A release does not have them unless its notes say so ([RELEASING.md](RELEASING.md)).
The old Windows bundle `...-windows-source.zip` (0.3.3) is gone; folders made from one keep updating from the `-source.zip`. On
Windows, `start-windows.bat` in a plain source folder offers Python 3.12 through winget and downloads the libraries; it needs no git
(run on Windows 11 on 2026-12-21 with a Python, without git, CMake or Visual Studio in sight; the winget offer itself is untested).
Blocked networks: [MANUAL_INSTALL.md](MANUAL_INSTALL.md), `games/stories/tools/offline_kit.py`.

There is no DMG and no iPhone app: macOS and Linux players run `./start.sh` from the `-source.zip`, and iPhone
players build their own app with `games/stories/tools/ios.py` ([IOS.md](IOS.md)). **Android:** a release may carry one
optional second file, `GTA-Stories-Recompiled-<v>-android.apk` (+ `.sha256`): runtime only, no game code, signed with the
maintainer's key (decision 2026-12-03), attached by hand and installed by hand; **the launcher and `games/stories/tools/update.py` never
download it**, and no package tool makes it (RELEASING.md). Android players may also build their own app with
`games/stories/tools/android.py` ([ANDROID.md](ANDROID.md)). The old `-x86_64.AppImage`, `-macos-arm64.dmg` and `-windows.zip` are legacy: no longer made. Details and the per-release checklist: [RELEASING.md](RELEASING.md).

## The tools (all usable without the launcher)

| Command | What |
|---|---|
| `python games/stories/tools/doctor.py [--json] [--iso X] [--game lcs]` | every check and the next step ([lcs] for Liberty City Stories: its disc, generated-lcs/, build/stories/lcs/lcs.exe) |
| `python tools/build_dir.py [check PATH / set PATH / reset]` | where the game is built. PATH: a new or empty folder is used as it is, a build folder made before is used again, any other folder gets a `VCS-build` folder inside; refused inside the source folder (other than `build\`), on a file, at the top of a drive, where it can't be made or written (tried for real: the top of C: allows folders, not files). Kept in `.vcs-build-dir` (git-ignored; `VCS_BUILD_DIR` for one run); every tool follows it through `toolchain.BUILD`, CMake puts vcs.exe at its top (`VCS_GAME_DIR`), `vcs.ini` and `launcher.ini` come along on `set`. The old folder is left as it was. A tree set up from another source folder gets a fresh CMake cache (`toolchain.drop_foreign_cache`). generated-vcs/ stays in the source folder |
| `python games/stories/tools/build.py --recompile-if-needed [ISO] [--progress json]` | recompile only when stale, then build |
| `python games/stories/tools/build.py --launcher` | build the launcher (build/stories/launcher, the exe in the root; no disc) |
| `python games/stories/tools/setup_vs.py status / install [--dry-run]` | Visual Studio Build Tools 2022 + clang: nothing there - Microsoft's bootstrapper (aka.ms, Authenticode-checked: valid and Microsoft's, or it isn't run) with the C++ workload, recommended parts and the clang components; a Visual Studio without clang / CMake - its installer's `modify --add` (the components only: the workload's ID differs between products); clang too old - `update`. Elevated via ShellExecuteEx `runas`; 1223 = declined, 3010 = restart needed |
| `python games/stories/tools/backup.py create / list / restore NAME [--force]` | the card zipped with a manifest of every entry's creation / modification time; restore backs up the current card first, recreates in creation order and puts the times back (SetFileTime); refused while vcs.exe runs |
| `python games/stories/tools/report.py [OUT]` | build logs, the newest four game logs (crash reports included), state files, doctor's JSON, Windows / CPU / GPU names; never the disc, generated code or the card. [fork] Every text is scrubbed (games/stories/tools/scrub.py): home folder `~`, user name `<user>`, disc path `<disc image>` |
| `python tools/setup_report.py --step S [--code N]` | [fork] start-windows.bat / start.sh when the launcher does not build: the first error and last lines of the newest build log, and `setup-report.txt` (doctor, system, the log; scrubbed the same way) to attach to an issue |
| `python games/stories/tools/update.py check / apply [--zip F]` | GitHub's latest release vs RELEASE.json; apply replaces the release's files, removes the ones the new release dropped, keeps build/ and generated-vcs/ and anything added; files in use (the launcher, the running Python) are renamed `*.old` and removed next time, a file held open is tried again for a few seconds; a file it still can't write is skipped and named, `VERSION` / `RELEASE.json` stay the old ones and it fails with `update_incomplete` (the launcher offers the update again; issue 66); checks the `.sha256`; in a source install, when no release carries a `-source.zip` yet it says "nothing to update" and exits 0 (not an error); its result says `restart: true` when it put a new release in place (the launcher's Restart button) |
| `python tools/rip_disc.py list / rip E: OUT.iso` | a disc's sectors (the size its ISO 9660 volume gives) to an .iso, retries, then the check |
| `python tools/deps.py list / fetch [DIR] / check [DIR]` | the FetchContent pins read from the CMake files (one list); nlohmann/json from its release archive (0.2 MB instead of a 188 MB clone) |
| `python tools/package_source.py [--ref vX] [--out DIR]` | the release's source archive, its two other names and their `.sha256` files, in `build/stories/dist` |
| `python tools/package_bundle.py macos / windows`, `python tools/package_appimage.py build` | the source with what a build needs, no built program of ours; only in a copy of the source that holds this one game |
| `python games/stories/tools/vcs_disc.py check ISO [--json] [--any]` | the disc check, for scripts (`--any`: either known game, `KNOWN_GAMES`; the result's `game` names it) |
| `python games/stories/tools/backup.py --game lcs list` | [lcs] the same backups for Liberty City Stories' card (`GTAStoriesRecomp\LCS`); `list` also gives the save slots on the card (`saves`) |

## Updating a source install

A folder unpacked from the release's own `GTA-Stories-Recompiled-<version>-source.zip` (made by
`python3 tools/package_source.py`: the tracked files at the tag, `VERSION`, and `RELEASE.json` with
`"platform": "source"` and the file list; no `python/`, `deps/` or program) or from an old Windows
`...-windows-source.zip` (0.3.3: the same plus `python/` and `deps/`, `"platform": "windows-source"`) updates itself with `start-windows.bat update` / `./start.sh update`. The bundle updates from the plain `-source.zip` asset, never from the `-windows-source.zip` (`latest()` skips
it although its name ends in `-source.zip`). `games/stories/tools/update.py` reads
`RELEASE.json` (a git clone has `.git` and no such file: it keeps "update with git pull"), asks GitHub for the highest
version that has a `-source.zip` asset, and `apply` downloads it. The release's `.sha256` asset is required: with none, or an
empty or malformed one, nothing is changed. The archive is unpacked into `build/stories/update/stage` with every path checked
(no absolute path, `..`, link, other top folder, or file `RELEASE.json` doesn't list), changed files are copied over with
the old ones kept aside (and put back if anything fails), and only then are files the old release listed and the new one
doesn't removed. Never touched: `build/`, `generated-vcs/`, `generated-lcs/`, `deps/`, `python/`, the bundle's
`THIRD_PARTY_LICENSES.txt` (their licences; the `-source.zip` has none), `.vcs-build-dir`, `launcher.ini`, disc images, the launcher program the player built, and any file in neither release's list. A bundle stays
`"platform": "windows-source"` after an update. Then the bundled libraries are checked against the new source's pins
(`tools/deps.py check`): when `deps/` is stale the update says "start-windows.bat will fetch the missing libraries (that
needs git, which it offers to install)" and `start-windows.bat` does fetch them (`tools/deps.py fetch`) before the build,
instead of a build that fails (event `deps_stale=true`). By hand:
`python games/stories/tools/update.py apply --zip FILE --sha256 HEX` (`--no-checksum` for an archive you made yourself).
RecompLauncher's mode still refuses first.

The launcher itself updates as San Andreas' does: **Settings > Updates** shows the new release, downloads its source, checks it,
swaps it in, rebuilds the launcher and starts it again; the version before stays next to the folder and is put back when the build
fails (Updating from GitHub). For its checksum to be known, the release notes need a
`sha256 (source tarball): <hex>` line; the zip's `.sha256` file is not the tarball's, and without the line the launcher asks first.

## A separate app from upstream's (2026-11-18)

GTA Stories Recompiled shares no installation, data or update channel with upstream's Vice City Stories port (gothamor/gta-vcs-recomp), so both can be installed side by side:

| What | Ours | Upstream's |
|---|---|---|
| Data folder | `GTAStoriesRecomp/VCS` and `GTAStoriesRecomp/LCS` under %LOCALAPPDATA% / ~/Library/Application Support / $XDG_DATA_HOME | `VCSRecomp` |
| Install folder (old AppImage / dmg installs; a source install builds in its own folder) | `GTAStoriesRecomp/install` | `VCSRecomp/install` |
| macOS bundle id | `io.github.batinium.gtastories.launcher` | `io.github.gothamor.vcs-launcher` |
| Linux desktop entry / Wayland app id | `gta-stories-launcher` | `gta-vcs-launcher` |
| Release files | `GTA-Stories-Recompiled-<v>-source.zip` (+ optional `-android.apk`; the old `-windows-source.zip`, `-x86_64.AppImage` / `-macos-arm64.dmg` are legacy) | `VCS-Recomp-<v>-...` |
| Updates from | `batinium/gta-stories-recompiled` | `gothamor/gta-vcs-recomp` |

The updater's repository is the constant `RELEASE_REPOSITORY` in games/stories/tools/toolchain.py (`tools/package_source.py` writes the repository into RELEASE.json; update.py uses the constant, refuses a RELEASE.json naming another repository, and takes only assets named `GTA-Stories-Recompiled-*` (or the earlier `GTA-Stories-Recomp-*`)). Android is its own app (`com.batinium.gtastories`) and updates from this repository's `android-v*` releases.

## RecompLauncher (recomplauncher.com)

`recomplauncher.json` (repository root, so at the top of the `-source.zip`; checked by `tools/package_source.py`, which stops when it is missing or not JSON; one file for Windows, macOS and Linux) tells RecompLauncher how to set up and start the game. The player picks a Liberty City Stories (SLUS_214.23) and/or Vice City Stories (SLUS_215.90) disc; RecompLauncher then runs:

- **Setup:** the first `prepare.program` entry that is a file in the install folder (RecompLauncher never looks on the PATH): `games\stories\tools\prepare.cmd` on Windows (`py -3 -I games\stories\tools\prepare.py --lcs-iso=X --vcs-iso=Y`, else `python -I ...`), `games/stories/tools/prepare.sh` on macOS and Linux (`python3 -I games/stories/tools/prepare.py ...`; on a Mac it first checks Apple's Command Line Tools). The Windows entry is written with a backslash so it exists only on Windows: as `games/stories/tools/prepare.cmd` Linux would find it and run it through Proton. So a RecompLauncher player needs Python 3.8+ and git installed (on a Mac, the Command Line Tools); until 2026-12-03 the entry was a bare `py`, which RecompLauncher would not have found, and before that the bundle's `python/python.exe`. The source archive has no launcher yet; `GTAStoriesLauncher --prepare ...` does the same where one exists - no window, no questions: games/stories/tools/prepare.py first builds the launcher (`games/stories/tools/build.py --launcher`) when the launcher (`GTAStoriesLauncher.exe`, `GTAStoriesLauncher.app` on a Mac, `GTAStoriesLauncher` on Linux) is missing or older than `launcher/` and `games/stories/launcher/` (also when no disc was chosen: the launcher is built, then the run ends with "No disc was chosen." and a non-zero exit), then checks each disc, skips a game whose build is current, else runs `games/stories/tools/build.py --game G --recompile-if-needed ISO --progress json` and turns its `@vcs` events into `progress 0.4 Text` lines (one at least every 45 s). Success is exit 0 and `{data}/prepare-done.json` (the marker: removed at the start, written last); `progress 1 Already built` when nothing needed building. A failure exits 1 with the reason in plain words as the last lines. The game builds in `build/stories/` inside the install folder. `prepare.done` is the marker alone (the launcher's name differs per system; prepare.py writes the marker only once the launcher and the games are built). Not yet tried with a real RecompLauncher on any system; run by hand with the bundle's Python from the 0.3.3 bundle on Windows (2026-12-01) it built both games and wrote the marker ([RELEASING.md](RELEASING.md#recomplauncher)). Test: `python3 games/stories/tools/prepare_check.py` (a fake build, no disc or compiler; also checks which wrapper this system runs).
- **Play:** `GTAStoriesLauncher.exe --play --game lcs|vcs --iso=X` (the command line takes `--name=value` as well as `--name value`); `start.program` also lists `GTAStoriesLauncher.app` (on a Mac RecompLauncher runs the program its Info.plist names) and `GTAStoriesLauncher` for Linux.
- **Saves and data:** with `RECOMPLAUNCHER_DATA` set (RecompLauncher's `{data}`, `recompdata` in the install folder) the game, backup.py, the Stories tools and the launcher use `{data}/VCS` and `{data}/LCS` instead of `%LOCALAPPDATA%\GTAStoriesRecomp` (`VCS_DATA_DIR` still wins). Unset, nothing changes.
- **Saves from 0.3.2 and older** (in the player's own data folder) are copied into `{data}` by the setup step while the card there is empty; the originals stay.
- **No self-update:** with `RECOMPLAUNCHER=1` (set by RecompLauncher for the game and the setup step) `canUpdate()` is false: no check at start, no Check now / Update now (Settings says "RecompLauncher keeps this up to date."), `update.py check` answers "no newer release" and `update.py apply` refuses, on every platform.
