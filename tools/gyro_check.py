#!/usr/bin/env python3
"""Gyro aiming's rules (tests/gyro/gyro_check.cpp, src/platform/gyro_aim.h, docs/CONTROLS.md "Gyro aiming"): builds the plain C++
integrator with this computer's compiler - no SDL, no pad, no game - and feeds it synthetic sensor samples: the angle is rate x time
at any sample rate and any poll rate, the dead zone swallows idle drift, a gap turns nothing, the modes (Off / While aiming / Always),
the mouse counts (direction, invert, gain) and the pad's and the phone's axes.

    python3 tools/gyro_check.py

The live half (a real pad or phone) is not covered. Exits non-zero on a failure.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

if __name__ == "__main__":
    headless.run_check(__doc__, "gyro_check", ["tests/gyro/gyro_check.cpp"], label="gyro-check",
                       deps=["src/platform/gyro_aim.h"])
