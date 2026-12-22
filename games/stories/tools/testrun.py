"""What every hidden test run of GTA Stories goes through before the game starts: a data folder of its own, never the player's, and the
test budget (tools/test_budget.py). Used by rig.py, run.py, lcs_test.py, scenes.py and the other tools here that start the game.

    import testrun
    testrun.prepare(env, exe)             # env gets VCS_DATA_DIR; ends the tool when the folder is the player's or the budget is used up
    testrun.wait(port, proc)              # until the game answers (it may queue for a game slot first), False when it ended or never did

The folder: `data`, else VCS_DATA_DIR in `env`, else build/stories/test-data (Liberty City: build/stories/lcs/test-data)."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402  (also puts the shared tools/ on the path)
import backup  # noqa: E402  own_data_dir: where the player's saves are
import gamectl  # noqa: E402
import test_budget  # noqa: E402


def default_data():
    return os.path.join(tc.BUILD, "test-data")


def players_folders():
    """What no test may write to: the data folders of an installed game, both cities, also under RecompLauncher."""
    own = os.path.dirname(backup.own_data_dir("vcs"))
    return [f for f in (own, os.path.join(os.path.dirname(own), "VCSRecomp"), os.environ.get("RECOMPLAUNCHER_DATA")) if f]


def is_players(folder):
    """True for a player's data folder, a folder inside one, and a folder that holds one."""
    a = os.path.join(os.path.realpath(folder), "").lower()
    return any(a.startswith(b) or b.startswith(a) for b in (os.path.join(os.path.realpath(f), "").lower() for f in players_folders()))


def own_folder(data):
    """`data` as an absolute path; ends the tool when it is the player's."""
    if is_players(data):
        print("[test run] NOT STARTED: %s is the player's own data folder (saves, settings, mods). Give a scratch folder, or none for %s."
              % (data, tc.show(default_data())), flush=True)
        sys.exit(2)
    return os.path.abspath(data)


def prepare(env, exe, data=None, port=None, counted=False):
    """Sets env["VCS_DATA_DIR"] and makes the folder, then asks the budget. port: the game outlives this tool (`start`, later `quit`), so
    ended(port) says when it stopped. counted: the tool that called this one asked already."""
    folder = own_folder(data or env.get("VCS_DATA_DIR") or default_data())
    env["VCS_DATA_DIR"] = folder
    if not counted:
        test_budget.allow(exe, port=port)
    os.makedirs(folder, exist_ok=True)
    return folder


ended = test_budget.ended


def wait(port, proc=None, timeout=600.0):
    end = time.time() + timeout
    while time.time() < end:
        if gamectl.available(port):
            return True
        if proc is not None and proc.poll() is not None:
            return False
        time.sleep(0.5)
    return False
