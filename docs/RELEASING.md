# Releasing

How a release of GTA Stories Recompiled is made and what must be in it. The notes for each release are kept in
[releases/](releases/); start a new one from [releases/TEMPLATE.md](releases/TEMPLATE.md).

Nothing here is automatic on GitHub's side: a person makes the release page, writes the notes and pastes the checksums.
No script or tool of this project posts text to GitHub. `.github/workflows/launcher.yml` builds and self-tests only (its upstream `publish` job was removed 2026-12-01); the release page and its files are made by hand.

## What a release contains (decisions 2026-12-01 and 2026-12-03)

**A release is ONE source archive and its checksum, for every PC system (since 0.3.4 attached under a second name too, for
RecompLauncher), plus one optional file: the Android APK (decision 2026-12-03).** The Windows bundle (`-windows-source.zip`, about 100 MB with its own Python and libraries) is no longer a
release file (decision 2026-12-03): people do their own thing with the source, and the bundle only inflated the download.
Antivirus engines flag unsigned built programs (the Windows exe, and Play Protect flags an unknown APK), and the project does
not file vendor forms, so **the project shares no built program, with one exception: a runtime-only, release-signed Android
APK**, because most Android players install an APK directly. No macOS DMG, no Linux AppImage, no iPhone / iPad app or `.ipa`
(it carries game code: never), no prebuilt Windows exe or zip. Everywhere else players build their own.

