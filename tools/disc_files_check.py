#!/usr/bin/env python3
"""Mods over a disc's files (src/core/mods/disc_files.h) checked on this computer without a game: a small disc and mods made by the test.

    python3 tools/disc_files_check.py
    python3 tools/disc_files_check.py --look DISC.iso MODS_FOLDER DIR=IMG [DIR=IMG ...]     what these mods do to that disc

Exits non-zero on a failure.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

SOURCES = ["tests/disc_files/disc_files_check.cpp", "src/core/mods/disc_files.cpp", "src/disc/iso_image.cpp", "src/disc/chd_reader.cpp"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--look", nargs="+", metavar="PATH")
    a = ap.parse_args()
    out = os.path.join(headless.ROOT, "build", "disc_files_check")
    zflags, zlibs = headless.zlib_args("disc_files_check")
    exe = headless.build_test("disc_files_check", SOURCES, out_dir=out, deps=["src/core/mods/*.h", "src/util/*.h", "src/disc/*.h"],
                              flags=headless.FLAGS + ("-Wextra", *zflags), includes=["third_party/PS2Recomp/ps2xRuntime/include"], libs=zlibs)
    if a.look:
        sys.exit(subprocess.call([exe, "look", a.look[0], a.look[1]], env=dict(os.environ, DISC_FILES_ARCHIVES=",".join(a.look[2:]))))
    sys.exit(subprocess.call([exe, os.path.join(out, "work")]))


if __name__ == "__main__":
    main()
