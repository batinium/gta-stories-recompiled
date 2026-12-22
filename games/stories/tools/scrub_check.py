#!/usr/bin/env python3
"""[fork] Headless test of tools/scrub.py and of the reports that use it (tools/report.py, tools/setup_report.py).

    python3 tools/scrub_check.py

Everything is made up here (a user "alice", a home folder in a temporary folder, a fake disc path): no game, no disc, no
network. Checks: Windows, macOS and Linux paths, the 8.3 short form, iso= / lcs_iso= lines, the user name in a log line
(and not inside a longer word), JSON-escaped paths, binary data left alone; then a real report.py zip and a real
setup_report.py file made from a fake build folder hold none of it.
"""
import json
import os
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import scrub  # noqa: E402
import toolchain as tc  # noqa: E402

HOME, USER = "/Users/alice", "alice"
failures = []


def check(ok, what):
    print("[%s] %s" % ("ok" if ok else "FAIL", what))
    if not ok:
        failures.append(what)


def s(text, isos=(), home=HOME, user=USER):
    return scrub.scrub_text(text, home=home, user=user, iso_paths=isos)


def unit():
    out = s("[vcs] data folder: /Users/alice/Library/Application Support/GTAStoriesRecomp")
    check(out == "[vcs] data folder: ~/Library/Application Support/GTAStoriesRecomp", "macOS home -> ~ (%s)" % out)

    out = s("save C:\\Users\\Alice\\AppData\\Roaming\\x and c:/users/alice/y and D:\\\\Users\\\\alice\\\\z", home="C:\\Users\\Alice")
    check("alice" not in out.lower() and out.count("~") == 3, "Windows home, any case and slash, JSON-escaped -> ~ (%s)" % out)

    out = s("temp C:\\Users\\ALICE~1\\AppData\\Local\\Temp\\cmake.log")
    check("ALICE" not in out and out.startswith("temp ~\\AppData"), "Windows 8.3 short form -> ~ (%s)" % out)

    out = s("cwd /home/alice/gta/build and /Users/bob/x and /home/carol/y", home="/home/alice")
    check(all(n not in out for n in ("alice", "bob", "carol")) and out.count("~") == 3,
          "Linux home and other users' folders -> ~ (%s)" % out)

    out = s("ini at /mnt/fast/alice-home/build/vcs.ini", home="/mnt/fast/alice-home")
    check(out == "ini at ~/build/vcs.ini", "a home folder outside /Users and /home -> ~ (%s)" % out)

    out = s("[vcs] player alice started; Alice again; alice_x goes (as SA: _ ends a word); malice and alice2 stay")
    check(out == "[vcs] player <user> started; <user> again; <user>_x goes (as SA: _ ends a word); malice and alice2 stay",
          "the user name alone in a log line -> <user>, not inside a longer word (%s)" % out)
    check(s("al and al", user="al") == "al and al", "a user name under 3 letters is left alone (as SA)")

    iso = "/Volumes/Games/My Disc (USA).iso"
    out = s("disc " + iso + " opened; other /tmp/x/vcs_usa.ISO too", isos=[iso])
    check("My Disc" not in out and "vcs_usa" not in out and out.count("<disc image>") == 2, "disc paths -> <disc image> (%s)" % out)

    win_iso = "E:\\PS2\\Vice City Stories.iso"
    out = s(json.dumps({"iso": win_iso, "time": 1}), isos=[win_iso])
    check("Vice City" not in out and '"iso": "<disc image>"' in out, "a JSON-escaped Windows disc path -> <disc image> (%s)" % out)

    ini = ("# settings\niso=/Users/alice/Games/Liberty City Stories (USA).iso\nlcs_iso = C:\\Users\\alice\\lcs\n"
           "iso=\nwidescreen=1\nmods_dir=/Users/alice/mods\n")
    out = scrub.scrub_ini(ini, home=HOME, user=USER)
    check("iso=<disc image>\n" in out and "lcs_iso = <disc image>\n" in out, "iso= / lcs_iso= lines -> <disc image>, the key stays")
    check("iso=\nwidescreen=1\n" in out and "mods_dir=~/mods" in out and "Liberty" not in out and "alice" not in out,
          "an empty iso= and the other lines stay, scrubbed (%r)" % out)

    out = s("mail alice.dev@example.org token=abc123 file /storage/emulated/0/Download/x.iso content://com.x/doc/7")
    check("example.org" not in out and "abc123" not in out and "Download" not in out and "com.x" not in out,
          "e-mail, token field, phone file locations removed (%s)" % out)

    blob = b"\x7fELF\0\0/Users/alice/x"
    check(scrub.scrub_bytes(blob, home=HOME, user=USER) == blob, "a binary file is left untouched")
    text = b"log \xff\xfe /Users/alice/x\n"
    check(scrub.scrub_bytes(text, home=HOME, user=USER) == b"log \xff\xfe ~/x\n", "odd bytes in a text are kept, the text scrubbed")

    out = scrub.scrub_task_log("adb -s R5CT12345 install; token: ghp_" + "a" * 30, home=HOME, user=USER)
    check("R5CT12345" not in out and "ghp_" not in out, "a setup log loses device serials and tokens (%s)" % out)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def reports():
    """report.py and setup_report.py, run for real on a fake home and build folder of a made-up user."""
    with tempfile.TemporaryDirectory(prefix="scrub_check_") as tmp:
        tmp = os.path.realpath(tmp)
        home = os.path.join(tmp, "alice")
        build = os.path.join(tmp, "build")
        iso = os.path.join(home, "Games", "My Vice Disc.iso")
        write(os.path.join(build, "vcs.ini"), "iso=%s\nwidescreen=1\n" % iso)
        write(os.path.join(build, "build_info.json"), json.dumps({"iso": iso, "build": os.path.join(home, "b")}))
        write(os.path.join(build, "run", "game-1.log"), "[vcs] user alice, data %s/Library, disc %s\n" % (home, iso))
        write(os.path.join(build, "build_launcher.log"),
              "[1/2] cc %s/src/a.cpp\n%s/src/a.cpp:3:5: error: use of undeclared identifier 'x'\nFAILED: a.o\n" % (home, home))
        env = dict(os.environ, HOME=home, USER="alice", LOGNAME="alice", USERNAME="alice", VCS_BUILD_DIR=build,
                   PYTHONDONTWRITEBYTECODE="1", RECOMP_GAME="stories")
        env.pop("VCS_TOOLS_GAME", None)

        out_zip = os.path.join(tmp, "report.zip")
        r = subprocess.run([sys.executable, os.path.join(HERE, "report.py"), out_zip], env=env, cwd=ROOT,
                           capture_output=True, text=True, timeout=600)
        check(r.returncode == 0 and os.path.isfile(out_zip), "report.py makes a zip" + ("" if r.returncode == 0 else ": " + r.stderr[-300:]))
        if os.path.isfile(out_zip):
            with zipfile.ZipFile(out_zip) as z:
                texts = {n: z.read(n).decode("utf-8", "replace") for n in z.namelist()}
            check("build/vcs.ini" in texts and "iso=<disc image>" in texts["build/vcs.ini"], "report.py: vcs.ini has iso=<disc image>")
            leaks = [n for n, t in texts.items() if "alice" in t.lower() or "My Vice Disc" in t or home in t or "alice" in n]
            check(not leaks, "report.py: no user name, home folder or disc path in any file%s" % (": " + ", ".join(leaks) if leaks else ""))
            log = texts.get("build/run/game-1.log", "")
            check("user <user>, data ~/Library, disc <disc image>" in log, "report.py: the game log is scrubbed (%s)" % log.strip())

        out_txt = os.path.join(tmp, "setup-report.txt")
        r = subprocess.run([sys.executable, tc.tool("setup_report.py"), "--step", "building the launcher",
                            "--code", "7", "--out", out_txt], env=env, cwd=ROOT, capture_output=True, text=True, timeout=600)
        check(r.returncode == 0 and os.path.isfile(out_txt), "setup_report.py writes setup-report.txt" + ("" if r.returncode == 0 else ": " + r.stderr[-300:]))
        check("undeclared identifier" in r.stdout and "build_launcher.log" in r.stdout, "setup_report.py shows the first error and the log")
        if os.path.isfile(out_txt):
            with open(out_txt, encoding="utf-8") as f:
                body = f.read()
            check("undeclared identifier" in body and "exit code: 7" in body, "setup-report.txt has the error and the exit code")
            check("alice" not in body.lower() and home not in body, "setup-report.txt has no user name or home folder")


def main():
    unit()
    reports()
    print("scrub_check %s" % ("FAILED (%d)" % len(failures) if failures else "ok"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
