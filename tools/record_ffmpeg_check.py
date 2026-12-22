#!/usr/bin/env python3
"""The recording's ffmpeg encoder without the game (tests/record_ffmpeg/check.cpp, src/core/capture/record_ffmpeg.cpp): sizes, a folder with a
space and a quote in its name, a gap of 5 s in the pictures, an ffmpeg that ends early, one that cannot join, one that refuses the size
and one that is not there. A recording must come out whole, or what there is of it with the reason. macOS / Linux, needs ffmpeg.

    python3 tools/record_ffmpeg_check.py

Exits non-zero on a failed check."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gamectl  # noqa: E402
import headless  # noqa: E402

# the second call of a recording (the joining) has -nostdin
EARLY = 'case "$*" in *-nostdin*) exec "%s" "$@";; esac\nhead -c 40000000 | "%s" "$@"\necho "the disk is full" >&2\nexit 1\n'
NO_JOIN = 'case "$*" in *-nostdin*) for f; do :; done; echo half > "$f"; echo "cannot join" >&2; exit 1;; esac\nexec "%s" "$@"\n'


def main():
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    ffmpeg, ffprobe = shutil.which("ffmpeg"), shutil.which("ffprobe")
    if os.name == "nt" or not ffmpeg or not ffprobe:
        print("SKIP: needs macOS or Linux with ffmpeg and ffprobe on the PATH")
        return 0
    exe = headless.build_test("record_ffmpeg", ["tests/record_ffmpeg/check.cpp", "src/core/capture/record_ffmpeg.cpp", "src/util/spawn.cpp"],
                              deps=["src/util/spawn.h", "src/core/capture/record_encoder.h"],
                              label="record ffmpeg")
    check = gamectl.Checks("  ")
    top = tempfile.mkdtemp(prefix="record_ffmpeg_")
    try:
        folder = os.path.join(top, "Bob's own recordings é")
        os.mkdir(folder)
        tools = []
        for name, text in (("early", EARLY % (ffmpeg, ffmpeg)), ("nojoin", NO_JOIN % ffmpeg)):
            path = os.path.join(top, name)
            with open(path, "w") as f:
                f.write("#!/bin/sh\n" + text)
            os.chmod(path, 0o755)
            tools.append(path)
        out = subprocess.run([exe, folder, ffmpeg, *tools], capture_output=True, text=True, timeout=300)
        result = {p[0]: (p[1] == "1", p[2]) for p in (line.split("|", 2) for line in out.stdout.splitlines())}
        files = sorted(os.listdir(folder))

        def of(name):
            return [f[len(name) + 1:] for f in files if f.startswith(name + ".")]

        def streams(name):
            r = subprocess.run([ffprobe, "-v", "error", "-show_entries", "stream=codec_name,width,height,duration", "-of", "csv=p=0",
                                os.path.join(folder, name)], capture_output=True, text=True)
            return r.stdout.split()

        for name, size, seconds in (("even", "640,448", 2.0), ("narrow", "1006,1080", 1.0), ("small", "16,16", 1.0), ("gap", "320,240", 6.0)):
            s = streams(name + ".mp4")
            check(result[name] == (True, "") and of(name) == ["mp4"], "%s: one file, no parts (%s %s)" % (name, result[name], of(name)))
            check(len(s) == 2 and s[0].startswith("h264," + size) and s[1].startswith("aac") and
                  all(abs(float(x.rsplit(",", 1)[1]) - seconds) < 0.12 for x in s), "%s: picture and sound of %.0f s (%s)" % (name, seconds, s))
        s = streams("early.mp4")
        check(not result["early"][0] and "the disk is full" in result["early"][1] and of("early") == ["audio.wav", "mp4"] and len(s) == 2,
              "early: what there is became the file, the sound is kept (%s %s %s)" % (result["early"][1], of("early"), s))
        check(not result["nojoin"][0] and "cannot join" in result["nojoin"][1] and of("nojoin") == ["audio.wav", "ffmpeg.txt", "video.mp4"] and
              len(streams("nojoin.video.mp4")) == 1, "nojoin: both parts are kept (%s %s)" % (result["nojoin"][1], of("nojoin")))
        check(not result["bad"][0] and "(" in result["bad"][1] and "audio.wav" in of("bad"), "bad: says why (%s %s)" % (result["bad"][1], of("bad")))
        check(not result["missing"][0] and "cannot start" in result["missing"][1] and not of("missing"), "missing: nothing left behind (%s %s)" % (
            result["missing"][1], of("missing")))
    finally:
        shutil.rmtree(top, ignore_errors=True)
    print("FAILED: %d" % len(check.fails) if check.fails else "all ok")
    return 1 if check.fails else 0


if __name__ == "__main__":
    sys.exit(main())
