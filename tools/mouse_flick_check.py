#!/usr/bin/env python3
"""When the mouse was flicked (tests/mouse_flick/mouse_flick_check.cpp, src/core/input/mouse_flick.h): trembling, slow drifts, single and
double flicks and flicks upward, at 30, 60, 144 and 1000 pictures a second. No mouse, no game.

    python3 tools/mouse_flick_check.py

How it feels in the hand is not covered. Exits non-zero on a failure.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

if __name__ == "__main__":
    headless.run_check(__doc__, "mouse_flick_check", ["tests/mouse_flick/mouse_flick_check.cpp"], label="mouse-flick-check",
                       deps=["src/core/input/mouse_flick.h"])
