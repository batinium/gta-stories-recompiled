#!/bin/sh
# Builds the launcher from this clone (seconds when nothing changed) and starts it (macOS, Linux).
#   ./start.sh               build the launcher, start it
#   ./start.sh pull          git pull first (fast-forward only), then build and start
#   ./start.sh update        a source archive (...-source.zip) folder: update it to the newest release, then build and start
#   ./start.sh --no-launch   build, but do not open the launcher (scripts, hidden runs)
#   ./start.sh --help        this text
# The launcher then builds the game from your own disc; nothing from the game is in this folder.
set -e
PULL=0
UPDATE=0
LAUNCH=1
for arg in "$@"; do
    case "$arg" in
        -h|--help)
            cat <<'USAGE'
Usage: ./start.sh [pull | update] [--no-launch]

Checks this computer, builds the launcher from this clone and starts it.
  pull         git pull first (fast-forward only; a git clone)
  update       update this folder to the newest release first (a folder unpacked from the release's
               ...-source.zip; it checks the download's checksum), then build and start
  --no-launch  build, but do not open the launcher
  -h, --help   show this text
USAGE
            exit 0 ;;
        pull) PULL=1 ;;
        update) UPDATE=1 ;;
        --updated) ;;  # this script started again by `update` (the new copy of itself)
        --no-launch) LAUNCH=0 ;;
        *) echo "Unknown option: $arg (see ./start.sh --help)"; exit 2 ;;
    esac
done
cd "$(dirname "$0")"
# macOS: Apple's Command Line Tools bring the compiler, git and Python 3: open Apple's installer when they are missing
# (a bare Mac only has a python3 stub that opens a popup, so this comes first)
if [ "$(uname)" = "Darwin" ] && ! xcode-select -p >/dev/null 2>&1; then
    echo "Apple's Command Line Tools (compiler, git, Python) are needed: opening Apple's installer. Run this again when it finishes."
    xcode-select --install || true
    exit 1
fi
python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)' || { echo "Python 3.8 or newer is needed: install python3 with your package manager (for example: sudo apt install python3 git)"; exit 1; }
command -v git >/dev/null || echo "[!] git not found: the first build downloads the libraries with it (for example: sudo apt install git)"
if [ "$UPDATE" = 1 ]; then
    if [ -e .git ]; then echo "This folder is a git clone: update it with ./start.sh pull"; exit 1; fi
    python3 tools/update.py apply || { echo "The update did not finish: nothing was changed (see above)."; exit 1; }
    # the updated files may include this script: start the new copy to build and launch
    if [ "$LAUNCH" = 1 ]; then exec sh ./start.sh --updated; else exec sh ./start.sh --updated --no-launch; fi
fi
[ "$PULL" = 1 ] && git pull --ff-only
echo "--- checking this computer (nothing is changed) ---"
python3 tools/doctor.py || true
echo "--- building the launcher ---"
python3 tools/build.py --launcher
[ "$LAUNCH" = 1 ] || { echo "Built. Not starting the launcher (--no-launch)."; exit 0; }
if [ "$(uname)" = "Darwin" ]; then open GTAStoriesLauncher.app; else ./GTAStoriesLauncher & fi
