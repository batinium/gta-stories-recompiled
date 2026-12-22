New in X.Y.Z: <one sentence: the biggest thing>. Plus <two or three more, in players' words>.

Liberty City Stories and Vice City Stories (PS2, USA) as native programs for Windows, Mac, Linux, Steam Deck, Android, iPhone and iPad. Bring your own disc images: there is no game code or data in these files.

[Source-only release? Keep this line, delete the APK row, the APK checksum lines and the updater lines at the end:]
Source update only: no new Android APK (the one from <previous release with an APK> still applies).

**Update highlights:**

- **<Feature>:** <what players can do now>
- <fix in players' words> (#<issue>)

Want to chat? [Join on Discord](https://batinium.github.io/gta-sa-ps2-recompiled/discord.html), or press Discord in the launcher. Bugs go to [GitHub](https://github.com/batinium/gta-stories-recompiled/issues): they get lost in a chat.

## <Feature>

<How to use it, where it is, what it needs. Say what was not tested.>

## Fixes

Thank you for every report! The number behind a fix is the report on GitHub.

**Game**

- <what was wrong, who it affected> (#<issue>)

**Controls** / **RecompLauncher** / **Linux and Steam Deck** / **Android**

- <...>

## Download

| You have | File | Then |
|---|---|---|
| Windows | `GTA-Stories-Recompiled-X.Y.Z-Windows-x64.zip` | unzip to a short path like `C:\gta`, double-click `start-windows.bat`. It builds your launcher |
| Mac | `GTA-Stories-Recompiled-X.Y.Z-macOS.zip` | unzip, open `Start setup.command` |
| Linux, Steam Deck | `GTA-Stories-Recompiled-X.Y.Z-Linux-x64.AppImage` (ARM: `-Linux-arm64.AppImage`) | make it executable, open it |
| RecompLauncher | `-recomplauncher.zip` (Windows), `-macOS-arm64.zip` (Mac) | RecompLauncher downloads it. Install Python 3.8+ first, then press Set Up and pick your discs |
| Android | `GTA-Stories-Recompiled-X.Y.Z-android.apk` | install it, then build the game pack from your disc on the phone (Disc > Build the library here), or on a computer (launcher, Mobile page) and import it |
| iPhone / iPad | `GTA-Stories-Recompiled-X.Y.Z-source.zip` | build it on your Mac from the launcher's Mobile page (Xcode, your own Apple ID) |

Your computer builds the game from your own disc: Windows, Mac, Linux and iPhone get no prebuilt program. The APK is the Android app alone: it has no game code, and your game pack comes from your disc.

**Updating?** PC: Settings > Updates in the launcher, or `start-windows.bat update` / `./start.sh update`. Android: <the app offers it / install over the old one>. Saves, settings and game packs stay.

Blocked download or antivirus warning? See [docs/MANUAL_INSTALL.md](https://github.com/batinium/gta-stories-recompiled/blob/main/docs/MANUAL_INSTALL.md). Use the files above, not GitHub's "Source code".

## Known issues

- <known problems, with issue numbers>

Unofficial fan project, not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.

## Checksums

APK: X.Y.Z

Game pack interface: <VCS_GAME_ABI> (<game packs from A.B.C still work / build a new one>)

APK certificate SHA-256: 3B:2B:C6:68:CA:EC:71:67:4C:AD:65:DC:05:02:44:6A:A4:03:B2:D3:55:AB:86:66:3A:3D:70:9B:FA:2B:B7:3F

VirusTotal scan of the APK: <link>

VirusTotal scan of the Windows zip: <link>

VirusTotal scan of the Mac zip: <link>

VirusTotal scan of the Linux x64 AppImage: <link>

VirusTotal scan of the Linux ARM64 AppImage: <link>

VirusTotal scan of the source zip (the same file as the -recomplauncher.zip and -macOS-arm64.zip): <link>

```
<sha256>  GTA-Stories-Recompiled-X.Y.Z-Windows-x64.zip
<sha256>  GTA-Stories-Recompiled-X.Y.Z-macOS.zip
<sha256>  GTA-Stories-Recompiled-X.Y.Z-Linux-x64.AppImage
<sha256>  GTA-Stories-Recompiled-X.Y.Z-Linux-arm64.AppImage
<sha256>  GTA-Stories-Recompiled-X.Y.Z-source.zip
<sha256>  GTA-Stories-Recompiled-X.Y.Z-recomplauncher.zip
<sha256>  GTA-Stories-Recompiled-X.Y.Z-macOS-arm64.zip
<sha256>  GTA-Stories-Recompiled-X.Y.Z-android.apk
```

For the Android app's update (the launcher's own line is added below after publishing):

sha256: TBD  GTA-Stories-Recompiled-X.Y.Z-android.apk
sha256: TBD
game-abi: 3
Pack interface: <16 hex>
