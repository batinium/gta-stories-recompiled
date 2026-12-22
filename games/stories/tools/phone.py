#!/usr/bin/env python3
"""The phone from this computer, for GTA Stories' app: tools/phone.py --game stories, whose help says what every command does
(status, devices, install, copy-to, open, select, log). `--game vcs|lcs` says whose game pack is meant.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402  the shared toolchain set up for Stories

tc.phone_tool(__name__, "phone", {})
