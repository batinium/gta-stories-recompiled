# What a game pack for iPhone is compiled against

`tools/ios_pack.py` builds a player's game pack on Windows, Linux or a Mac with plain LLVM: no Xcode, and none of Apple's files
(their licence ties the iOS SDK to Apple computers).

- `include/`: a small C library header set, written for this project: only the names LLVM's libc++ and the recompiled code ask for, with
  the sizes and constants of Apple's arm64 systems. A name that is missing is added here by hand, never copied from an SDK.
- `cxx/__config_site`: LLVM's libc++ headers (they come with the pinned compiler) set up for an iPhone instead of Windows.
- `lib/*.tbd`: the names of the system libraries' functions the pack calls, written by hand.

On a Mac with Xcode `python3 tools/ios_pack_check.py --sdk` compares every class the pack shares with the app, and the constants, with a
build against the real SDK. Run it after a change here or a new compiler.
