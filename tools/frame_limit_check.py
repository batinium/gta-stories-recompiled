#!/usr/bin/env python3
"""The headless check of the frame limit (tests/frame_limit/check.cpp, src/core/timing/limit_schedule.h): a limit of 30 fps never makes a slow
device slower than it is without one, on a model of the game, the renderer and a 60 Hz screen with a made-up clock. No game.

    python3 tools/frame_limit_check.py

Exits non-zero on a failed check."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

if __name__ == "__main__":
    headless.run_check(__doc__, "frame_limit", ["tests/frame_limit/check.cpp"], deps=["src/core/timing/limit_schedule.h"], label="frame limit")
