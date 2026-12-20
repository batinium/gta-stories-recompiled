#!/usr/bin/env python3
"""The windowless setup step RecompLauncher runs (recomplauncher.json "prepare"): build the game(s) from the player's disc(s).

    python tools/prepare.py [--lcs-iso PATH] [--vcs-iso PATH] [--data DIR]
    GTAStoriesLauncher.exe --prepare [--lcs-iso=PATH] [--vcs-iso=PATH] [--data=DIR]    (the same, launcher/main.cpp)

recomplauncher.json runs this script through a small wrapper in this folder, because the release (the plain -source.zip,
decision 2026-12-03) carries no launcher program and no Python, and RecompLauncher only runs programs inside the release:
tools/prepare.cmd on Windows (the PC's Python through Windows' `py` launcher, else `python`) and tools/prepare.sh on
macOS and Linux (`python3`). The first step builds the launcher. RecompLauncher players need Python 3.8+ installed (and
git: the first build fetches the libraries with it; on a Mac both come with Apple's Command Line Tools). Not yet tried
with a real RecompLauncher (docs/RELEASING.md).

Never opens a window and never asks anything: everything comes from the arguments. A game whose disc was not given is
left alone (the player chose one game). For each disc given:
  - the launcher (GTAStoriesLauncher.exe; GTAStoriesLauncher.app on a Mac, GTAStoriesLauncher on Linux) is built first
    (`tools/build.py --launcher`) when it is missing or older than the launcher's source (launcher/, VERSION); a
    folder that brings a current one skips this;
  - the disc is checked (tools/vcs_disc.py: Vice City Stories SLUS_215.90, Liberty City Stories SLUS_214.23);
  - saves a release before 0.3.3 left in the player's own data folder are copied into RecompLauncher's, when that has none;
  - when the game in the build folder is current (tools/doctor.py's build check: source, generated code, CPU), nothing
    is built;
  - else `tools/build.py --game G --recompile-if-needed ISO --progress json` runs and its `@vcs {...}` events (toolchain.py)
    become the lines RecompLauncher reads: `progress 0.4 Text`, at least one a minute even when the build is silent.
With no disc at all, the launcher is still built (when it is missing or old), then the run stops with "No disc was chosen."
When the launcher and every game are current it prints `progress 1 Already built`. Exit 0 when it worked; otherwise nonzero with the reason
in plain words as the LAST lines (the launcher shows the last 10 lines). --data DIR: where prepare-done.json goes
(RecompLauncher's {data}; default: $RECOMPLAUNCHER_DATA, else the build folder). That marker names what was built; it is removed first and written
only after every game worked, so a run that was cut short never looks finished (recomplauncher.json: prepare.done).
"""
import argparse
import json
import os
import queue
import shutil
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
os.environ.pop("VCS_TOOLS_GAME", None)  # this tool handles both games: the tools it runs get --game
import toolchain as tc  # noqa: E402

MARKER = "prepare-done.json"
HEARTBEAT = 45  # seconds without a line from the build: repeat the last progress line (RecompLauncher stops a silent step after an hour)
GAME_NAMES = {"vcs": "Vice City Stories", "lcs": "Liberty City Stories", "launcher": "The launcher"}
GAME_SERIAL = {"vcs": "SLUS-21590", "lcs": "SLUS-21423"}

# where a build stage sits inside one game's build, as fractions (the first prefix that matches); the events' own
# progress fills each stage. Unknown stages leave the bar where it is.
STAGES = [
    ("launcher", 0.00, 0.12), ("dep_", 0.00, 0.12), ("download_", 0.00, 0.12), ("packages", 0.00, 0.12), ("shader_tools", 0.00, 0.12),
    ("disc", 0.12, 0.14), ("recompiler", 0.14, 0.22), ("translate", 0.22, 0.40), ("vu1", 0.40, 0.46),
    ("configure", 0.46, 0.50), ("compile", 0.50, 0.95), ("link", 0.95, 1.00),
]

