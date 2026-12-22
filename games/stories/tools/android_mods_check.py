#!/usr/bin/env python3
"""[android] Check the launcher's mod importer (ModFormats.java) on the PC's JVM (games/stories/docs/ANDROID.md). Needs a JDK
(javac, java); no Android SDK, no device.

    python3 games/stories/tools/android_mods_check.py                 built-in checks (dialects, zip, .vcm, slot matching)
    python3 games/stories/tools/android_mods_check.py <mod files>...  also import each file (.zip / .vcm / .cfg / .txt) and print
                                                        what the loader would use

Keep mods out of the repository: they are other people's files.
"""
import os
import shutil
import subprocess
import sys

STORIES = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(os.path.dirname(STORIES))
SOURCES = [os.path.join(STORIES, "android", "java", "io", "github", "batinium", "sarecomp", "ModFormats.java"),
           os.path.join(STORIES, "android", "test", "ModFormatsCheck.java")]


def main():
    out = os.path.join(ROOT, "build", "stories", "android", "mods-check")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    subprocess.check_call(["javac", "-encoding", "UTF-8", "--release", "17", "-d", out] + SOURCES)
    slots = os.path.join(STORIES, "tools", "modslots", "mod_slots.txt")  # the slot tables, shared with tools/mods.py
    return subprocess.call(["java", "-cp", out, "io.github.batinium.sarecomp.ModFormatsCheck", "--slots", slots]
                           + [os.path.abspath(a) for a in sys.argv[1:]])


if __name__ == "__main__":
    sys.exit(main())
