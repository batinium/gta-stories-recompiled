#!/usr/bin/env python3
"""Where a game without San Andreas' data home (tools/sa_paths.py) keeps its saves, settings and pictures, and another place for them.

    python3 tools/data_dir.py show                 the folder, and why it is that one
    python3 tools/data_dir.py set FOLDER           keep them in FOLDER from now on
    python3 tools/data_dir.py reset                back to the usual place

The choice is one line in location.txt in the usual folder; the game (src/util/sa_home.h userDataFolder), the launcher and the tools
(tools/games.py saves_folder) read it. What is there now is copied along, never deleted: a FOLDER that already has saves is used as it is, and
what `reset` finds in the usual place goes into its backups/ first. Which game: RECOMP_GAME (the launcher sets it).
"""
import argparse
import datetime
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import games  # noqa: E402

GAME = games.use_tools()
import toolchain as tc  # noqa: E402

POINTER = "location.txt"
CARDS = ("mc0", "mc1")
STAY = (POINTER, "cache")  # not copied: the choice itself, and what the game makes again from the disc


def usual():
    return games.system_data_folder(GAME["data_folder"]["name"])


def same_folder(a, b):
    return os.path.normcase(os.path.realpath(a)) == os.path.normcase(os.path.realpath(b))


def has_saves(folder):
    """A memory card in `folder` or in a game's folder in it (GTA Stories: VCS, LCS)."""
    inner = [os.path.join(folder, d) for d in os.listdir(folder)] if os.path.isdir(folder) else []
    return any(os.path.isdir(os.path.join(d, c)) and os.listdir(os.path.join(d, c)) for d in [folder] + inner for c in CARDS)


def where_now():
    chosen = os.environ.get(GAME["data_folder"]["variable"])
    if chosen:
        why = "env"
    elif games.data_base(GAME) != games.data_base(GAME, managed=False):
        why = "recomplauncher"
    else:
        why = "usual" if same_folder(games.data_base(GAME), usual()) else "chosen"
    return {"folder": chosen or games.data_base(GAME), "why": why, "usual": usual()}


def target_of(text):
    """The folder `text` means: itself when it is new, empty or already holds this game's data, else a folder of ours in it."""
    path = os.path.abspath(os.path.expandvars(os.path.expanduser(text.strip().strip('"'))))
    if same_folder(path, tc.ROOT) or os.path.normcase(path).startswith(os.path.normcase(tc.ROOT) + os.sep):
        tc.fail("this folder is inside the game's own folder, which an update replaces: choose another one", "bad_folder")
    if os.path.isdir(path) and os.listdir(path) and not has_saves(path) and not same_folder(path, usual()):
        path = os.path.join(path, GAME["data_folder"]["name"])
    if os.path.isfile(path):
        tc.fail(path + " is a file, not a folder", "bad_folder")
    return path


def copy_along(source, target):
    """Everything of `source` into `target`; what `target` has of the same name goes into its backups/ first. Returns the number of files."""
    aside = os.path.join(target, "backups", "before-move-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
    count = 0
    for name in sorted(os.listdir(source)) if os.path.isdir(source) else []:
        old, new = os.path.join(source, name), os.path.join(target, name)
        if name in STAY or same_folder(old, target) or os.path.realpath(target).startswith(os.path.realpath(old) + os.sep):
            continue
        if name == "backups":
            shutil.copytree(old, new, dirs_exist_ok=True)
            continue
        if os.path.exists(new):
            os.makedirs(aside, exist_ok=True)
            shutil.move(new, os.path.join(aside, name))
        if os.path.isdir(old):
            shutil.copytree(old, new)
            count += sum(len(files) for _, _, files in os.walk(new))
        else:
            shutil.copy2(old, new)
            count += 1
    return count


def move_to(target):
    import backup
    now = where_now()
    if now["why"] in ("env", "recomplauncher"):
        tc.fail("another program chose this folder for this run (%s): it can't be changed here" % now["folder"], "bad_folder")
    if backup.game_running():
        tc.fail("the game is running: quit it first (it keeps your saves open)", "game_running")
    count = 0
    if not same_folder(now["folder"], target):
        tc.stage("copy", "Copying your saves and settings")
        try:
            os.makedirs(target, exist_ok=True)
            if same_folder(target, usual()) or not has_saves(target):
                count = copy_along(now["folder"], target)
        except OSError as e:  # (shutil.Error too) the old place stays the one in use
            tc.fail("%s can't be used: %s" % (target, e), "bad_folder")
    pointer = os.path.join(usual(), POINTER)
    if same_folder(target, usual()):
        if os.path.isfile(pointer):
            os.remove(pointer)
    else:
        os.makedirs(usual(), exist_ok=True)
        with open(pointer, "w", encoding="utf-8", newline="\n") as f:
            f.write(target + "\n")
    print("[data] your saves and settings are in %s now (%d files copied); %s is left as it was" % (target, count, now["folder"]))
    tc.event(result="ok", folder=target, copied=count)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", nargs="?", choices=("show", "set", "reset"), default="show")
    ap.add_argument("folder", nargs="?")
    ap.add_argument("--game", help=argparse.SUPPRESS)  # one folder for all of a launcher's games
    ap.add_argument("--progress", choices=("text", "json"), default="text", help="json: events for the launcher")
    a = ap.parse_args()
    if a.progress == "json":
        tc.set_json_progress()
    if GAME["data_home"]:
        sys.exit("San Andreas keeps everything in its data home: python3 tools/sa_paths.py")
    if a.command == "set":
        if not a.folder:
            ap.error("which folder?")
        move_to(target_of(a.folder))
    elif a.command == "reset":
        move_to(usual())
    else:
        now = where_now()
        why = {"env": "set by " + GAME["data_folder"]["variable"], "recomplauncher": "chosen by RecompLauncher", "chosen": "chosen by you",
               "usual": "the usual place"}[now["why"]]
        print("data:   %s (%s)" % (now["folder"], why))
        print("build:  " + tc.BUILD)
        print("source: " + tc.ROOT)
        tc.event(result="ok", **now)


if __name__ == "__main__":
    main()
