# Player's guide

Everything about installing and running GTA Stories Recompiled, in detail. The short version is in the
[README](../README.md#get-started).

## What you need

You need **your own PS2 disc image** (`.iso`) of **Liberty City Stories, USA, SLUS-21423** (for Vice City Stories on
Android: USA, SLUS-21590, v1.00). Nothing from the game is in this repository or in any release: the game's code is
built on your computer from your disc, and the game streams everything else from the `.iso`. PSP versions can't work
(a different game build for different hardware).

## Windows, macOS, Linux

There is no ready-made app for these systems: you build your own launcher from the release's source archive (the project
ships no built program for them, because unsigned programs are flagged by antivirus). Android has an optional APK: see
"Android" below.

1. Download `GTA-Stories-Recompiled-<version>-source.zip` from [Releases](https://github.com/batinium/gta-stories-recompiled/releases)
   (one file for Windows, macOS and Linux; not GitHub's "Source code"):
   - Windows: unzip it into a short folder, e.g. `C:\gta` (not in Downloads, OneDrive or Program Files; the game is built
     inside that folder and needs about 4 GB there). It holds no prebuilt program: `start-windows.bat` builds your own launcher.
   - macOS and Linux: unzip it, open a terminal in the folder and run
     `./start.sh` (on a Mac it first asks for Apple's Command Line Tools; on Linux the launcher lists the packages to install).
   Blocked download? [MANUAL_INSTALL.md](MANUAL_INSTALL.md).
2. Start **GTAStoriesLauncher**. On macOS and Linux `./start.sh` builds and opens it (`./start.sh update` brings new
   releases). On Windows run **`start-windows.bat`** in the unzipped
   `GTA-Stories-Recompiled-<version>-source` folder: it sets itself up (no Python on the PC: it offers Python 3.12 through
   winget, then you may have to close the window and run it again; no git: it offers git, which fetches the libraries),
   then builds `GTAStoriesLauncher.exe` on your PC (the first time: "building your own launcher", the compiler downloads,
   about 190 MB, a few minutes) and opens it. **This first Windows start from the plain source archive is not tested yet**
   (the only Windows test used the old bundle that brought its own Python); if it fails, [MANUAL_INSTALL.md](MANUAL_INSTALL.md). Later runs take seconds,
   and `start-windows.bat update` brings new releases. If your antivirus complains about the built exe, allow the folder:
   [MANUAL_INSTALL.md](MANUAL_INSTALL.md). It opens on Liberty City Stories.
3. Choose or drop your `.iso`, press **Build the game** (the first time 5 to 60 minutes, depending on the PC; on
   Windows the compiler, CMake and Ninja download themselves, about 250 MB once, so be online; the launcher lists the packages to install
   on Linux and macOS), then **Play**. The game reads the `.iso` while you play: leave it where it was chosen.

*Game settings* on the launcher's Home sets draw distance, resolution, frame rate and the rest before you play; in the
game **F2** opens the settings, **F5** the trainer, **F6** the free camera. To update, take the newest `-source.zip` from the project's releases (Windows:
Settings > Updates, or `start-windows.bat update`; it then asks you to run `start-windows.bat` to rebuild the launcher; macOS and Linux:
Settings > Updates, then `./start.sh`). Releases hold the source archive for these systems: there is no ready-made app to download (Android's optional APK is below).

**GTA Stories (both cities, Windows, experimental).** With both discs chosen (Liberty City Stories and Vice City
Stories) and both games built, the launcher's third tab, **GTA Stories**, plays them together as one world: cross by
the bridge, by boat or by air, with your car, money, health, armour and weapons. Vic Vance is the hero in both cities
(or Toni), Vice City Stories' vehicles can be spawned in Liberty City, and one set of settings covers both. The extra
packs it needs are made from your discs automatically before **Play**. Details and limits: [STORIES.md](STORIES.md).

From source instead: `git clone https://github.com/batinium/gta-stories-recompiled`, then `python tools/build.py --launcher`
and run `GTAStoriesLauncher`, or without the launcher
`python tools/build.py --game lcs --recompile "<your LCS .iso>"` and `build/lcs/lcs` (Windows: `build\lcs\lcs.exe`).
Always say `--game lcs`: plain `tools/build.py` builds Vice City Stories. More: [LAUNCHER.md](LAUNCHER.md),
[LCS.md](LCS.md), [LINUX.md](LINUX.md), [MACOS.md](MACOS.md).

## Android

Android 13+, ARM64, a GPU with Vulkan 1.3 (recent Adreno GPUs; others untested), about 3 GB free per game. One app,
**GTA Stories Recompiled**, plays both games (Liberty City Stories first, Vice City Stories one tap away).

1. **Build the app yourself** (no game inside it; no app file is published for download): `python3 tools/android.py apk`,
   then `python3 tools/phone.py install` ([step 1 below](#1-build-and-install-the-app)).
2. Copy your `.iso` to the phone. In the app: pick the game in the header, then *Disc > Choose disc image…*.
3. **Easiest (no PC, experimental):** *Disc > Build code pack on this phone (experimental)…*. The app builds the
   game's **code pack** (`libvcs_game.so`) from your disc, on the phone: 5-30 minutes, ~1 GB free while it runs, keep
   it charging. Then *Play*.
4. **Or on a PC** (the tried path, faster): build the code pack once from your disc (step 2 below), copy it to the phone
   and *Disc > Import game library (code pack)…*.

#### Build on the phone (experimental)

*Disc > Build code pack on this phone (experimental)…* (needs that game's disc chosen first):

- The first time it downloads a compiler once (~70 MB): Termux's official clang/LLVM packages from
  packages-cf.termux.dev, checked against SHA-256 sums inside the app. The dialog lists them and their licences
  (LLVM: Apache-2.0 with LLVM exception; libiconv LGPL-2.1, zlib, zstd, libxml2, libffi, xz under permissive
  licences). Nothing of the game is downloaded and nothing from your disc leaves the phone.
- Then it reads the game's executable from your `.iso`, recompiles it to C++ and compiles that, all in the app's
  private folder; a notification shows the progress (*Cancel* there). The screen may turn off. If the phone gets too
  hot it pauses; if the app is stopped, tap the row again: it goes on where it was.
- At the end it checks and installs the pack exactly like an import, deletes everything else, and *Play* is ready.
  The compiler (~220 MB) stays for the other game or the next update; *Disc > Delete the code pack compiler* removes it.
- Needs a phone with 6 GB+ RAM. If it fails, the row shows why; the PC build (below) is the fallback.


### Android, step by step

Three pieces end up on your phone: **the app** (built by you on your PC: no game in it), **your code pack** (the game
library `libvcs_game.so`: a game's code, recompiled from your disc on your PC; one per game) and **your disc image**
(`.iso`, one per game).

### 1. Build and install the app

**Two routes.** *Easiest:* a release may carry `GTA-Stories-Recompiled-<version>-android.apk`, a runtime-only app (no game code,
no disc) signed with the maintainer's key: download it from [Releases](https://github.com/batinium/gta-stories-recompiled/releases),
check its sha256 against the notes and install it as in [MANUAL_INSTALL.md](MANUAL_INSTALL.md) ("The Android APK"); then
do step 2 below (the game library from your own disc) and import it in the app. *Or build your own,* so the app on your phone
is signed by you (the rest of this section; the project publishes no other app file: no exe, no iPhone app). Needs only Python 3 on the PC (and on a Mac Apple's Command Line Tools: `xcode-select --install`).

1. **Fetch the tools** (once; about 1.2 GB, in one folder `~/.vcs-toolchain`, no administrator rights, deleting the
   folder undoes it): `python3 tools/android.py setup`. It lists every download with its size and source and asks
   first. Google's Android SDK licences are Google's: you read them and accept them yourself (type `y`, or read
   `python3 tools/android.py licences` and add `--accept-licences`). Windows: `python tools\android.py setup`.
   If an antivirus or your network blocks the downloads, see [Manual install](MANUAL_INSTALL.md) ("Phone tools by hand").
2. **Build and sign it:** `python3 tools/android.py keygen --auto` once (your key: a random password kept in your system's
   keychain, outside the repository; you never type or remember it), then `python3 tools/android.py apk`. The file is
   `build/android/out/GTAStoriesRecompiled-<version>.apk`. Without a key of yours the build still works and signs with
   this PC's debug key; the file is then named `...-debugsigned.apk` (see below). The build refuses to finish if any
   game code got into the app.
3. **Back up your key:** `python3 tools/android.py key-backup --to <a USB stick or cloud folder>`. An app can only be
   updated by one signed with the same key; with a lost key you must uninstall the app (its saves go) to install a new one.
4. **Install on the phone:** turn on *Developer options > USB debugging* (Settings > About phone > tap *Build number*
   seven times), plug it in, accept the prompt on the phone, then `python3 tools/phone.py install`. No cable: Android 11+
   *Wireless debugging* (`python3 tools/phone.py pair <ip:port> <code>`, then `connect <ip:port>`). If adb is no option:
   `python3 tools/phone.py copy-to <folder>`, move the `.apk` to the phone and open it there (allow installing from that
   app when Android asks). `phone.py install` also copies your game library to the phone's *Download* folder when you
   have built one (step 2 below): import it in the app with *Disc > Import game library*.

**What Play Protect says.** The app is not from the Play Store and is signed by you, so Android or Play Protect may ask
"Install anyway?" or "Send app for scanning?". That is normal for any app you build yourself, and for the release's APK
(from a developer Play Protect does not know). *More details > Install anyway* is your own decision (you built it from this
source, or you checked the APK's sha256); decline sending it if you prefer. The project never asks you to turn Play Protect
off. If it still refuses outright, the phone says why; `phone.py` shows adb's own message in plain words.

**Updating:** pull the new source, `python3 tools/android.py apk`, `python3 tools/phone.py install`: the app is replaced
and your saves stay, because it is signed with the same key. An older app signed with the debug fallback (`-debugsigned`)
or by someone else's release cannot be replaced by one signed with your key: export your saves (*Saves > Export as .zip…*),
uninstall the old app once, install the new one, import the saves again.

The launcher has *Play*, *Disc*, *Saves*, *Settings*, *Controls*, *Frame generation* and *About*, and a switch in the
header: **Liberty City Stories | Vice City Stories**. *Play > Test graphics* checks Vulkan, touch and the screen without
the game.

### 2. Build your code pack on a PC

(Skip this if you built it on the phone: *Build on the phone (experimental)* above.)

Windows, macOS (Apple Silicon) or Linux (x86-64), **once per game**; after an app update you only redo it when the
release notes (or the app) say the game library must be rebuilt.

**Install (once):**

| What | Windows | macOS | Linux |
|---|---|---|---|
| Python 3 | [python.org](https://www.python.org) (tick "Add to PATH") | comes with the Command Line Tools | your distribution's `python3` |
| git | [git-scm.com](https://git-scm.com) | comes with the Command Line Tools | `git` |
| A compiler for the recompiler | nothing: downloaded by the build (llvm-mingw) | Apple's Command Line Tools: `xcode-select --install` | clang 19+ and lld, plus the packages `python3 tools/build.py --check-deps` lists ([LINUX.md](LINUX.md)) |
| glslangValidator | the [Vulkan SDK](https://vulkan.lunarg.com) | `brew install glslang`, or none: the recompile step builds one | `glslang-tools` |
| JDK 17 (for the SDK's `sdkmanager`) | [Adoptium Temurin 17](https://adoptium.net) | the same, or `brew install openjdk@17` | `openjdk-17-jdk` |
| The Android SDK with **NDK 28.2.13676358** and **CMake 3.31.5** | see below | see below | see below |

The Android SDK: either [Android Studio](https://developer.android.com/studio) (*SDK Manager > SDK Tools*, tick *Show
Package Details*, pick NDK 28.2.13676358 and CMake 3.31.5), or only the command-line tools, then
`sdkmanager "ndk;28.2.13676358" "cmake;3.31.5"`. The SDK is found in `ANDROID_HOME` or Android Studio's usual folder
(`%LOCALAPPDATA%\Android\Sdk`, `~/Library/Android/sdk`, `~/Android/Sdk`).

**Build** (use `python` or `py` instead of `python3` on Windows):

```
git clone --branch <the tag of the release you want, e.g. v0.3.0> https://github.com/batinium/gta-stories-recompiled
cd gta-stories-recompiled

# Liberty City Stories
python3 tools/recompile.py --game lcs --out lcs-generated "path/to/Grand Theft Auto - Liberty City Stories (USA).iso"
python3 tools/android.py build-game --game lcs --generated lcs-generated/ee

# Vice City Stories (if you want it too)
python3 tools/recompile.py "path/to/Grand Theft Auto - Vice City Stories (USA).iso"
python3 tools/android.py build-game --game vcs
```

- `recompile.py` reads the game's executable from your disc and translates it into C++. It checks that the disc is the
  right one.
- `build-game` compiles that C++ for Android: `build/android/game-lcs/libvcs_game.so` (Liberty City Stories) or
  `build/android/game/libvcs_game.so` (Vice City Stories), plus a `.so.gz` beside it (about a third of the size). It is
  made from your disc: keep it for yourself, don't share it.
- Use the source of the **same release as your APK** (the tag above): a code pack built from other source may not
  match the app, and the app then says so instead of starting.
- On Windows, clone into a short folder (e.g. `C:\gta`): the build's paths can pass Windows' 260-character limit.
- It takes a while the first time (thousands of generated files); later runs only redo what changed.

### 3. Copy to the phone

Copy two files per game to the phone, e.g. into *Download* (USB file transfer, or `adb push <file> /sdcard/Download/`):
the game's `libvcs_game.so` (or the `.so.gz`) and that game's `.iso`.

### 4. Import and pick the disc

In the app, pick the game in the header, then under **Disc**:

1. **Choose disc image…**: pick your `.iso`. The app checks it and reads it where it is (it is not copied); a disc of the
   other game switches to that game.
2. **Import game library (code pack)…**: pick `libvcs_game.so` (or the `.so.gz`, or a `.zip` holding it). The app checks
   that it matches this version and copies it into its private folder (you can delete the copy in *Download*).

### 5. Play

**Play > Play** shows *✓ Ready* when the disc and the code pack are ready. A good start: *Settings > Graphics preset >
Balanced* (the screen's shape, 2x resolution, 60 fps). In the game, **Back** opens the side panel (pause, settings,
quick save, quit to the launcher). If the app says the code pack was built for another version: build it again from
the source of your APK's release (step 2) and import it again.

**Save anywhere, both games:** *Settings* (the gear) *> Save > Save game here* opens the game's own Save menu where you
stand; the slots below it load a save (press twice). Saving needs you on foot, outdoors, with no mission and no wanted
level; the page says why when it can't.

## iPhone and iPad (a Mac and Xcode needed)

One app, both games: `GTAStoriesRecompiled.app` is the runtime, and each game's code, recompiled from your own disc, is a
library built on **your** Mac and signed into the app with your Apple ID. Nothing is shared: never send the app to anyone,
and there is no `.ipa`. The launcher's *Play on a phone > iPhone / iPad* walks through it (Mac, Apple ID, device, your disc or
discs, build, install). The same by hand, from the folder of the source:

```sh
python3 tools/ios.py setup                      # Xcode, your signing identity, the device; says what to fix
python3 tools/ios.py provision                  # once: Xcode makes the app's provisioning profile (registers the app + device)
python3 tools/ios.py build "Vice City Stories.iso" "Liberty City Stories.iso"   # one disc is enough; both are fine
python3 tools/ios.py install                    # onto the connected, unlocked iPhone / iPad
```

In the app, switch between Vice City Stories and Liberty City Stories at the top; each game has its own disc (choose the
`.iso` in Files, iCloud Drive or a USB drive: nothing is copied, 4.5 GB each). A game whose disc you did not give to `build`
shows "Not built into this app": build again with its disc to add it. A free Apple ID's app stops opening after 7 days:
build and install again (saves stay). An iPad with 8 GB or more is the safe target; a controller or keyboard is needed
until the touch controls are ported. Details and limits: [IOS.md](IOS.md).
