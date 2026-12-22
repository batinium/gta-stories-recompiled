# Player's guide

Everything about installing and running GTA Stories Recompiled, in detail. The short version is in the
[README](../../../README.md#get-playing).

## What you need

You need **your own PS2 disc image** (`.iso`, or the same disc as a `.chd`) of **Liberty City Stories, USA, SLUS-21423** (for Vice City Stories on
Android: USA, SLUS-21590, v1.00). Nothing from the game is in this repository or in any release: the game's code is
built on your computer from your disc, and the game streams everything else from the disc image. PSP versions can't work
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
   winget, then you may have to close the window and run it again; git is not needed),
   then builds `GTAStoriesLauncher.exe` on your PC (the first time: "building your own launcher", the compiler downloads,
   about 190 MB, a few minutes) and opens it. If it fails, [MANUAL_INSTALL.md](MANUAL_INSTALL.md). When the launcher
   does not build, the script shows the first error and writes `setup-report.txt` to attach to an issue (it hides your user
   name, home folder and disc path). Later runs take seconds,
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

From source instead: `git clone https://github.com/batinium/gta-stories-recompiled`, then `python games/stories/tools/build.py --launcher`
and run `GTAStoriesLauncher`, or without the launcher
`python games/stories/tools/build.py --game lcs --recompile "<your LCS .iso>"` and `build/stories/lcs/lcs` (Windows: `build\stories\lcs\lcs.exe`).
Always say `--game lcs`: plain `games/stories/tools/build.py` builds Vice City Stories. More: [LAUNCHER.md](LAUNCHER.md),
[LCS.md](LCS.md), [LINUX.md](LINUX.md), [MACOS.md](MACOS.md).

## Android

You need Android 10 or newer, a 64-bit phone with Vulkan 1.3 (recent Adreno chips work best) and about 5 GB free for each city. One app,
**GTA Stories Recompiled**, plays both cities.

Three things end up on your phone: **the app** (no game in it), your **game pack** (the game's code, made from your disc on the phone itself or on
a computer, one for each city) and **your disc image** (`.iso`, or a smaller `.chd`).

### Android, step by step

**With the phone alone:** install the app (1. below), copy your disc image to the phone, tap the city at the top, then **Set up**, choose
the disc and press **Build on this phone**. It downloads about 90 MB of tools once, needs 2.5 GB free and can take from some minutes to
more than an hour, so keep the charger in. You can leave the app, pause, or stop and continue later. One city is built at a time.

The launcher on your computer does it too: **Mobile** in the title bar. It fetches the tools, builds the app, makes the pack
and puts them on a phone connected by USB. By hand:

1. **The app.** Download `GTA-Stories-Recompiled-<version>-android.apk` from
   [Releases](https://github.com/batinium/gta-stories-recompiled/releases), open it on the phone and install it
   ([MANUAL_INSTALL.md](MANUAL_INSTALL.md), "The Android APK"). Or build your own: `python3 games/stories/tools/android.py setup`
   once (it lists the tools it downloads and asks first), then `python3 games/stories/tools/android.py build`.
2. **The game pack**, if the phone doesn't make it. On the computer: `python3 games/stories/tools/android.py pack "<your disc>.iso"`. The first time takes a while: it
   turns the game's code into C++ and compiles it. You get `GTAStoriesRecompiled-lcs-pack.storiespack` or `...-vcs-pack.storiespack` in
   `build/stories/android/out/`. Use the source of the same release as your app. The pack is made from your disc: keep it for yourself.
3. **Copy** the pack and the disc image to the phone, for example into *Download*.
4. **In the app**, tap the city at the top, then **Set up** (or *Continue setup*): choose your disc image, then the pack. The disc is read
   where it is, so leave it there. The pack is copied into the app; you can delete the file afterwards.
5. **Play.** The buttons at the top of the picture open the settings and the trainer. *Settings > Session > Exit to launcher* goes back,
   for example to the other city. *Settings > Save > Save game here* saves where you stand: on foot, outdoors, with no mission and no
   wanted level.

Turning the phone to aim, and the phone's own vibration, are in *Settings > Controls*.

**Play Protect** may ask about an app that is not from the Play Store. Whether to install it is your own decision; check the file's
sha256 against the release page first. The project never asks you to turn Play Protect off.

### Updating the app

Install the new file over the old one. Saves, settings, chosen discs and mods stay. Coming from **0.3.4 or older**, both game packs have
to be made once more, because the app is a new one inside; it tells you so on the Play page.

A phone only takes an update signed with the same key. An app you built yourself can't be replaced by the one from Releases, or the
other way round: export your saves (*Saves > Export my saves (zip)*), uninstall the old app, install the new one, import the saves.

## iPhone and iPad (a Mac and Xcode needed)

One app, both games: `GTAStoriesRecompiled.app` is the runtime, and each game's code, recompiled from your own disc, is a
library built on **your** Mac and signed into the app with your Apple ID. Nothing is shared: never send the app to anyone,
and there is no `.ipa`. The launcher's *Play on a phone > iPhone / iPad* walks through it (Mac, Apple ID, device, your disc or
discs, build, install). The same by hand, from the folder of the source:

```sh
python3 games/stories/tools/ios.py setup                      # Xcode, your signing identity, the device; says what to fix
python3 games/stories/tools/ios.py provision                  # once: Xcode makes the app's provisioning profile (registers the app + device)
python3 games/stories/tools/ios.py build "Vice City Stories.iso" "Liberty City Stories.iso"   # one disc is enough; both are fine
python3 games/stories/tools/ios.py install                    # onto the connected, unlocked iPhone / iPad
```

In the app, switch between Vice City Stories and Liberty City Stories at the top; each game has its own disc (choose the
`.iso` in Files, iCloud Drive or a USB drive: nothing is copied, 4.5 GB each). A game whose disc you did not give to `build`
shows "Not built into this app": build again with its disc to add it. A free Apple ID's app stops opening after 7 days:
build and install again (saves stay). An iPad with 8 GB or more is the safe target; a controller or keyboard is needed
until the touch controls are ported. Details and limits: [IOS.md](IOS.md).
