#!/usr/bin/env python3
"""A zip to attach to a bug report: the shared tools/report.py (its options: what goes in and what never does) for GTA Stories.

    python tools/report.py [OUT.zip]        default: build/stories/reports/report-<date>.zip
    python tools/report.py --game lcs       [lcs] Liberty City Stories': build/stories/lcs's logs, generated-lcs's stamp

[fork] Every text in the zip is scrubbed: your home folder becomes ~, your user name <user>, the disc's path <disc image>.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def _game_from_argv():
    """[lcs] --game before toolchain is imported: it picks the game's build folder (toolchain.GAME: build/lcs)."""
    for i, arg in enumerate(sys.argv[1:], 1):
        if arg == "--game" and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
        if arg.startswith("--game="):
            return arg.partition("=")[2]
    return None


if __name__ == "__main__" and _game_from_argv():
    os.environ["VCS_TOOLS_GAME"] = _game_from_argv()
import toolchain as tc  # noqa: E402
import games  # noqa: E402
import scrub  # noqa: E402  [fork] user name, home folder and disc path out of every text

shared = games.shared_module("report")
system_info, tail_bytes = shared.system_info, shared.tail_bytes  # tools/setup_report.py


def disc_paths():
    """[fork] The iso= values of every vcs.ini (both games' build folders, the source folder's): exact strings for scrub."""
    base = getattr(tc, "_BASE_BUILD", tc.BUILD)
    found = []
    for ini in (os.path.join(tc.BUILD, "vcs.ini"), os.path.join(base, "vcs.ini"), os.path.join(base, "lcs", "vcs.ini"),
                tc.ROOT_INI):
        try:
            with open(ini, encoding="utf-8", errors="replace") as f:
                found += scrub.iso_paths_from(f.read())
        except OSError:
            pass
    return found


def scrub_task_log(text):
    """`text` without the user's name, home folder and disc path (tools/setup_report.py)."""
    return scrub.scrub_task_log(text, iso_paths=disc_paths())


shared.disc_paths = disc_paths

if __name__ == "__main__":
    shared.main()
