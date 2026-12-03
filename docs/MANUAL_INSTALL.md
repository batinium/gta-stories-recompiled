# Install by building your own launcher (and when your antivirus or network blocks something)

This is **the way to install on Windows, macOS and Linux** (decision 2026-12-01). The project shares **no built program** for
them: no Windows exe, no macOS disk image, no Linux AppImage (unsigned programs get flagged by antivirus, and the project does
not file vendor forms). You download the **source archive** (one file for every PC system), and one script builds your own
launcher on your PC: `start-windows.bat` on Windows, `./start.sh` on macOS and Linux. The iPhone / iPad app is built from
the launcher's Mobile page on your Mac. **Android has one exception** (decision 2026-12-03): a release may carry a runtime-only,
signed `GTA-Stories-Recompiled-<version>-android.apk` (no game code in it): see "The Android APK" at the end of this page. This page also covers a blocked GitHub or download, a proxy, and installs that came from an older
prebuilt download.

The project is open source (GPL-3.0). It contains no game code and no game data: you bring your own disc.

What to expect: nothing prebuilt runs at the download, so there is nothing for an antivirus to flag when you unpack it.
The launcher built on your PC, and later the game built from your disc, are **new programs made on your machine** and can
still be scanned; that is why the per-antivirus folder exclusion below still applies. See
[Why it can still get flagged](#why-it-can-still-get-flagged) below.

Do not turn your antivirus off. Allow one folder, as the steps below say.

## 0. The short version, if GitHub or the download is blocked

Do this on any PC or phone that can reach GitHub, then move the files to the PC you are installing on (USB stick, cloud
drive, a message to yourself):

1. **The link:** <https://github.com/batinium/gta-stories-recompiled/releases>. Under the newest release, **Assets**,
   take `GTA-Stories-Recompiled-<version>-source.zip` and its `.sha256` file (the same file for Windows, macOS and Linux).
   Not GitHub's automatic "Source code" or the **Code > Download ZIP** button.
2. **Put it HERE:** unpack it into a short folder you can write to: `C:\gta` on Windows (not Downloads, OneDrive or Program
   Files), `~/gta` on macOS and Linux. About 4 GB are needed there. The project folder is the one that holds `start-windows.bat`
   / `start.sh`.
3. **Check it** (step 2 below): the checksum of the zip must equal the one in the `.sha256` file.
4. **Run the start script** in that folder (step 3 below). If it stops with a download error, the offline kit (step 5)
   brings in what the build downloads, then run the script **again**: it carries on.
5. **Check again** that you have the newest: `start-windows.bat update` / `./start.sh update`. Without GitHub access it says
   so and changes nothing; take the next release's archive by hand and unpack it over the folder (keep `build/`).

The rest of this page explains each step.

## 1. Get the files

1. Open the [Releases page](https://github.com/batinium/gta-stories-recompiled/releases) and, under the release you
   want, download:
   the project's own **`GTA-Stories-Recompiled-<version>-source.zip`**: the source only, the same file for Windows, macOS
   and Linux. No `.exe` in it. The start script fetches what is missing (on Windows it offers Python and git through winget,
   then fetches the libraries). A Windows bundle (`-windows-source.zip`, with its own Python and libraries) was briefly
   planned; it is not a release file (decision 2026-12-03), and a folder made from one keeps updating.

   Also download the matching `.sha256` file (step 2). Not GitHub's automatic **Source code (zip)** or the **Code >
   Download ZIP** button: those are made on request, are not guaranteed to be the same bytes twice, and cannot update
   themselves. The project's zips can: see [Updating a source install](LAUNCHER.md#updating-a-source-install).
2. Unpack it into a **short folder**, for example `C:\gta` (Windows stops at 260 characters when it builds) or `~/gta`. About
   4 GB are needed there. This folder is where the launcher, the build and the updates live.

## 2. Check the file (SHA-256)

Next to the zip the release has `GTA-Stories-Recompiled-<version>-source.zip.sha256`: one line, `<checksum>  <file name>`.
The checksum proves that the zip you have is the one the project published. It is stable: the zip is made by the project
once and attached, not regenerated.

| System | Command |
|---|---|
| Windows (cmd or PowerShell) | `certutil -hashfile "C:\path\to\file.zip" SHA256` |
| Windows (PowerShell) | `Get-FileHash "C:\path\to\file.zip" -Algorithm SHA256` |
| macOS | `shasum -a 256 /path/to/file.zip` |
| Linux | `sha256sum /path/to/file.zip` |

Compare the long hexadecimal string, letter for letter, with the one in the `.sha256` file (the release notes repeat
it). If they differ, download the file again; if they still differ, do not use it and tell us (an issue on the repository,
without the file). The same checksum is what `update` checks when it updates this folder later. If no release has a source archive yet,
`update` says "nothing to update" and carries on: that is not an error.

## 3. Build the launcher on your PC

Run this in the unpacked folder.

- **Windows:** double-click `start-windows.bat`.
  With no Python 3.8+ on the PC it offers to install Python 3.12 with winget (Windows' own package installer, for your
  user); after that install the window may not see Python yet: close it and run `start-windows.bat` again. With no git it
  offers git the same way, because the libraries are fetched with git (there is no `deps\` folder in the source archive).
  Then it checks the PC, **builds your own `GTAStoriesLauncher.exe`** from the source and opens it. The first run says
  "building your own launcher" and downloads the compiler (about 190 MB, SHA-256 checked, or taken from the offline kit)
  and takes a few minutes; a second run takes seconds. **Not tested yet:** this first start from the plain source archive
  (Python and git through winget) has never been run on Windows; the only Windows test used the old bundle with its own
  Python, with Python and git hidden from PATH. If winget is missing or blocked, install Python (python.org) and git
  (git-scm.com) yourself; if downloads are blocked, see step 5. `start-windows.bat update` updates the folder to the
  newest release; if the new version needs other libraries than `deps\` holds, it fetches them (git needed).
- **macOS and Linux:** open a terminal in the folder and run `./start.sh` (if it is not executable: `sh start.sh`). It
  checks your computer, builds your own launcher (the first time it downloads the build tools and libraries) and opens it.
  On a Mac it opens Apple's Command Line Tools installer first if they are missing, then run it again. On Linux the launcher
  lists the packages to install. `./start.sh update` brings new releases from the `-source.zip`.

The first run downloads the build tools (CMake, Ninja, and on Windows a compiler, about 190 MB) and the libraries.
`start-windows.bat pull` / `./start.sh pull` updates a git clone first (it needs git, not the archive).

Then continue as in the README: choose your disc, press Play, wait for the first build.

If your antivirus quarantines the new `GTAStoriesLauncher.exe` or the game that is built later from your disc, allow the
folder (next section) and run the step again.

## 4. Allow the folder in your antivirus

Add **the project folder** (for example `C:\gta`) to the exclusions, not single files and never a whole drive. The game
and the launcher are built into the folder, so the exclusion covers what is made there later. Menu names change between
versions of each program; search its help for "exclusion", "exception" or "allow list" if yours differ.

| Program | Where |
|---|---|
| Windows Security (Defender) | *Virus & threat protection > Virus & threat protection settings > Manage settings > Exclusions > Add or remove exclusions > Add an exclusion > Folder*. A file Defender already removed: *Protection history > the item > Actions > Restore*, then allow it. |
| Windows SmartScreen ("Windows protected your PC") | On a downloaded file: *More info > Run anyway*. Or right-click the file, *Properties*, tick **Unblock** at the bottom, *OK*. |
| Avast and AVG | *Menu > Settings > General > Exceptions > Add exception* (Avast: also *Quarantine*, restore the file and *Add exception*). |
| Kaspersky | *Settings > Protection > Threats and exclusions > Manage exclusions > Add*. |
| ESET | *Setup > Computer protection > Detection engine > Exclusions > Edit*. |
| Bitdefender | *Protection > Antivirus > Settings > Manage exceptions > Add an exception*. |
| Norton | *Settings > Antivirus > Scans and Risks > Items to Exclude from Scans*. |
| McAfee | *My Protection > Real-Time Scanning > Excluded files > Add file* (a folder under *Add folder* in some versions). |
| Malwarebytes | *Settings > Allow List > Add*. |
| macOS | The launcher built by `./start.sh` is made on your Mac and does not show the "unidentified developer" warning. If a program in the build is blocked anyway: *System Settings > Privacy & Security > Open Anyway*. |

Check a suspicious result yourself on [virustotal.com](https://www.virustotal.com): upload the file and look at which
engines flag it and by what name. One or two engines with a generic machine-learning name (names ending in `!ml` or
containing "Gen" or "Heur") on an unsigned program is the usual pattern for false positives; a name that is a real
family on many engines is not. The release notes link the reports for each release file.

## 5. If downloads are blocked, not the program

(For a blocked GitHub, see [the short version](#0-the-short-version-if-github-or-the-download-is-blocked) at the top.)

If the build stops with a certificate or SSL error, "could not resolve host", or a download that never finishes, your
network or proxy refuses the build tools. Two ways out:

- **The offline kit:** on any PC that can download, run `python tools/offline_kit.py make KIT_FOLDER`, copy the folder to
  this PC (USB stick), and run `python tools/offline_kit.py install KIT_FOLDER` there. The next build does not go
  online for them. The launcher's **Manual setup** page (Help > Manual setup) lists every file with its address, the
  folder it goes in and whether it is there. Details: [OFFLINE_SETUP.md](OFFLINE_SETUP.md).
- **A self-contained Windows folder:** on a PC that can download, `python3 tools/release.py --platform windows-source`
  (in a git clone of the repository) makes a zip with Python and the libraries (`deps/`) inside, so on the
  blocked PC only the compiler, CMake and Ninja are downloaded (or come from the offline kit). It is not a release file;
  you make it yourself.

## 6. Phone tools by hand

Building the Android app (`python tools/android.py apk`, or the launcher's Build the app page) downloads these tools from
their official sites. GitHub and `dl.google.com` are often blocked by antivirus programs and company or school networks.
Save them yourself instead: the build then uses them **with no network at all**.

1. **Open the list.** [OFFLINE_SETUP.md](OFFLINE_SETUP.md) (the launcher's Help > Manual setup shows the same) lists, under
   "Android build tools", every file: the JDK 17 (Eclipse Temurin), Google's command-line tools, **platform-tools (adb)**,
   the **NDK** and **CMake** for the phone, glslang, git on Windows, and the **SDL3 source**. Each has a link, the exact
   file name, its hash and the folder to put it in. Only the file for your system is needed.
2. **Download each file** in a browser from its link and keep the name it has.
3. **Check it.** Most have a SHA-256 (`certutil -hashfile FILE SHA256` on Windows, `shasum -a 256 FILE` on macOS,
   `sha256sum FILE` on Linux). Google publishes only a **SHA-1** for the NDK, CMake and platform-tools
   (`certutil -hashfile FILE SHA1`, `shasum FILE`, `sha1sum FILE`). A file whose hash is different is never used (a blocked
   download often arrives cut short or replaced by a web page).
4. **Put it here:** the `downloads` folder of the toolchain folder, which you may have to create:
   Windows `%USERPROFILE%\.vcs-toolchain\downloads`, macOS and Linux `~/.vcs-toolchain/downloads` (or
   `$VCS_ANDROID_TOOLCHAIN/downloads` if you set that). Put the file there as it is, not unpacked.
5. **Check again.** `python tools/offline_kit.py status --full --platform windows` (use `macos` or `linux-x86_64`) shows each
   file as `present`, `unpacked` (already used) or `missing`, with its hash checked. Then run the build again
   (`python tools/android.py setup`, then `apk`): it unpacks what you saved instead of downloading it. The SDL3 source is
   unpacked into `build/android/` by the build itself.

Or do it in one go: on a PC that can download, `python tools/offline_kit.py make KIT --group phone`, copy `KIT` to this PC
and run `python tools/offline_kit.py install KIT`.

Two things stay yours to do: **accept Google's Android SDK licences** (`python tools/android.py licences` shows them,
`accept-licences` or `setup --accept-licences` accepts them; nothing does it for you), and the build tools such as CMake,
Ninja and the Windows compiler have their own entries in the same list ([section 5](#5-if-downloads-are-blocked-not-the-program)).

## Why it can still get flagged

- The launcher and the game are **unsigned**. Signing needs a certificate from a company; the project has none yet.
  Unsigned programs from a new publisher have no reputation, so some scanners warn, including about a program built on your
  own PC.
- The build runs the project's own Python scripts (with your Python, or the `python/` folder of a self-contained Windows
  folder).
- The first build downloads a compiler and builds a **new program on your PC from your disc**.

None of this is hidden. The scripts are in `tools/`, the launcher in `launcher/`, the checksums are listed for every
release file, and nothing prebuilt is in the Windows download.

The project does not submit its files to antivirus vendors: building the launcher yourself (step 3) is the supported way,
and nobody should turn their antivirus off. If you want, you can report a flagged file to your own antivirus vendor; link
the VirusTotal page and do not post the file itself.

## 6. You have an older prebuilt install (Windows zip, macOS disk image, Linux AppImage)

Releases no longer carry those, so such an install cannot update: `update` says so. Your disc images are not inside the
install folder. **Back up your saves first** (the launcher's Saves backup, or `python tools/backup.py`), then:

1. Download the `-source.zip` as in step 1 and unpack it into a **new**
   short folder (not over the old install).
2. Optional, to skip the first long build: copy the old folder's `build/` and `generated/` into the new one.
3. Run `start-windows.bat` / `./start.sh` there (step 3). From then on `update` works.
4. When the new install runs, delete the old app or folder yourself; nothing here deletes it for you.

## The Android APK (optional file of a release)

A release may carry `GTA-Stories-Recompiled-<version>-android.apk` with a `.sha256` file. It is the app only: it holds **no game
code or data**, so you still bring your own disc and a game library built from it. It is signed with the maintainer's release
key. Only this file is downloaded by hand: neither `tools/update.py` nor the PC launcher ever fetches it.

1. Download the `.apk` and its `.sha256` from the release page. Check the digest: `shasum -a 256 <file>` (macOS, Linux),
   `Get-FileHash <file> -Algorithm SHA256` (PowerShell) or `certutil -hashfile <file> SHA256` (Windows); it must equal the
   `.sha256` file and the release notes. Do not install it if it differs.
2. Open the file on the phone. Android asks once to allow "Install unknown apps" for the app you opened it from (the browser
   or the file manager): allow that, go back, install.
3. Play Protect may warn that the app is from an unknown developer or offer to scan it. Whether to choose *More details >
   Install anyway* is your own decision; the project never asks you to turn Play Protect off.
4. Open the app. *Disc* > pick your own `.iso` (it is read in place: leave it where it is). Build your game library from the
   same disc on a PC (the launcher's Mobile page, or `python3 tools/android_pack.py`), copy it to the phone and use *Disc >
   Import game library*. The app alone does not run a game.
5. An app signed with another key (your own build, a debug build) cannot be replaced by this one: export your saves
   (*Saves > Export as .zip...*), uninstall the old app once, install this one, import the saves again.
