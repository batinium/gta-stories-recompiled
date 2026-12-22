# Privacy

The games, the launcher and the Android app run on your device. There is no telemetry, no account and no multiplayer. Nothing about you is sent anywhere. These are all the requests there are:

- **The update check.** The launcher asks at most once a day (Settings > Updates switches it off).
- **The downloads you start**: an update, and the tools and libraries that a setup or a build needs, on a computer or on the phone.

| What | When | Where to | What is sent |
|---|---|---|---|
| the update check (launcher, `games/stories/tools/update.py`) | at most once a day while the launcher starts, or when you ask | `api.github.com`: the list of this project's releases | a plain request with a general name for the program. No account, no cookies, nothing about you or your computer |
| an update you started | only when you press Update, run `start-windows.bat update` or `./start.sh update`, or tap Download in the app | `github.com` and `codeload.github.com`, and the hosts GitHub sends its downloads to, `*.githubusercontent.com` | plain downloads, checked against the hash in the release |
| the tools and libraries of a build on a computer | only after you start a setup or a build | `github.com` and `*.githubusercontent.com` (CMake, Ninja, the compiler for Windows, the libraries); `ffmpeg.org` (FFmpeg's source, on a Mac); `aka.ms` (Microsoft's build tools, only if you ask for them); on Linux your package manager, and `apt.llvm.org` when the system's compiler is too old | plain downloads of public files, checked against the hashes in the source where the project knows them |
| the app's build tools, Android only | only when you press **Download and build** on the Game pack step, after the screen has named the size and the server (an app that carries the tools shows **Start building** and asks for nothing) | `packages-cf.termux.dev` (Termux's package server): its package list, then the compiler, linker and Python packages the list names, each checked against the list's SHA-256 | plain downloads with a package program's name (`Debian APT-HTTP/1.3`), nothing about the app or the phone. No account, no cookies. Your disc and the code made from it stay on the phone |
| the tools of a phone build on a computer | only after you start it on the Mobile page | `github.com` (SDL and others), `api.adoptium.net` (Java 17), `dl.google.com` (Google's Android tools and libraries), `services.gradle.org`, `repo.maven.apache.org` and `plugins.gradle.org` (Gradle and its parts) | plain downloads. Your disc and the code made from it stay on your computer |

Every server sees your IP address, as with any download.

The hosts above, one by one (`python3 tools/privacy_hosts_check.py` compares this list with the code):

<!-- hosts:begin -->
- `api.github.com`
- `github.com`
- `codeload.github.com`
- `*.githubusercontent.com`
- `ffmpeg.org`
- `apt.llvm.org`
- `aka.ms`
- `services.gradle.org`
- `dl.google.com`
- `api.adoptium.net`
- `repo.maven.apache.org`
- `plugins.gradle.org`
- `packages-cf.termux.dev`
<!-- hosts:end -->

Your disc images, the code made from them, your saves, mods, screenshots and logs stay on your device. A report (the launcher's Help > Make a report, the app's About > Log and crash report) is a file on your disk, without your user name, home folder and the disc's place. It goes nowhere unless you send it yourself. Screenshots in it show whatever was on the screen.

This source is shared with other games. Parts of it that GTA Stories does not use, like San Andreas' online features, are never started here.
