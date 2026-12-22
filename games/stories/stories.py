#!/usr/bin/env python3
"""GTA Stories (Liberty City Stories and Vice City Stories, PS2, USA): the launcher and the two games.

    python3 games/stories/stories.py launcher                        GTAStoriesLauncher in the repository root (launcher/ with
                                                                     Stories' face); it does everything below by itself
    python3 games/stories/stories.py all  --game lcs|vcs [ISO]       recompile the disc when needed, then build
    python3 games/stories/stories.py recompile --game lcs|vcs [ISO]  the disc's code -> generated-lcs/ or generated-vcs/ (never committed)
    python3 games/stories/stories.py build --game lcs|vcs            generated code -> build/stories/lcs/lcs or build/stories/vcs

More options (--quick, --opt, ...) go on to games/stories/tools/build.py or recompile.py, which do the work.
"""
import argparse
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))
import slots  # noqa: E402  one build at a time


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=("launcher", "all", "recompile", "build"))
    ap.add_argument("iso", nargs="?")
    ap.add_argument("--game", choices=("lcs", "vcs"))
    a, rest = ap.parse_known_args()
    if a.command == "launcher":
        script, args = "build.py", ["--launcher"]
    elif not a.game:
        ap.error("say which city: --game lcs or --game vcs")
    else:
        script = "recompile.py" if a.command == "recompile" else "build.py"
        args = ["--game", a.game] + (["--recompile-if-needed"] if a.command == "all" else [])
    if a.command != "launcher" and a.iso:
        args.append(str(Path(a.iso).resolve()))
    slots.acquire("build")  # one compile at a time with the other work on this computer
    sys.exit(subprocess.call([sys.executable, str(HERE / "tools" / script)] + args + rest))


if __name__ == "__main__":
    main()
