#!/usr/bin/env python3
"""GTA Stories' Android app (games/stories/docs/ANDROID.md): tools/android.py --game stories, whose help says what every command does.
One app for both cities, without any game code; each city's code is a game pack of its own, made from your disc. In build/stories/android/out/.

    python3 games/stories/tools/android.py build                     the app, signed with this computer's debug key
    python3 games/stories/tools/android.py build --release           the app signed with YOUR key (keygen --auto makes one)
    python3 games/stories/tools/android.py pack "<your disc>.iso"    the city's game pack: recompiles the disc when needed
    python3 games/stories/tools/android.py install | push-pack --game vcs|lcs | log
    python3 games/stories/tools/android.py doctor | setup | keygen --auto | key-status | key-backup | pins

The older names work too: apk (build --release), build-game (pack), push-game (push-pack), --debug-key (--allow-debug-key).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402  the shared toolchain set up for Stories

if __name__ == "__main__" and (not sys.argv[1:] or sys.argv[1] in ("-h", "--help")):
    print(__doc__)
    sys.exit(0)
tc.phone_tool(__name__, "android", {"apk": ["build", "--release"], "build-game": ["pack"], "push-game": ["push-pack"],
                                    "--debug-key": ["--allow-debug-key"], "": ("pack",)})
