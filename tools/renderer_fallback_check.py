#!/usr/bin/env python3
"""The renderer fallback (docs/LAUNCHER.md "Graphics", src/render/backend_choice.h), headless: display.renderer=1 on a build
without Vulkan, on a PC with no Vulkan driver or with a refused device starts with Direct3D 11 and says so once; sa.ini is
not touched (the game only reads it). Builds tests/renderer_fallback with this computer's C++ compiler; no game, no window.

Usage:  python3 tools/renderer_fallback_check.py
"""
import headless

if __name__ == "__main__":
    headless.run_check(__doc__, "renderer_fallback_check", ["tests/renderer_fallback/renderer_fallback_check.cpp"],
                       deps=["src/render/backend_choice.h"], flags=("-std=c++17", "-O1", "-Wall"), label="renderer-fallback")
