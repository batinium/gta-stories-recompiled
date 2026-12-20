#!/usr/bin/env python3
"""Headless test of tools/prepare.py (RecompLauncher's setup step) and of RECOMPLAUNCHER=1 turning off the self-update.

    python tools/prepare_check.py

A fake build.py prints the `@vcs {...}` events of the real one, so no compiler, disc or network is needed. Checks: the
progress lines (0..1, never going back), `progress 1 Already built`, the marker file (written only after success, removed
at the start), the exit codes and the plain-words reason as the last line; then tools/update.py with RECOMPLAUNCHER=1.
"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import prepare  # noqa: E402

FAKE = r'''
import json, sys, time
def ev(**f): print("@vcs " + json.dumps(f), flush=True)
mode = sys.argv[1]
if mode.startswith("launcher-"):
    ev(stage="launcher", title="Building the launcher")
    print("launcher chatter", flush=True)
    if mode == "launcher-fail":
        ev(error="build_failed", message="the launcher stopped at 1 error", log="build/build_launcher.log")
        sys.exit(1)
    ev(stage="compile", title="Compiling")
    ev(progress=3, total=4, eta=1, note="files")
    ev(result="ok", exe="GTAStoriesLauncher.exe")
    sys.exit(0)
ev(stage="dep_cmake", title="Downloading CMake")
ev(progress=1, total=2, eta=None, note="MB")
print("some compiler chatter", flush=True)
ev(stage="translate", title="Recompiling the game")
ev(progress=50, total=100, eta=5, note="functions")
if mode == "fail":
    ev(error="build_failed", message="the build stopped at 3 errors", log="build/logs/build.log")
    sys.exit("error: the build stopped at 3 errors")
if mode == "crash":
    sys.exit(3)  # no error event: the reason says the exit code
if mode == "silent":
    time.sleep(3)
ev(stage="compile", title="Compiling")
ev(progress=90, total=100, eta=1, note="files")
ev(result="ok")
'''

failures = []


def check(ok, what):
    print("[%s] %s" % ("ok" if ok else "FAIL", what))
    if not ok:
        failures.append(what)


def run(argv, tmp, discs_ok=True, current=False, mode="ok", env=None, launcher=True, launcher_mode=None):
    """prepare.main(argv) with the build faked; returns (exit code, output lines)."""
    fake = os.path.join(tmp, "fake_build.py")
    with open(fake, "w", encoding="utf-8") as f:
        f.write(FAKE)
    saved = (prepare.check_disc, prepare.is_current, prepare.build_command, prepare.HEARTBEAT, prepare.launcher_current)
    state = {"launcher": launcher}
    prepare.launcher_current = lambda: state["launcher"]
    prepare.check_disc = lambda game, iso: ({"ok": True, "title": "GTA: test disc"} if discs_ok else
                                            {"ok": False, "message": "this disc is another game (SLUS_999.99)"})
    prepare.is_current = lambda game, iso: current
    def command(game, iso):
        if game == "launcher":
            state["launcher"] = launcher_mode != "nobuild"  # a build that finishes without leaving the exe
            return [sys.executable, fake, "launcher-" + (launcher_mode or "ok")]
        return [sys.executable, fake, mode]
    prepare.build_command = command
    if mode == "silent":
        prepare.HEARTBEAT = 1
    buf = io.StringIO()
    old_env = dict(os.environ)
    os.environ.update(env or {})
    code = 0
    try:
        with contextlib.redirect_stdout(buf):
            try:
                code = prepare.main(argv)
            except SystemExit as e:
                code = e.code if isinstance(e.code, int) else 1
    finally:
        os.environ.clear()
        os.environ.update(old_env)
        prepare.check_disc, prepare.is_current, prepare.build_command, prepare.HEARTBEAT, prepare.launcher_current = saved
    return code, buf.getvalue().splitlines()


def progress_values(lines):
    values = []
    for line in lines:
        if line.startswith("progress "):
            values.append(float(line.split()[1]))
    return values


def check_saves():
    """Saves a release before 0.3.3 left in the player's own data folder come along into RecompLauncher's, once."""
    import backup
    with tempfile.TemporaryDirectory() as tmp:
        old, managed, iso = os.path.join(tmp, "old"), os.path.join(tmp, "managed"), os.path.join(tmp, "x.iso")

        def write(path, text):
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
            os.utime(path, (1700000000, 1700000000))

        def read(path):
            if not os.path.isfile(path):
                return None
            with open(path, encoding="utf-8") as f:
                return f.read()

        slot = os.path.join("mc0", "BASLUS-21590GTA40001", "1 Soldier")
        write(os.path.join(old, "VCS", slot), "old save")
        write(os.path.join(old, "VCS", "save_shots", "slot1.png"), "shot")
        os.makedirs(os.path.join(managed, "VCS", "mc0"))  # an empty card, as a first start leaves it
        real = backup.own_data_dir
        backup.own_data_dir = lambda game: os.path.join(old, game.upper())
        env = {"RECOMPLAUNCHER_DATA": managed}
        new = os.path.join(managed, "VCS", slot)
        try:
            code, lines = run(["--vcs-iso", iso, "--lcs-iso", iso], tmp, current=True, env=env)
            check(code == 0 and read(new) == "old save" and any("earlier saves were copied" in l for l in lines), "old saves: copied")
            check(os.path.isfile(new) and int(os.path.getmtime(new)) == 1700000000, "old saves: the save keeps its date")
            check(read(os.path.join(managed, "VCS", "save_shots", "slot1.png")) == "shot", "old saves: the pictures too")
            check(read(os.path.join(old, "VCS", slot)) == "old save", "old saves: the originals stay")
            check(not os.path.exists(os.path.join(managed, "VCS", "saves-copy.tmp")), "old saves: no working folder left")
            check(not os.path.exists(os.path.join(managed, "LCS")), "old saves: a game without any gets nothing")
            write(new, "newer save")
            code, lines = run(["--vcs-iso", iso], tmp, current=True, env=env)
            check(code == 0 and read(new) == "newer save", "old saves: a card with saves is never touched")
            # a copy that was cut short: the leftover goes, the copy is done again
            import shutil
            shutil.rmtree(os.path.join(managed, "VCS", "mc0"))
            write(os.path.join(managed, "VCS", "saves-copy.tmp", "mc0", "half"), "x")
            code, lines = run(["--vcs-iso", iso], tmp, current=True, env=env)
            check(code == 0 and read(new) == "old save" and not os.path.exists(os.path.join(managed, "VCS", "mc0", "half")),
                  "old saves: an interrupted copy is done again")
            shutil.rmtree(managed)
            code, lines = run(["--vcs-iso", iso, "--data", os.path.join(tmp, "d")], tmp, current=True)
            check(code == 0 and not os.path.exists(managed), "old saves: nothing is copied outside RecompLauncher")
        finally:
            backup.own_data_dir = real


def check_release_name():
    """The name RecompLauncher gets must pass its own rules (elripalda/RecompLauncher, src-tauri/src/assets.rs): no word it
    reads as "not the game", "a tool" or "another system"; and neither updater may take it for its own file."""
    import re
    import release
    import update
    name = release.recomplauncher_name("1.2.3")
    words = set(re.findall(r"[a-z0-9]+", name.lower()))
    refused = {"source", "sources", "src", "symbols", "debug", "dbg", "pdb", "devel", "toolchain", "setup", "installer", "install",
               "android", "ios", "windows", "win", "pc", "linux", "mac", "macos", "arm64", "x64", "server", "tools", "tool"}
    check(name.endswith(".zip") and not words & refused, "RecompLauncher's file name: %s" % name)
    check(not name.endswith((update.SOURCE_SUFFIX, "-windows.zip", "-macos-arm64.dmg", "-x86_64.AppImage")),
          "RecompLauncher's file is no update for a source or a prebuilt install")


def check_missing_deps():
    """An update that takes deps/ away (0.3.2 had it): the CMake cache forgets it, and only it."""
    tc = prepare.tc
    with tempfile.TemporaryDirectory() as tmp:
        there, gone = os.path.join(tmp, "there"), os.path.join(tmp, "gone")
        os.makedirs(there)
        cache = os.path.join(tmp, "CMakeCache.txt")

        def write(*lines):
            with open(cache, "w", encoding="utf-8") as f:
                f.write("\n".join(lines) + "\n")

        write("//the optimisation", "PS2X_LTO:STRING=THIN", "", "//When not empty, overrides", "// where to find it",
              "FETCHCONTENT_SOURCE_DIR_SDL3:PATH=" + gone, "", "FFMPEG_PREBUILT_URL:STRING=" + gone + ".zip", "",
              "//Disables all attempts", "FETCHCONTENT_FULLY_DISCONNECTED:BOOL=ON")
        with contextlib.redirect_stdout(io.StringIO()):
            stale = tc.stale_tools(tmp)
        check(stale and tc.cached_value(tmp, "FETCHCONTENT_SOURCE_DIR_SDL3") is None and tc.cached_value(tmp, "FFMPEG_PREBUILT_URL") is None
              and tc.cached_value(tmp, "FETCHCONTENT_FULLY_DISCONNECTED") is None and tc.cached_value(tmp, "PS2X_LTO") == "THIN",
              "deps/ gone: the cache forgets it and keeps the rest")
        with open(cache, encoding="utf-8") as f:
            help_lines = [line.strip() for line in f if line.startswith("//")]
        check(help_lines == ["//the optimisation"], "deps/ gone: no help line without its entry (CMake refuses those): %s" % help_lines)
        check(not tc.stale_tools(tmp), "deps/ gone: only once")
        write("FETCHCONTENT_SOURCE_DIR_SDL3:PATH=" + there, "FETCHCONTENT_FULLY_DISCONNECTED:BOOL=ON")
        check(not tc.stale_tools(tmp) and tc.cached_value(tmp, "FETCHCONTENT_FULLY_DISCONNECTED") == "ON", "deps/ there: the cache stays")


def check_pkg_config():
    """Issue 36: without pkg-config the launcher's list named only libraries that were installed already."""
    tc = prepare.tc
    saved = (tc.IS_MACOS, tc._linux_family, tc._which, tc._is_steamos)
    try:
        tc.IS_MACOS, tc._linux_family, tc._which = False, lambda: 2, lambda name, env: None
        missing = tc.linux_missing({}, tc.LAUNCHER_LINUX_DEPS)
        check(missing[0] == ("pkg-config", "pkgconf"), "no pkg-config: it is named first: %s" % (missing[0],))
        for steamos in (False, True):
            tc._is_steamos = lambda: steamos
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                ok = tc.check_linux_deps({}, tc.LAUNCHER_LINUX_DEPS)
            check(not ok and " pkgconf " in buf.getvalue() and ("--needed" in buf.getvalue()) == (not steamos),
                  "no pkg-config: the command installs it%s" % (" (SteamOS: without --needed)" if steamos else ""))
        both = tc.linux_packages_command([("a", "pkgconf x"), ("b", "pkgconf")])
        check(both.count("pkgconf") == 1, "a package is named once")
    finally:
        tc.IS_MACOS, tc._linux_family, tc._which, tc._is_steamos = saved


