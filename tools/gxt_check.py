#!/usr/bin/env python3
"""The PC version's text table as a game language (tests/gxt/gxt_check.cpp, src/core/text/gxt.h): its button prompts become
console buttons, the texts only the console has come from the disc's table, the file written reads back. No game, no SDL.

    python3 tools/gxt_check.py [PC.GXT [DISC.GXT]]     (your own files: only read)
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402


def main():
    exe = headless.build_test("gxt_check", ["tests/gxt/gxt_check.cpp"], deps=["src/core/text/gxt.h", "src/util/str.h"])
    return subprocess.run([str(exe)] + sys.argv[1:]).returncode


if __name__ == "__main__":
    sys.exit(main())
