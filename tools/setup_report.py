#!/usr/bin/env python3
"""What the start scripts (start.sh, start-windows.bat) show when setup stops before there is a launcher: the first error
and the last lines of the build log, where the full log is, and one text file, setup-report.txt, to attach to an issue.
Nothing is sent anywhere. The file has your user name and home folder taken out (tools/bugreport.py's scrubbing, as the
launcher's own report). Standard library only.

    python3 tools/setup_report.py --step "building the launcher" [--code 1] [--out FILE]
    python3 tools/setup_report.py --first-start        say what a first start does (nothing once the launcher is built)
    python3 tools/setup_report.py --check-platform     exit 3 with the reason where the build cannot work (SteamOS)

The logs are the ones the build keeps in build/ (configure_launcher.log, build_launcher.log, configure.log, build.log) and
build/last-error.txt, the last `error:` line of tools/toolchain.py's fail().
"""
import argparse
import datetime
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import games  # noqa: E402

GAME = games.use_tools()  # its names; `import report` and `import toolchain` give the game's own where it has them
import report  # noqa: E402  scrub_task_log, system_info, tail_bytes
import toolchain as tc  # noqa: E402

LOGS = ["configure_launcher.log", "build_launcher.log", "configure.log", "build.log"]
ISSUES = "https://github.com/%s/issues/new/choose" % GAME["repository"]
FIRST = re.compile(r"(: (fatal )?error:|CMake Error|ld(\.lld)?: error|undefined reference|Could NOT find|ninja: error|"
                   r"No such file or directory)", re.IGNORECASE)
FALLBACK = re.compile(r"(\berror\b|^FAILED:|Traceback)", re.IGNORECASE)
REPORT = os.path.join(tc.ROOT, "setup-report.txt")
# sizes and times the project documents: 3 GB free is tools/doctor.py's NEED_FREE, ~1 GB the Windows compiler and tools
# (docs/LAUNCHER.md), 6 minutes the first game build on an M5 Pro Mac (docs/LAUNCHER.md)
FIRST_START = ("First start: this downloads the build tools and the libraries (internet needed, about 1 GB on Windows) "
               "and builds the launcher, which takes several minutes. About 3 GB of disk space is needed. Building the "
               "game later from your disc took about 6 minutes on a fast Mac and takes longer on slower computers.")
FIRST_START_BUNDLED = FIRST_START.replace("this downloads the build tools and the libraries (internet needed, about 1 GB on Windows) and",
                                          "the build tools and the libraries came with this download. This")
# the Windows zip has Python and the libraries, not the compiler
FIRST_START_WINDOWS = FIRST_START.replace("the build tools and the libraries (internet", "the build tools (internet")


def newest_log(build=None, now=None, max_age=86400):
    """The path of the newest build log of the last day (None when there is none): the one the failure is in."""
    build = build or tc.BUILD
    found = [os.path.join(build, n) for n in LOGS if os.path.isfile(os.path.join(build, n))]
    if not found:
        return None
    path = max(found, key=os.path.getmtime)
    return path if (now or datetime.datetime.now().timestamp()) - os.path.getmtime(path) < max_age else None


def first_error(lines, before=1, after=6):
    """(index, the lines around it) of the first line that names the error: a compiler or linker or CMake error before the
    ninja `FAILED:` line, which only names the command; None when there is no such line."""
    for pattern in (FIRST, FALLBACK):
        for i, line in enumerate(lines):
            if pattern.search(line):
                return i, lines[max(0, i - before):i + after + 1]
    return None


def read_lines(path):
    return report.tail_bytes(path).decode("utf-8", "replace").splitlines()


