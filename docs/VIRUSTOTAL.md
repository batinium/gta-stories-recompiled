# VirusTotal scan of the release files

`tools/virustotal.py` looks the release files up on VirusTotal (API v3), uploads them if you allow it, waits for the
analysis and prints, per file: sha256, counts (harmless / malicious / suspicious / undetected), the engines that flagged it
(up to 10) and the permalink. It can fill those into the release notes. Python 3 standard library only.

**It is run by hand by the maintainer, after the archives are final.** It is never called from `tools/release.py`, from CI
or by an agent that uploads: an upload gives the file to VirusTotal, which shares it with its security vendors and shows it
to its customers; it cannot be taken back. Only release files are accepted (the two source archives, a runtime-only APK):
paths with `generated/`, `.iso`, `.elf`, `libvcs_game` or `personal` and APKs that hold game code are refused.

## Key (free)

virustotal.com > your account > API key. Store it once, outside the repository:

    security add-generic-password -s virustotal-api-key -a "$USER" -w     # asks for the key

or `export VT_API_KEY=...` for one shell. The script reads the key from `VT_API_KEY`, else that Keychain item; it never
prints, logs or writes it. No key: exit code 3.

## Use

    python3 tools/virustotal.py --no-upload                 # lookup only: nothing leaves the machine
    python3 tools/virustotal.py                             # unknown files: asks y/N before each upload
    python3 tools/virustotal.py --yes --write-notes docs/releases/v0.3.3.md
    python3 tools/virustotal.py path/to/GTAStoriesRecompiled-0.3.3.apk    # explicit files

Default files (version from `VERSION`, or `--version`): `build/dist/GTA-Stories-Recompiled-<v>-source.zip` (the one release
archive, for every PC system; no `-windows-source.zip` bundle since 2026-12-03), and the APK if it exists:
`build/dist/GTA-Stories-Recompiled-<v>-android.apk`, else `build/android/out/GTAStoriesRecompiled-<v>.apk`. Any other
release `.zip` / `.apk` can be given as FILE (a self-made `-windows-source.zip` is scanned but has no row in the notes). Per file the script first looks up
its sha256 (no upload); an upload happens only for a file VirusTotal does not know, and only with `--yes` or `y` at the
prompt. Without a terminal and without `--yes` it never uploads. Files over 32 MB go through VirusTotal's `upload_url`.

`--write-notes FILE` replaces the `https://www.virustotal.com/gui/file/<...>` rows under "VirusTotal (one report per file)"
(Source archive, Android APK, matched by label) and the `<name> sha256: <...>` placeholders of the files
scanned, and prints what changed. Nothing else in the file is touched. Check the diff, then commit.

Exit codes: 0 scanned (detections are only reported; a human decides), 2 API or network error, 3 no key, 4 refused file or
nothing to scan. `--self-test` runs offline with a fake HTTP layer.

## Limits

Free tier: 4 requests a minute, 500 a day, files up to 650 MB. The script paces itself (one analysis poll every 15 s, up to
15 minutes, back-off on HTTP 429). Two files take a few minutes.

## What it does not do

- A result is a snapshot, not proof of safety; a verdict can change, the hash does not.
- It is not used to file false-positive forms: the project never files antivirus vendor forms (AGENTS.md, Distribution).
- If an engine flags a file, change what the program really does or how it is packaged, never add noise or obfuscation.