| Asset | Made by | For whom | Required |
|---|---|---|---|
| `GTA-Stories-Recompiled-<version>-source.zip` + `.sha256` | `python3 tools/release.py --platform source` | **Every PC player:** Windows (`start-windows.bat`), macOS and Linux (`./start.sh`) build their own launcher from it, and every source install **updates** from it (an old Windows bundle folder included, which keeps its `python/` and `deps/`) | Yes, in every release |
| `GTA-Stories-Recompiled-<version>-recomplauncher.zip` + `.sha256` | The same command writes it: the same bytes under a second name | **RecompLauncher only** (below). No other player needs it, and no updater takes it | Yes, in every release since 0.3.4 |
| `GTA-Stories-Recompiled-<version>-android.apk` + `.sha256` | `python3 internal/publish.py artifacts --only apk` (the maintainer's machine; it runs `tools/android.py build --release` with the release key and checks the result), or by hand ([ANDROID.md](ANDROID.md) "Making a release") | **Android players** who prefer not to build the app. The app only: **no game code or data** (the build refuses otherwise; `tools/prepublish_check.py --apk` checks it again), signed with the maintainer's own release key. The player still brings their own disc and imports or builds the game library | No: optional. Built, checked and attached by hand; CI never builds or signs it (the key is on the maintainer's machine); `tools/update.py` and the PC launcher never download it |

How players get what is not in the table (the notes say it in one line each, see [releases/TEMPLATE.md](releases/TEMPLATE.md)):

- Windows: `start-windows.bat` from the `-source.zip` (unpacked into a short folder such as `C:\gta`). With no Python on the
  PC it offers Python 3.12 through winget (the window may then have to be closed and the script run again); with no `deps\`
  folder the libraries are fetched with git (offered through winget too); the build downloads the compiler (about 190 MB).
  **That path (a PC without the bundle's Python and libraries) has never been tested on Windows**: the only Windows test
  used the old bundle with Python and git hidden from PATH. Blocked networks: [MANUAL_INSTALL.md](MANUAL_INSTALL.md) and
  `tools/offline_kit.py`. macOS and Linux: `./start.sh` from the `-source.zip`.
- Not a release file: `python3 tools/release.py --platform windows-source` still makes the self-contained Windows folder
  (source + `python/` + `deps/`) for someone who wants one (an offline PC, a test); it is never attached to a release.
- Android: install the release's `-android.apk` (below), or build the app from the launcher's Mobile page
  ([LAUNCHER.md](LAUNCHER.md), [ANDROID.md](ANDROID.md)). iPhone / iPad: the player builds the app on their own Mac
  (Mobile page, `tools/ios.py`, [IOS.md](IOS.md)); no release ever carries an iPhone app.
- **Legacy, not offered:** `tools/release.py` no longer makes the DMG, AppImage or prebuilt `-windows.zip`; their old
  releases stay on GitHub. `tools/update.py` still knows those install kinds only to tell them how to move to a source install.

Older Windows installs made from a `-windows-source.zip` (0.3.3 drafts and tests; `RELEASE.json` says
`"platform": "windows-source"`) keep updating: `tools/update.py` (`latest()`) takes only the plain `-source.zip`, never a
`-windows-source.zip`, and leaves `python/`, `deps/`, `THIRD_PARTY_LICENSES.txt`, `build/` and `generated/` alone; if the
new source needs other libraries than `deps/` has, the update says so and `start-windows.bat` fetches them (it needs git,
which it offers to install).

The release notes **must say that Windows, macOS, Linux and iPhone / iPad have no ready-made app and tell players how to start**: Windows `start-windows.bat`, macOS / Linux `./start.sh` (template paragraphs). A player who looks for `GTAStoriesLauncher.exe` in the zip will not
find one: that is the point. If the release has the APK, the notes say it is runtime only, holds no game code, and that the player adds their own disc.

### The Android APK (optional second file, decision 2026-12-03)

- **What it is:** the runtime shell (launcher, PS2Recomp runtime, our code), built without `generated/`, signed with the
  the project's release key, the same key every earlier release APK was signed with (cert SHA-256 `3b2bc668caec71674cad65dc0502446aa403b2d355ab86663a3d709bfa2bb73f`; the password stays with the maintainer and never goes into the repository, a log or a message). **Never sign a release APK with a newly made key:** Android refuses to update an app signed by another key, so players could not update. Named `GTA-Stories-Recompiled-<version>-android.apk`, with a `.sha256` next
  to it (`<digest>  <file name>`). Never attach a personal build (`--personal`, `generated/` present) or a debug-signed one.
- **How it is made and attached:** `python3 internal/publish.py artifacts --only apk` (or the steps in
  [ANDROID.md](ANDROID.md) "Making a release"), then `python3 tools/prepublish_check.py --apk <file>`, `apksigner verify
  --print-certs` (must show `3b2bc668...`) and `shasum -a 256`. The maintainer attaches it **by hand** on the release page; no script
  posts or uploads it, CI never builds it, and `tools/update.py` and the PC launcher never fetch it.
- **How a player installs it** (the notes say this in a few lines): download it from the release page, compare its sha256 with
  the notes, open it on the phone and allow "Install unknown apps" for the app that opened it (the browser or the file
  manager) once. Play Protect may warn that the app is from an unknown developer; whether to choose *More details > Install
  anyway* is the player's own decision, and the project never tells anyone to switch Play Protect off. Then, in the app:
  *Disc* to pick their own `.iso`, and *Disc > Import game library* with the game library they build from that disc on a
  PC (launcher's Mobile page, or `python3 tools/android_pack.py`, [ANDROID.md](ANDROID.md)). The APK alone does not run a
  game.
- **Updates on phones** read the normal `vX.Y.Z` release with the APK: see "What the update checks read" below.

### RecompLauncher and the source archive

**The file name decides whether RecompLauncher players get a release.** It never installs a file with `source` in its name, and its
catalog entry for this project names the file to look for (`assets.windows`). 0.3.3 had only the `-source.zip`, so its players
stayed on 0.3.2. Since 0.3.4 `tools/release.py --platform source` also writes `GTA-Stories-Recompiled-<version>-recomplauncher.zip`: attach it
with its `.sha256`. Two things to keep:

- the catalog entry must say `GTA-Stories-Recompiled-*-recomplauncher.zip` (it said `GTA-Stories-Recompiled-*-windows.zip` on
  2026-12-20). The maintainer changes it through a RecompLauncher developer account or asks RecompLauncher; until then its
  players stay on 0.3.2;
- never name the file `-windows.zip`: the prebuilt 0.3.2's own updater takes that name, replaces the folder with the source and
  leaves it without a launcher program.

Saves: 0.3.2 and older kept them in the player's own data folder; since 0.3.3 the game uses RecompLauncher's `{data}`.
`tools/prepare.py` copies the old ones there while the new card is empty (`backup.adopt_saves`). A 0.3.2 run through Proton on
Linux kept them inside its Proton prefix: those are not found.

What RecompLauncher's Launcher Support box counts (since 0.3.4): Easy Setup needs a *required* copy input (each game of the
pack asks only for the disc in its `games[].inputs`), Verified Copies needs `check.ids` (an `iso9660` path alone does not
count), and the settings rows write `display.*` keys into `{install}/build/vcs.ini` (Vice City Stories) and
`{install}/build/lcs/vcs.ini` (Liberty City Stories); keep their choices in step with `src/main.cpp` when a setting changes.
Only the file inside a published release counts. Validate: `check-jsonschema --schemafile
https://recomplauncher.com/schema/recomplauncher.json recomplauncher.json`.

`recomplauncher.json` sits at the top of the source archive, which has no launcher until it is built and (since
2026-12-03) no Python of its own. One file serves Windows, macOS and Linux. RecompLauncher runs only programs inside the
release (`{install}`; it never looks on the PATH) and picks the first `program` entry that is a file there, so the setup
step is a small wrapper that starts `tools/prepare.py` with the computer's own Python:

| | `prepare.program` entry | runs | `start.program` entry it builds |
|---|---|---|---|
| Windows | `tools\prepare.cmd` | `py -3 -I tools\prepare.py ...`, else `python -I ...` | `GTAStoriesLauncher.exe` |
| macOS | `tools/prepare.sh` | `python3 -I tools/prepare.py ...` (after checking Apple's Command Line Tools) | `GTAStoriesLauncher.app` (RecompLauncher runs the program its Info.plist names) |
| Linux | `tools/prepare.sh` | `python3 -I tools/prepare.py ...` | `GTAStoriesLauncher` |

The Windows entry is written with a backslash on purpose: on Windows it is the path to `tools\prepare.cmd`, on macOS and
Linux it is a file name that does not exist, so they go on to `tools/prepare.sh`. (Written `tools/prepare.cmd`, it would
be found on Linux too and run through Proton, because RecompLauncher sends `.exe`, `.bat` and `.cmd` there; and
`tools/prepare.sh` listed first would be found on Windows, which cannot run it.) `tools/prepare.sh` must keep its
executable bit (git mode 100755; `tools/release.py` keeps file modes in the zip and RecompLauncher restores them) and
`tools/prepare.cmd` its CRLF line ends (`.gitattributes`). Until 2026-12-03 `prepare.program` was `py` (bare, so
RecompLauncher would have looked for `{install}/py` and reported the setup program missing) and before that the Windows
bundle's own `python/python.exe`.

`tools/prepare.py` first builds the launcher (`tools/build.py --launcher`) when it is missing or older than `launcher/`,
then builds the games from the discs. **So a RecompLauncher player needs Python 3.8+ and git**: on Windows python.org's
installer or `winget install Python.Python.3.12`, plus git; on a Mac Apple's Command Line Tools (`xcode-select
--install`, which bring both); on Linux the distribution's `python3` and `git`, and the build packages `tools/doctor.py`
lists (the setup step cannot ask for a password, so it stops with the list). RecompLauncher's setup step runs without a
window and cannot offer them the way `start-windows.bat` and `./start.sh` do. `prepare.done` is
`{data}/prepare-done.json` alone (the exe's name differs per system and `done` needs every file): prepare.py writes that
marker only after the launcher and every chosen game are built and current. `system` gives Windows 10 (Direct3D 11),
macOS 13 (Metal 3) and, for Linux, Vulkan 1.3 only (no `glibc`: the player's own PC builds everything). The launcher's
own `--prepare` switch still works in folders that have a launcher.

Checked against RecompLauncher's own source (github.com/elripalda/RecompLauncher, 2026-12-20, by reading): a file with
`source` in its name is never installed; when the catalog's pattern matches no file of a release, that release is not offered;
an archive's single top folder is unwrapped; of the `prepare.program` files that exist, the one made for the system runs; an
argument whose `{input:...}` was not picked is left out; a step may stay silent for 60 minutes (prepare.py prints sooner); a new
release counts as not set up, so Set Up runs again after every update, coming from 0.3.2 included.

Run by hand the way RecompLauncher does it (2026-12-20, macOS): the `-recomplauncher.zip` unpacked, `tools/prepare.sh` with a
clean environment, `RECOMPLAUNCHER=1`, `RECOMPLAUNCHER_DATA` and the Vice City disc, in a path with spaces: launcher and game
built, `prepare-done.json` written, exit 0. On Windows prepare.py itself did the same from the 0.3.3 bundle (2026-12-01): both
discs, exit 0 in 9 minutes. `python3 tools/prepare_check.py` covers the rest with a fake build.

Not verified (needs a real RecompLauncher): the whole way on Windows with the PC's own Python and git through
`tools\prepare.cmd` (changed on 2026-12-20: it tries `py -3`, then `python`, and takes one that runs), Play starting the
launcher, and anything on Linux. The catalog lists this project for Windows and Android only (2026-12-20); macOS and Linux
players get it once the entry names a file for them too. Android there installs the release's APK.

## What the update checks read

The PC update check reads **assets**, not the notes. Only these lines are machine-read; everything else in the notes is for
people.

| Who | Where it looks | What it reads | Without it |
|---|---|---|---|
| PC launcher (`tools/update.py`: every source install, an old Windows bundle folder included) | The release's **assets**. It fetches `GTA-Stories-Recompiled-<version>-source.zip` (never the `-windows-source.zip`) and the asset with the same name plus `.sha256`, and takes its **first word** as the SHA-256 | The `.sha256` asset. `tools/release.py` writes it next to each file as `<digest>  <file name>`; attach it unchanged | A source install **refuses to update** and changes nothing. Always attach the `.sha256` assets |
| PC launcher, which releases count | Tags that start with a number (`v0.3.2`), not draft, not pre-release, with the `-source.zip`. Tags such as `android-v...` are skipped, and so is a release without the `-source.zip` | The tag and the asset names | The release is invisible to the updater |
| Old installs (a prebuilt Windows zip, a macOS DMG, a Linux AppImage), **legacy, not offered** | Nothing is downloaded for them | `check` and `apply` print how to move to a source install ([MANUAL_INSTALL.md](MANUAL_INSTALL.md)) and change nothing | Not applicable |

The Android app's own update check (`UpdateVersion.java`, [ANDROID.md](ANDROID.md) "Releases and updates") reads, from
`GET /repos/batinium/gta-stories-recompiled/releases`:

- **the tag**: the normal release tag `vX.Y.Z` (`X.Y.Z` = `VERSION`). The build number `N` (`android/BUILD_NUMBER`, the APK's
  `versionName` is `X.Y.Z-N`) is `1` unless the notes have a line `build: N` (needed only for a second APK on the same
  `VERSION`). Older `android-vX.Y.Z-N` tags are still read, so phones on older releases keep working. A plain tag
  **without an `.apk`** (source-only release) is never an update for a phone;
- **the first `.apk` asset** of a release that is not a draft and not a pre-release;
- **in the notes, each on a line of its own**: `build: <N>` (only when `N` is above 1), `sha256: <64 hex digits of that APK>` (a mismatch is never installed; without
  the line only the size is checked) and `game-abi: <n>` (`VCS_GAME_ABI` in `src/android/game_abi.h` at that commit; it tells
  players before the download whether their game library still fits). `APK sha256: ...` or any text before `sha256:` does
  not match.

**What the maintainer does so phones are offered a release** (since 2026-12-09): nothing extra. The one normal `v<VERSION>`
release carries the source archive and the APK; its notes get the `sha256:` and `game-abi:` lines (and `build: N` when `N` > 1).
No second `android-v...` release any more. The phones' updater reads the same release the PC launcher reads (the PC launcher
takes the `-source.zip`, the phone the first `.apk`). **No bridge release** (decision
2026-12-20): phones on 0.3.3 and older only look for `android-v...` tags and are not offered 0.3.4; its notes tell those players to
install the APK by hand once. A phone is only offered a higher `versionCode`.

**Recompa catalog** ([recompa.app/sdk](https://recompa.app/sdk/)): `android/app/src/main/assets/recompa.json` describes the port
(schema https://recompa.app/schema/recompa.json; no `id`, `package`, signer or ABI fields, the catalog reads those from the APK).
It lives in the APK's assets, so **every release APK carries it automatically** (Recompa reads `assets/recompa.json`); nothing is
attached by hand and no pipeline posts anything. Validate after editing: `check-jsonschema --schemafile
https://recompa.app/schema/recompa.json android/app/src/main/assets/recompa.json`. The repo needs the topic `recompa` (set on
GitHub by the maintainer), and every APK must keep the release key. The listed SHA-1s are of the `.iso` dumps (USA, `SLUS-21423` LCS and
`SLUS-21590` VCS); both games are listed in one entry (Recompa documents one game per `recompa.json`, so two catalog entries are
not possible). Releases made before this file shipped need it attached by hand once. Never put an `.iso` or any game file in a release.

Consequences for the notes:

- The PC launcher never reads the notes. Writing a digest in the notes does not make the PC update checked.
- A source install (a folder unpacked from `...-source.zip`, or from an old Windows `...-windows-source.zip`) updates itself from the release's `...-source.zip` asset and
  **requires** its `.sha256` asset: with no `.sha256`, or an empty or malformed one, `tools/update.py apply` refuses and
  changes nothing. Attach both, unchanged ([LAUNCHER.md](LAUNCHER.md#updating-a-source-install)).
- Nothing else should follow the digest on a `sha256:` line.

## Release checklist

1. **Version.** `VERSION` holds the number; the tag is `v<VERSION>`. `android/BUILD_NUMBER` is the APK's `N` (back to `1` when `VERSION` changes). The
   phones' updater reads the same `v<VERSION>` release (see "What the update checks read"); a rebuild on the same `VERSION` needs a `build: N` line in the notes.
2. **Clean tree.** Everything committed. `tools/release.py` refuses a working tree with untracked files and stops if a
   disc image, a PS2 executable or anything from `generated/` or `build/` would go in.
3. **Build the source archive** with `tools/release.py --platform source` (any system, no network). It writes
   `<file>.sha256`. **Optional second file:** the signed runtime-only APK, built on the maintainer's machine (above).
   Nothing else is built or attached: no `-windows-source.zip` bundle (decision 2026-12-03), DMG, AppImage, iPhone app or
   prebuilt exe zip. CI makes only the source archive on a tag
   (`.github/workflows/launcher.yml`, job `source`) as build artifacts; it never builds or signs an APK; nothing is published by CI.
4. **Hash and VirusTotal, per file.** Take the SHA-256 of the source archive (and of the APK, if attached) (`shasum -a 256 <file>`, or
   `certutil -hashfile <file> SHA256` on Windows). Upload each file yourself at <https://www.virustotal.com> and keep
   the report address `https://www.virustotal.com/gui/file/<sha256>`. One report per asset, not one for the release.
   Link the reports in the notes so players can see which engines flag what, and under which name.
5. **Notes.** Copy [releases/TEMPLATE.md](releases/TEMPLATE.md) to `releases/vX.Y.Z.md`, fill it, delete the lines of
   files this release does not have. Required: the `sha256` lines (the `-source.zip` always, the APK's if attached, as
   `sha256: <hex>` on a line of its own), the VirusTotal links, the "no ready-made
   app for Windows, macOS, Linux and iPhone" paragraph with the Windows
   (`start-windows.bat`) and macOS / Linux (`./start.sh`) lines, the Android APK paragraph (runtime only, no game code, bring your disc), the link to [MANUAL_INSTALL.md](MANUAL_INSTALL.md), the "bring your own discs" line.
6. **Tag and push the tag** through the maintainer's publishing process (the public repository only receives release
   commits, written by a script the maintainer runs in their own terminal). Agents and CI do not push.
7. **Create the release page by hand** on GitHub. Attach the files **and their `.sha256` files** (names unchanged), the
   APK first if there is one. Paste the notes. The notes carry `sha256:` and `game-abi:` for the APK (see "What the update checks read"). `python3 internal/publish.py release-checklist` lists these steps.
8. **Check like a player.** Download the `-source.zip` from the release page, compare its hash with the notes, unpack it
   into a short folder and run `start-windows.bat` on Windows (it builds the launcher; on a PC without Python or git it
   offers them through winget: **not yet tested**, so say so in the notes until a run on such a PC confirms it) and
   `./start.sh` on a Mac or Linux PC; and run `python tools/update.py check` from an older source install to see that the
   update is offered.
9. The project does not file antivirus or Play Protect false-positive reports (decision 2026-12-01, below), and never tells a
   player to turn Play Protect or an antivirus off.

## The source archive

Every PC player (Windows `start-windows.bat`, macOS and Linux `./start.sh`), and every source install for its updates (an old Windows bundle folder included), gets **the project's own source archive**,
made by `python3 tools/release.py --platform source` (any system; it runs `git archive` on the tag, adds `VERSION` and
`RELEASE.json`, same game-file guard and file dates as the other kinds) and attached to the release with its `.sha256`.
GitHub's automatic "Source code (zip)" and "(tar.gz)" are not what players are told to use: GitHub makes them on request,
does not promise the same bytes for ever, and they carry no `RELEASE.json`, so they cannot update themselves.

- Make it from the tag: `python3 tools/release.py --platform source --ref vX.Y.Z` (needs a clean tree, or `--worktree`).
  It writes `build/dist/GTA-Stories-Recompiled-X.Y.Z-source.zip` and `...zip.sha256`.
- It also writes the same bytes as `...-recomplauncher.zip` with its `.sha256` (see "RecompLauncher and the source archive").
- Attach all four, names unchanged. Notes line: `Source archive sha256: <digest of the -source.zip>`; the commit is in the zip's
  `RELEASE.json` (`commit`).
- Without the `.sha256` asset a source install refuses to update from that release, so never attach the zip alone.
- The archive holds tracked files only: submodules (such as `third_party/parallel-gs`) are not in it.

### A source-only release (decision 2026-12-01)

Small fixes that only need a rebuild (docs, tool scripts, PC fixes) do not need a new APK. Source-only releases are
allowed: a release page with only the `-source.zip`, the `-recomplauncher.zip` and their `.sha256` files; start the notes with the "Source update only" paragraph of
[releases/TEMPLATE.md](releases/TEMPLATE.md) and delete the other asset lines. Who gets it:

- Source installs (made from a `-source.zip`, or an old `-windows-source.zip`): offered by Settings > Updates and `update` in the
  start scripts. This is how every player is updated.
- Not offered to legacy installs (an old DMG, AppImage or prebuilt Windows zip): they are told how to move to a source install.
- The release page still shows as "Latest": the first notes paragraph says the Android APK is unchanged.
- Raise `VERSION` for it (the tag must match, as for any release).
- Count `-source.zip` downloads on GitHub after a few releases to see whether the source route is worth promoting more.

## VirusTotal and the notes

- Link the report of **each attached file** in the notes, next to its hash (the template has the lines).
- A hash that VirusTotal has never seen shows as "not found" until someone uploads the file: upload it yourself first.
- Never upload anything from a player's disc or a personal game library.
- A report with one or two engines on a generic machine-learning name is normal for an unsigned new program; say so in
  the notes only if players are asking. Never tell players to turn their antivirus off: [MANUAL_INSTALL.md](MANUAL_INSTALL.md)
  shows how to allow one folder.

## False positives and code signing

### Why the old Windows release was flagged

Some scanners judge by behaviour and shape, not by what a program does. The prebuilt Windows release had the shape of a
dropper: an **unsigned** program, in a zip with an embedded `python.exe`, that downloads a compiler and then builds and
runs a new program on the player's PC from their disc. That is the intended build step. The only recorded report
(upstream issue 119) lists VirusTotal hits including a machine-learning engine; the number of affected players is not
known. A source archive without the exe avoids the download-time flag; the exe built on the player's PC can still be scanned
(per-AV folder exclusion: [MANUAL_INSTALL.md](MANUAL_INSTALL.md)).

### Decision: no built program except the signed Android APK, no vendor submissions (2026-12-01, amended 2026-12-03)

2026-12-01: the project shares **no built program** (Windows exe, macOS DMG, Linux AppImage, Android APK, iPhone app): unsigned
builds are flagged by antivirus and Play Protect, and the project does not file false-positive reports with vendors.
2026-12-03: **one exception**, because most Android users install an APK directly: a release may carry a **runtime-only
Android APK signed with the maintainer's own release key**, attached by hand as an optional second file. Everything else
stays: no DMG, no AppImage, no exe, no prebuilt Windows zip (and, since 2026-12-03, no Windows bundle), never an iPhone / iPad app (it carries game code), no personal
Android build, no vendor forms. Players build their own on Windows (`start-windows.bat`), macOS and Linux (`./start.sh`) and
iPhone (Mobile page); on Android they install the APK or build their own. Per release:

1. Hash the `-source.zip` and the APK; upload each to VirusTotal; keep the permalinks (checklist step 4).
2. Put the hashes, the VirusTotal permalinks, the "no ready-made app" paragraph, the APK paragraph and the MANUAL_INSTALL.md link in the notes.

Players who want to report a flagged file to their own vendor may; the project does not ask them to.

The rule text lives in the repository's agent contract (AGENTS.md, "Distribution"; untracked); its core:

```text
A release is ONE source archive (-source.zip, for every PC system) with its .sha256 (no -windows-source.zip bundle since
2026-12-03), plus an OPTIONAL Android APK
GTA-Stories-Recompiled-<v>-android.apk (+ .sha256): runtime only (no game code or data), signed with the maintainer's own
release key, built, checked and attached BY HAND (CI never builds or signs it; tools/update.py and the PC launcher never
download it). Never a macOS DMG, Linux AppImage, iPhone / iPad app or .ipa, prebuilt exe or -windows.zip, or a personal
Android APK (built with generated/ present). Never file AV or Play Protect vendor forms; never tell players to turn
security off ("More details > Install anyway" is the player's own choice).
```

### Signing (the maintainer's decision)

Windows SmartScreen and many scanners trust signed programs from a publisher with reputation. Options:

- **SignPath Foundation**: free code signing for open-source projects; requires an application, acceptance of its
  conditions (project must be OSS with a clear build from source), and the signing happens in their service from a
  build. Needs the maintainer's account.
- **Azure Trusted Signing**: Microsoft's paid service; needs identity verification of the publisher and an Azure
  subscription.
- Either way: the maintainer registers and holds the account; nobody else signs up on their behalf, and no key or
  certificate goes into the repository. Reputation with SmartScreen still takes downloads to build; signing shortens
  it, it does not remove the first warnings. The launcher a player builds on a Mac is made there and carries no download quarantine.

### What to do and not to do in the package

- No UPX or any other packer or protector on any executable or DLL. Packed programs are flagged by shape alone.
- Keep downloads **checked**: the build tools (CMake, Ninja, llvm-mingw) and the phone-pack tools are pinned to a SHA-256 in
  `tools/toolchain.py` and `tools/toolchain_fetch.py`; a new download gets a hash or is not added. Not hash-pinned today:
  the library git clones (pinned by tag) and the FFmpeg zip fetched by builds without `deps/` (every release install since
  2026-12-03), the embeddable Python of a self-made `--platform windows-source` folder, and `update.py apply --zip FILE`. The update check verifies a download
  only when the release has a `<asset>.sha256` asset.
- Do not bundle a compiler or other large downloaded program; a release carries the project's source only (the
  self-made `--platform windows-source` folder adds the embeddable Python and the libraries), nothing from the games and
  no launcher program.
- Do not add anything that writes outside the project folder and the data folder, starts at login, or changes the
  launcher itself without the player asking (an update the player starts is the one allowed exception).
- Never bundle game code or data, `Lossless.dll`, GPU driver files or keystores (see the repository's rules).
- Publish a SHA-256 for every file, and build releases from a tag with `tools/release.py`, so that anyone can see
  which commit a file came from.
- If a flagged file must be changed to avoid a detection, change what the program really does or how it is packaged,
  never add noise or obfuscation.

See [docs/VIRUSTOTAL.md](VIRUSTOTAL.md) for the by-hand VirusTotal scan of the release files.
