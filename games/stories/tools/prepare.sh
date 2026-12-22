#!/bin/sh
# RecompLauncher's setup step on macOS and Linux (recomplauncher.json "prepare"): prepare.py with this computer's
# own python3. RecompLauncher runs only programs inside the release, and the source archive carries no Python and no
# launcher yet, so this script is what it runs. No window, no questions: the arguments go to prepare.py as given.
# Windows: prepare.cmd next to this. Not yet tried with a real RecompLauncher (docs/RELEASING.md).
here="$(cd "$(dirname "$0")" && pwd)"
# macOS: a bare Mac's python3 is a stub that opens Apple's installer, which a windowless step must not do
if [ "$(uname)" = "Darwin" ] && ! xcode-select -p >/dev/null 2>&1; then
    echo "Apple's Command Line Tools (compiler, git, Python) are needed and are not installed."
    echo "Open Terminal, run: xcode-select --install   When it has finished, press Set Up again."
    exit 1
fi
if ! command -v python3 >/dev/null 2>&1 || ! python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)' >/dev/null 2>&1; then
    echo "Python 3.8 or newer is needed and was not found as python3."
    echo "Install python3 and git with your package manager (for example: sudo apt install python3 git), then press Set Up again."
    exit 1
fi
command -v git >/dev/null 2>&1 || echo "[!] git not found: the first build downloads the libraries with it (for example: sudo apt install git)"
exec python3 -I "$here/prepare.py" "$@"