# the tools' error codes (launcher/model/tasks.cpp's table) in the words a player can act on
ERRORS = {
    "no_disc": "No disc image was given. Pick your disc image (.iso) and set up again.",
    "disc_not_found": "The disc image is gone (moved or deleted). Pick it again and set up again.",
    "wrong_disc": "This is not the supported disc. Only the USA discs work: Vice City Stories (SLUS-21590) and Liberty City Stories (SLUS-21423).",
    "download_failed": "A download failed. The first build downloads its tools: check the internet connection and press Set Up again.",
    "network": "No connection. Check the internet connection and press Set Up again.",
    "disk_full": "The drive is full. Free some space (a build needs about 3 GB per game) and press Set Up again.",
    "path_too_long": "A path is too long for Windows. Install the game in a library folder with a shorter path, then set up again.",
    "file_locked": "A file was locked, often by an antivirus scanning the build or a cloud-synced folder. Press Set Up again; if it keeps happening, exclude the game's folder from the antivirus.",
    "out_of_memory": "The PC ran out of memory. Close other programs and press Set Up again; it continues where it stopped.",
    "file_dates": "Some files are dated in the future, so the build keeps starting over. Check the PC's clock and time zone, then press Set Up again.",
    "no_cmake": "CMake could not be found or downloaded. Check the internet connection and press Set Up again.",
    "missing_packages": "Packages the build needs are missing. Install them (the message above lists them), then press Set Up again.",
    "cpu_unsupported": "This processor is too old for the game (it needs SSE4.2: Intel Core i, 2008, or AMD Bulldozer, 2011, or newer).",
    "configure_failed": "Setting up the build failed. Open the full log, or copy it for a bug report.",
    "build_failed": "The build failed. Open the full log, or copy it for a bug report.",
    "recompiler_failed": "Recompiling the game failed. Open the full log, or copy it for a bug report.",
}


def out(text=""):
    try:
        print(text, flush=True)
    except (OSError, ValueError):  # no usable stdout (a caller that closed it): the exit code still says how it went
        pass


def progress_line(fraction, text):
    out("progress %.3g %s" % (max(0.0, min(1.0, fraction)), text))


def fail(*lines):
    """The reason, in words, as the last lines; exit 1."""
    for line in lines:
        out(line)
    sys.exit(1)


class Bar:
    """The overall progress of a run: one slice per game, a stage's place inside it, never going back."""

    def __init__(self, slot, slots):
        self.lo, self.hi = slot / slots, (slot + 1) / slots
        self.shown = self.lo
        self.stage = ""
        self.text = ""
        self.window = (0.0, 0.0)
        self.inside = 0.0

    def set_stage(self, stage_id, title):
        self.text = title
        for prefix, a, b in STAGES:
            if stage_id.startswith(prefix):
                self.window, self.inside = (a, b), 0.0
                break
        self.stage = stage_id

    def set_progress(self, done, total):
        if total and total > 0:
            self.inside = max(0.0, min(1.0, done / total))
        a, b = self.window
        return self.value(a + (b - a) * self.inside)

    def value(self, within_game):
        self.shown = max(self.shown, self.lo + (self.hi - self.lo) * min(1.0, within_game))
        return self.shown


def parse_event(line):
    if not line.startswith(tc.EVENT_PREFIX):
        return None
    try:
        data = json.loads(line[len(tc.EVENT_PREFIX):])
        return data if isinstance(data, dict) else None
    except ValueError:
        return None


# ---- what the build would do (replaced by the tests) -------------------------------------------------------------

def check_disc(game, iso):
    import vcs_disc
    return vcs_disc.check(iso, (game,))


def is_current(game, iso):
    """tools/doctor.py's build check for this game: True when the game in the build folder is built from this code."""
    cmd = [sys.executable, "-I", tc.tool("doctor.py"), "--json", "--game", game, "--iso", iso]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", cwd=tc.ROOT,
                           env=dict(os.environ, PYTHONUTF8="1"), timeout=600)
        report = json.loads(p.stdout.strip().splitlines()[-1])
    except (OSError, ValueError, IndexError, subprocess.TimeoutExpired):
        return False
    build = report.get("build") or {}
    return bool(build.get("built") and build.get("current"))


def launcher_name():
    """The launcher as tools/build.py --launcher leaves it in the repository root (recomplauncher.json: start.program)."""
    return "GTAStoriesLauncher.app" if tc.IS_MACOS else tc.exe("GTAStoriesLauncher")


def launcher_program():
    """The launcher's program file: on a Mac the one inside the .app (the bundle folder's own date says little)."""
    if tc.IS_MACOS:
        return os.path.join(tc.ROOT, "GTAStoriesLauncher.app", "Contents", "MacOS", "GTAStoriesLauncher")
    return os.path.join(tc.ROOT, launcher_name())


