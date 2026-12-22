#!/usr/bin/env python3
"""The in-game menus' language check (tests/gametext/gametext_check.cpp, src/ui/gametext.h): the file format, which language is
chosen (the setting, the launcher, the system), the lookup with its English fallback, {0} patterns, tagged texts, the search
that finds both the translated and the English word, and the F2 setting's value. Builds the plain C++ with this computer's
compiler - no SDL, no Dear ImGui, no game - and runs it.

    python3 tools/gametext_check.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

SOURCES = ["tests/gametext/gametext_check.cpp", "src/ui/gametext.cpp"]


def main():
    headless.run_check(__doc__, "gametext_check", SOURCES, label="gametext-check",
                       deps=["src/ui/gametext.h", "src/util/langfile.h"])


if __name__ == "__main__":
    main()