def main():
    with tempfile.TemporaryDirectory() as tmp:
        data = os.path.join(tmp, "data")
        os.makedirs(data)
        marker = os.path.join(data, prepare.MARKER)
        iso = os.path.join(tmp, "x.iso")

        # no disc: a reason, nonzero
        code, lines = run(["--data", data], tmp)
        check(code != 0 and lines and "No disc" in lines[0] and lines[-1].startswith("Pick your"), "no disc: nonzero, plain words last: %r" % (lines[-1:],))
        check(not os.path.exists(marker), "no disc: no marker")

        # no disc, no launcher (a fresh source folder, no disc yet): the launcher is built, then no disc
        code, lines = run(["--data", data], tmp, launcher=False)
        check(code != 0 and "launcher chatter" in "\n".join(lines) and lines[-1].startswith("Pick your")
              and not os.path.exists(marker), "no disc, no launcher: launcher built, then no disc: %r" % (lines[-1:],))

        # a stale marker goes at the start, even when the run fails
        with open(marker, "w") as f:
            f.write("{}")
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, discs_ok=False)
        check(code != 0 and not os.path.exists(marker), "wrong disc: nonzero, the old marker removed")
        check("SLUS-21590" in lines[-1] and "press Set Up again" in lines[-1], "wrong disc: the last line says what to do: %r" % lines[-1])

        # everything current: Already built, no build, marker
        code, lines = run(["--vcs-iso=" + iso, "--lcs-iso=" + iso, "--data=" + data], tmp, current=True)
        check(code == 0 and lines[-1] == "progress 1 Already built", "current: exit 0, `progress 1 Already built`: %r" % lines[-1])
        check(not any("chatter" in l for l in lines), "current: nothing was built")
        info = json.load(open(marker)) if os.path.isfile(marker) else {}
        check(info.get("games") == ["lcs", "vcs"] and info.get("built_now") == [], "current: marker names the games: %s" % info)

        # a build: the events become progress lines, in order, never back, marker last
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--lcs-iso", iso, "--vcs-iso", iso, "--data", data], tmp)
        values = progress_values(lines)
        check(code == 0 and values and values == sorted(values) and all(0 <= v <= 1 for v in values) and values[-1] == 1,
              "build: exit 0, progress lines %s" % values)
        check(any(l.startswith("progress ") and "Liberty City Stories" in l for l in lines) and
              any(l.startswith("progress ") and "Vice City Stories" in l for l in lines), "build: both games reported")
        check(any("chatter" in l for l in lines) and not any(l.startswith("@vcs") for l in lines), "build: the log passes, the events don't")
        info = json.load(open(marker)) if os.path.isfile(marker) else {}
        check(info.get("built_now") == ["lcs", "vcs"], "build: marker after success: %s" % info)

        # a silent stretch: a line every HEARTBEAT seconds
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, mode="silent")
        check(code == 0 and any("still working" in l for l in lines), "silent build: a heartbeat progress line")

        # a failure: nonzero, the reason last, no marker
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, mode="fail")
        check(code != 0 and not os.path.exists(marker), "failed build: nonzero, no marker")
        check("log for a bug report" in lines[-1] or "full log" in lines[-1], "failed build: plain words last: %r" % lines[-1])
        check(any("the build stopped at 3 errors" in l for l in lines), "failed build: the tool's message is there")

        # a build that stops without an error event: the reason gives its exit code (not the word "nonzero")
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, mode="crash")
        check(code != 0 and any("stopped with code 3." in l for l in lines), "crashed build: its exit code: %r" % lines[-3:])

        # the launcher is missing (a fresh source folder): built first, then the game; the bar never goes back
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, launcher=False)
        values = progress_values(lines)
        text = "\n".join(lines)
        check(code == 0 and values == sorted(values) and values[-1] == 1, "launcher missing: exit 0, progress %s" % values)
        check(text.index("launcher chatter") < text.index("some compiler chatter"), "launcher missing: the launcher builds before the game")
        check(any(l.startswith("progress ") and "The launcher" in l for l in lines), "launcher missing: a progress line for the launcher")
        info = json.load(open(marker)) if os.path.isfile(marker) else {}
        check(info.get("launcher_built_now") is True and info.get("built_now") == ["vcs"], "launcher missing: marker: %s" % info)

        # the launcher missing, the game current: only the launcher is built (not "Already built")
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, launcher=False, current=True)
        check(code == 0 and "launcher chatter" in "\n".join(lines) and lines[-1] == "progress 1 Done"
              and not any("some compiler chatter" in l for l in lines), "launcher only: built, the game not: %r" % lines[-1])

        # the launcher present and current, the game current: Already built (the earlier test), no launcher build
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, current=True, launcher=True)
        check(lines[-1] == "progress 1 Already built" and "launcher chatter" not in "\n".join(lines), "launcher current: not rebuilt")

        # the launcher build fails: nonzero, plain words last, no marker, the game is not started
        if os.path.exists(marker):
            os.remove(marker)
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, launcher=False, launcher_mode="fail")
        check(code != 0 and not os.path.exists(marker), "launcher build failed: nonzero, no marker")
        check("build_launcher.log" in lines[-1] and "press Set Up again" in lines[-1], "launcher build failed: plain words last: %r" % lines[-1])
        check(not any("some compiler chatter" in l for l in lines), "launcher build failed: the game build did not start")

        # a launcher build that ends without the exe
        code, lines = run(["--vcs-iso", iso, "--data", data], tmp, launcher=False, launcher_mode="nobuild")
        check(code != 0 and "is not there" in "\n".join(lines), "launcher build without an exe: refused: %r" % lines[-2:])

        # launcher_current itself: dates
        import tempfile as _t
        fake_root = _t.mkdtemp()
        os.makedirs(os.path.join(fake_root, "launcher"))
        src = os.path.join(fake_root, "launcher", "a.cpp")
        old_root = prepare.tc.ROOT
        prepare.tc.ROOT = fake_root
        exe = prepare.launcher_program()  # on a Mac the program inside GTAStoriesLauncher.app
        try:
            open(src, "w").close()
            check(not prepare.launcher_current(), "launcher_current: no exe -> False")
            os.makedirs(os.path.dirname(exe), exist_ok=True)
            open(exe, "w").close()
            os.utime(src, (1000, 1000)); os.utime(exe, (2000, 2000))
            check(prepare.launcher_current(), "launcher_current: exe newer than the source -> True")
            os.utime(src, (3000, 3000))
            check(not prepare.launcher_current(), "launcher_current: source newer (an update) -> False")
        finally:
            prepare.tc.ROOT = old_root

        # RECOMPLAUNCHER_DATA is where the marker goes without --data
        code, lines = run(["--vcs-iso", iso], tmp, current=True, env={"RECOMPLAUNCHER_DATA": data})
        check(code == 0 and os.path.isfile(marker), "RECOMPLAUNCHER_DATA: the marker is written there")

    # the real script: no disc at all, and a disc that is not there (no build, no network)
    for argv, want in (([], "No disc"), (["--vcs-iso", os.path.join(tempfile.gettempdir(), "no-such.iso")], "file not found")):
        p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "prepare.py")] + argv + ["--data", tempfile.mkdtemp()],
                           capture_output=True, text=True)
        last = p.stdout.strip().splitlines()[-1] if p.stdout.strip() else ""
        check(p.returncode != 0 and "Traceback" not in p.stderr and bool(last), "prepare.py %s: exit %d, last line %r" % (argv[:1], p.returncode, last))
        check(want in p.stdout, "prepare.py %s: says %r" % (argv[:1], want))

    # recomplauncher.json: one file for Windows, macOS and Linux. RecompLauncher runs the first program entry that is a
    # file in the install folder (no PATH lookup), so the Windows wrapper is named with a backslash: a path only on Windows.
    root = os.path.dirname(HERE)
    with open(os.path.join(root, "recomplauncher.json"), encoding="utf-8") as f:
        rl = json.load(f)
    programs = rl["prepare"]["program"]
    check(programs == ["tools\\prepare.cmd", "tools/prepare.sh"], "recomplauncher.json: prepare.program %r" % programs)
    picked = next((p for p in programs if os.path.isfile(os.path.join(root, p))), None)  # as RecompLauncher looks
    want = "tools\\prepare.cmd" if os.name == "nt" else "tools/prepare.sh"
    check(picked == want, "recomplauncher.json: this system runs %r (want %r)" % (picked, want))
    check(not any("{install}" in a or "prepare.py" in a for a in rl["prepare"]["args"]), "recomplauncher.json: args are prepare.py's own")
    check(rl["prepare"].get("done") == ["{data}/prepare-done.json"], "recomplauncher.json: done is the marker only (no per-system exe)")
    check(prepare.launcher_name() in rl["start"]["program"], "recomplauncher.json: start.program names %s" % prepare.launcher_name())
    check(set(rl.get("system", {})) == {"windows", "macos", "linux"}, "recomplauncher.json: system for all three")
    with open(os.path.join(HERE, "prepare.cmd"), "rb") as f:
        cmd = f.read()
    check(b"\r\n" in cmd and b"\n" not in cmd.replace(b"\r\n", b""), "prepare.cmd has CRLF line ends")
    if os.name != "nt":
        sh = os.path.join(HERE, "prepare.sh")
        check(os.access(sh, os.X_OK), "prepare.sh is executable (the zip keeps the mode)")
        p = subprocess.run([sh, "--help"], capture_output=True, text=True, timeout=60)
        check(p.returncode == 0 and "--vcs-iso" in p.stdout, "prepare.sh --help runs prepare.py with python3: exit %d" % p.returncode)

    check_saves()
    check_release_name()
    check_missing_deps()
    check_pkg_config()

    # RECOMPLAUNCHER=1: the self-update is off (tools/update.py)
    env = dict(os.environ, RECOMPLAUNCHER="1", VCS_PROGRESS="json")
    p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "update.py"), "check"], capture_output=True, text=True, env=env, timeout=60)
    event = next((json.loads(l[5:]) for l in p.stdout.splitlines() if l.startswith("@vcs ")), {})
    check(p.returncode == 0 and event.get("newer") is False and "RecompLauncher keeps this up to date" in event.get("message", ""),
          "update.py check under RecompLauncher: newer=False, message: %s" % event)
    p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "update.py"), "apply"], capture_output=True, text=True, env=env, timeout=60)
    check(p.returncode != 0 and "RecompLauncher keeps this up to date" in p.stdout + p.stderr, "update.py apply under RecompLauncher: refused: %s" % (p.stderr.strip().splitlines() or [""])[-1])
    p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "update.py"), "apply", "--zip", "x.zip"], capture_output=True, text=True, env=env, timeout=60)
    check(p.returncode != 0 and "RecompLauncher keeps this up to date" in p.stdout + p.stderr, "update.py apply --zip: refused too")

    print("prepare_check %s" % ("FAILED (%d)" % len(failures) if failures else "ok"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