def launcher_current():
    """True when the launcher (launcher_program) is there and not older than any file in launcher/ or VERSION (an update
    that replaced the source leaves it older: the files' dates change when their bytes do)."""
    exe = launcher_program()
    if not os.path.exists(exe):
        return False
    newest = 0.0
    for base in (os.path.join(tc.ROOT, "launcher"),):
        for d, _, fs in os.walk(base):
            for f in fs:
                newest = max(newest, os.path.getmtime(os.path.join(d, f)))
    if os.path.isfile(os.path.join(tc.ROOT, "VERSION")):
        newest = max(newest, os.path.getmtime(os.path.join(tc.ROOT, "VERSION")))
    return os.path.getmtime(exe) >= newest


def build_command(game, iso):
    if game == "launcher":
        return [sys.executable, "-I", tc.tool("build.py"), "--launcher", "--progress", "json"]
    return [sys.executable, "-I", tc.tool("build.py"), "--game", game, "--recompile-if-needed", iso, "--progress", "json"]


def build_env():
    return dict(os.environ, PYTHONUTF8="1", PYTHONUNBUFFERED="1")


def run_build(game, bar):
    """Runs the build; prints `progress` lines. Returns (ok, error event or None, last lines, exit code)."""
    lines = queue.Queue()
    proc = subprocess.Popen(build_command(game, ARGS_ISO.get(game)), cwd=tc.ROOT, env=build_env(), stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")

    def pump():
        for line in proc.stdout:
            lines.put(line.rstrip("\r\n"))
        lines.put(None)

    threading.Thread(target=pump, daemon=True).start()
    error, tail, last_print = None, [], time.time()
    started = time.time()
    while True:
        try:
            line = lines.get(timeout=min(5, HEARTBEAT))
        except queue.Empty:
            if time.time() - last_print >= HEARTBEAT:
                progress_line(bar.shown, "%s (still working, %d min)" % (bar.text or "Building", (time.time() - started) // 60))
                last_print = time.time()
            continue
        if line is None:
            break
        event = parse_event(line)
        if event is None:
            if line.strip():
                tail = (tail + [line])[-12:]
                out(line)
            continue
        if "error" in event:
            error = event
        elif "stage" in event:
            bar.set_stage(str(event["stage"]), str(event.get("title") or event["stage"]))
            progress_line(bar.value(bar.window[0]), "%s: %s" % (GAME_NAMES[game], bar.text))
            last_print = time.time()
        elif "progress" in event:
            value = bar.set_progress(event.get("progress") or 0, event.get("total") or 0)
            if time.time() - last_print >= 2:  # the events come four a second: a line every couple of seconds is enough
                progress_line(value, "%s: %s%s" % (GAME_NAMES[game], bar.text or "Building",
                                                  " (%s)" % event["note"] if event.get("note") else ""))
                last_print = time.time()
    proc.wait()
    return proc.returncode == 0, error, tail, proc.returncode


# ---- the run ------------------------------------------------------------------------------------------------------

ARGS_ISO = {}


def reason(game, error, tail, code):
    """The failure in plain words: the tool's own message, then what to do."""
    name = GAME_NAMES[game]
    lines = []
    if error and error.get("log"):
        lines.append("The build's log: %s" % error["log"])
    elif tail:
        lines.extend(tail[-4:])
    if error:
        message = str(error.get("message") or "")
        help_text = ERRORS.get(str(error.get("error")), "")
        lines.append("%s: %s" % (name, message) if message else "%s failed." % name)
        if help_text:
            lines.append(help_text)
    else:
        lines.append("%s: the build stopped with code %s." % (name, code))
        lines.append("Open the full log, or copy it for a bug report, then press Set Up again.")
    if game == "launcher":
        lines.append("Building your own launcher on this PC failed (the log is %s). Open the full log, "
                     "or copy it for a bug report, then press Set Up again." % os.path.join("build", "build_launcher.log"))
    return lines


def adopt_old_saves(games):
    """[recomplauncher] 0.3.2 and older kept their saves in the player's own data folder also under RecompLauncher; since
    0.3.3 the game uses RecompLauncher's {data}. The old saves are copied there once, while the new card is empty."""
    managed = os.environ.get("RECOMPLAUNCHER_DATA")
    if not managed or os.environ.get("VCS_DATA_DIR"):
        return
    import backup
    for game in games:
        old = backup.own_data_dir(game)
        try:
            if backup.adopt_saves(old, os.path.join(os.path.abspath(managed), game.upper())):
                out("%s: your earlier saves were copied from %s (the originals stay there)" % (GAME_NAMES[game], old))
        except OSError as e:
            fail("%s: your earlier saves in %s could not be copied (%s). They are unchanged." % (GAME_NAMES[game], old, e),
                 "Close the game, check the free space, then press Set Up again.")


def require_git():
    """The first build fetches its libraries with git, unless the folder brings them (deps/). Without it CMake's own
    failure reads like a network problem."""
    if shutil.which("git") or os.path.isdir(tc.DEPS_DIR):
        return
    fail("Git is needed for the first build and was not found.",
         "Install it%s, restart RecompLauncher, then press Set Up again." % (
             " from git-scm.com or with: winget install Git.Git" if tc.IS_WINDOWS else " with your system's package manager"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lcs-iso", metavar="PATH", help="your Liberty City Stories disc image (.iso, USA, SLUS-21423)")
    ap.add_argument("--vcs-iso", metavar="PATH", help="your Vice City Stories disc image (.iso, USA, SLUS-21590)")
    ap.add_argument("--data", metavar="DIR", help="where prepare-done.json goes (default: $RECOMPLAUNCHER_DATA, else the build folder)")
    a = ap.parse_args(argv)
    data = os.path.abspath(a.data or os.environ.get("RECOMPLAUNCHER_DATA") or tc.BUILD)
    marker = os.path.join(data, MARKER)
    try:
        os.remove(marker)  # "remove before you write": a run cut short never looks finished
    except FileNotFoundError:
        pass
    except OSError as e:
        fail("Could not remove the old %s (%s)." % (marker, e), "Close what uses the game's folder and press Set Up again.")

    discs = [(g, p) for g, p in (("lcs", a.lcs_iso), ("vcs", a.vcs_iso)) if p]
    if not discs:
        # the launcher is built all the same: the folder then has its program (RecompLauncher's prepare.done names it),
        # and the player can choose the disc in it (Windows test 2026-12-01: nothing was built without a disc)
        if not launcher_current():
            require_git()
            bar = Bar(0, 1)
            progress_line(bar.lo, "%s: starting the build" % GAME_NAMES["launcher"])
            ok, error, tail, code = run_build("launcher", bar)
            if not ok:
                fail(*reason("launcher", error, tail, code))
            progress_line(bar.hi, "%s: built" % GAME_NAMES["launcher"])
        fail("No disc was chosen.", "Pick your Liberty City Stories and/or Vice City Stories disc image (.iso, USA) and press Set Up again.")
    ARGS_ISO.clear()
    for game, path in discs:
        path = os.path.abspath(os.path.expanduser(path))
        ARGS_ISO[game] = path
        check = check_disc(game, path)
        if not check.get("ok"):
            fail("%s: %s" % (GAME_NAMES[game], check.get("message") or "the disc image is not usable."),
                 "Pick the USA %s disc image (.iso, serial %s) and press Set Up again." % (GAME_NAMES[game], GAME_SERIAL[game]))
        out("%s: the disc is right (%s)" % (GAME_NAMES[game], check.get("title") or check.get("boot") or "ok"))

    adopt_old_saves([g for g, _ in discs])

    todo = [(g, p) for g, p in discs if not is_current(g, ARGS_ISO[g])]
    if not launcher_current():  # first: the games' build starts from the launcher's own folder
        todo.insert(0, ("launcher", None))
    if todo:
        require_git()
    built = {}
    for slot, (game, _) in enumerate(todo):
        bar = Bar(slot, len(todo))
        progress_line(bar.lo, "%s: starting the build" % GAME_NAMES[game])
        ok, error, tail, code = run_build(game, bar)
        if not ok:
            fail(*reason(game, error, tail, code))
        built[game] = {"built": time.strftime("%Y-%m-%dT%H:%M:%S%z")}
        progress_line(bar.hi, "%s: built" % GAME_NAMES[game])
        if game == "launcher" and not launcher_current():
            fail("The launcher was built, but %s is not there." % launcher_name(),
                 "Open the full log, or copy it for a bug report, then press Set Up again.")
    if not todo:
        progress_line(1, "Already built")
    else:
        progress_line(1, "Done")
    info = {"source": tc.source_version(), "games": sorted(g for g, _ in discs), "built_now": sorted(g for g in built if g != "launcher"),
            "launcher_built_now": "launcher" in built,
            "time": time.strftime("%Y-%m-%dT%H:%M:%S%z")}
    try:
        os.makedirs(data, exist_ok=True)
        with open(marker, "w", encoding="utf-8") as f:
            json.dump(info, f, indent=1)
    except OSError as e:
        fail("The game is built, but %s could not be written (%s)." % (marker, e), "Free some space or check the folder's permissions, then press Set Up again.")
    return 0


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass
    sys.exit(main())
