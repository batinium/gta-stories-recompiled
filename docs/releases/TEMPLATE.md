GTA Stories Recompiled <X.Y.Z>

[Source-only release? Keep this paragraph and delete the APK lines below:]
Source update only: no new Android APK (the one from <previous release with an APK> still applies). PC: nothing to download by hand: run `start-windows.bat update` / `./start.sh update` (or Settings > Updates in the launcher) in your source install, which takes the `-source.zip`.

Fixes
- <what was wrong, who it affected, issue number. Say what you could not test.>

New
- <only what players can see or do>

Not fixed
- <known problems, with issue numbers>

There is no ready-made app for Windows, macOS, Linux or iPhone / iPad: you build it yourself from the source (unsigned programs are flagged by antivirus, so the project ships none). Android has an optional ready-made APK (below).

Windows: unpack the `-source.zip` into a short folder (for example `C:\gta`) and run `start-windows.bat`; it sets itself up and builds your own launcher. Without Python it offers Python 3.12 through winget (you may have to close the window and run it again), without git it offers git (the libraries are fetched with it), and the first build downloads the compiler (about 190 MB) and takes a few minutes. [Until a Windows PC without Python has run it: "That Windows first start from the plain source archive is untested."] Later, `start-windows.bat update` (or Settings > Updates) brings new releases. Blocked network: docs/MANUAL_INSTALL.md (offline kit).

macOS and Linux: unpack the `-source.zip`, open a terminal in the folder and run `./start.sh`; it builds your own launcher. `./start.sh update` brings new releases.

iPhone / iPad: build the app on your own Mac from the launcher's Mobile page (it holds code from your disc, so it is never offered for download).

Android: install `GTA-Stories-Recompiled-X.Y.Z-android.apk` (attached; check its sha256 below). It is a runtime-only app signed with the maintainer's key and holds no game code: you bring your own disc, pick it in the app and import the game library you build from it (launcher's Mobile page). Open the file on the phone and allow "Install unknown apps" for the app you opened it from. If Play Protect warns about an unknown developer, "More details > Install anyway" is your choice. You can instead build and sign your own app from the Mobile page. [No APK in this release? Delete these lines and the APK lines below.]

Updating keeps settings, saves and the game library.

Bring your own discs: nothing from the games is included. Unofficial fan project, not affiliated with Rockstar or Take-Two.

Source archive sha256: <64 hex digits of GTA-Stories-Recompiled-X.Y.Z-source.zip, the project's own archive (python3 tools/release.py --platform source); attach it and its .sha256>
RecompLauncher's file: `GTA-Stories-Recompiled-X.Y.Z-recomplauncher.zip`, the same bytes (attach it and its .sha256)
sha256: <64 hex digits of GTA-Stories-Recompiled-X.Y.Z-android.apk, on a line of its own (the in-app updater reads exactly this line; attach the APK and its .sha256)>

VirusTotal (one report per file; a scanner's verdict can change, the hash does not)
- Source archive: https://www.virustotal.com/gui/file/<sha256 of the -source.zip>
- Android APK: https://www.virustotal.com/gui/file/<sha256 of the -android.apk>

Blocked by your antivirus, or GitHub refuses the download? See docs/MANUAL_INSTALL.md (allow the one folder). Use the project's `-source.zip` above, not GitHub's "Source code".