def facts(root):
    tools = {}
    try:
        built = tc.build_tools(dict(os.environ), download=False)
        tools = {k: v for k, v in built.items() if k in ("cmake", "ninja", "cmake_version")}
    except (SystemExit, OSError, KeyError):  # a report is still made without them
        pass
    out = {"folder_length": len(root), "folder_has_space": " " in root, "folder_non_ascii": any(ord(c) > 127 for c in root),
           "git": shutil.which("git") or "", "tools": tools,
           "foreign_prefixes": tc.foreign_prefixes(dict(os.environ), tools.get("cmake")) if tc.IS_WINDOWS else []}
    return out


def write_report(step, code, out=None, log=None):
    root = tc.ROOT
    out = out or REPORT
    lines = [GAME["report_title"] + ": setup report (made by tools/setup_report.py; nothing was sent anywhere)",
             "made: %s" % datetime.datetime.now().strftime("%Y-%m-%d %H:%M"),
             "version: %s" % (GAME.version(tc.ROOT) or "unknown"), "step: %s" % step, "exit code: %s" % (code if code is not None else "unknown"), ""]
    info = report.system_info()
    lines.append("system: " + ", ".join("%s=%s" % kv for kv in info.items()))
    lines.append("facts: %r" % (facts(root),))
    doctor = subprocess.run(tc.PY + [os.path.join(tc.ROOT, *GAME.tool("doctor.py").split("/"))], capture_output=True, cwd=root, encoding="utf-8", errors="replace")
    lines += ["", "--- doctor ---", (doctor.stdout or doctor.stderr).strip()]
    last = os.path.join(tc.BUILD, "last-error.txt")
    if os.path.isfile(last) and datetime.datetime.now().timestamp() - os.path.getmtime(last) < 86400:
        lines += ["", "--- last error line (build/last-error.txt) ---", "\n".join(read_lines(last)).strip()]
    if log:
        text = read_lines(log)
        hit = first_error(text)
        lines += ["", "--- %s: first error ---" % os.path.basename(log)] + (hit[1] if hit else ["(none found)"])
        lines += ["", "--- %s: last 60 lines ---" % os.path.basename(log)] + text[-60:]
    body = report.scrub_task_log("\n".join(lines) + "\n")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(body)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--step", default="setup", help="what was running, e.g. 'building the launcher'")
    ap.add_argument("--code", type=int, default=None, help="the exit code of the step")
    ap.add_argument("--out", help="the report file (default: setup-report.txt in the source folder)")
    ap.add_argument("--first-start", action="store_true", help="print what the first start downloads and builds, unless the launcher was built")
    ap.add_argument("--check-platform", action="store_true", help="exit 3 with the reason on SteamOS without a compiler, 0 elsewhere")
    args = ap.parse_args(argv)
    if args.first_start:
        if not os.path.isfile(os.path.join(tc.BUILD, "launcher", "build.ninja")):
            import bundled
            print((FIRST_START_WINDOWS if tc.IS_WINDOWS else FIRST_START_BUNDLED) if bundled.present() else FIRST_START)
        return 0
    if args.check_platform:
        if tc.steamos() and not (shutil.which("clang++") or shutil.which("g++")):  # an unlocked Deck with a compiler goes on
            print("[!] " + tc.STEAMOS_TEXT)
            return 3
        return 0
    log = newest_log()
    print("\n--- setup stopped: %s%s ---" % (args.step, " (exit code %d)" % args.code if args.code is not None else ""))
    if log:
        text = read_lines(log)
        hit = first_error(text)
        if hit:
            print("First error, in %s:" % tc.show(log))
            print("\n".join("  " + l for l in hit[1]))
        print("Last lines:")
        print("\n".join("  " + l for l in text[-12:]))
        print("The full log: %s" % log)
    else:
        print("No build log was written yet: the reason is in the lines above.")
    try:
        path = write_report(args.step, args.code, args.out, log)
        print("A text file for an issue (your user name and home folder are removed; nothing is sent): %s" % path)
    except OSError as e:
        print("Could not write the report file (%s)." % e)
    print("Report it at %s and attach that file." % ISSUES)
    return 0


if __name__ == "__main__":
    sys.exit(main())
