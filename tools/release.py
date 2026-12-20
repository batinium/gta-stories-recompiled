#!/usr/bin/env python3
"""Make a release file. This tool makes SOURCE archives only (decision 2026-12-01, docs/RELEASING.md): the project ships no
built program (unsigned builds are flagged by antivirus and Play Protect). A release carries ONE of them, the -source.zip, for
every PC system (decision 2026-12-03), since 0.3.4 under a second name for RecompLauncher too; the other kind, windows-source, is a self-contained Windows folder for whoever wants
one and is NOT a release file.
(The one built file a release may carry, an optional runtime-only Android APK signed with the maintainer's key, decision
2026-12-03, is made on the maintainer's machine by hand, never by this tool; docs/RELEASING.md "The Android APK".)

    python3 tools/release.py --platform source [--ref TAG | --worktree] [--version X]
    python3 tools/release.py --platform windows-source [--ref TAG | --worktree] [--version X] [--python X.Y.Z]

    --ref TAG       the source at a tag or commit (git archive; default HEAD)
    --worktree      the working tree as it is, uncommitted files included (tracked + untracked, not ignored) - tests
    --version X     the release's number (default: VERSION in the repository; a version tag must match it)
    --python X.Y.Z  windows-source: the embeddable Python to bundle (default: the version running this)

Both run on any system, build and run nothing, and write to build/dist/ a zip and its .sha256 (`<digest>  <file name>`).

source: GTA-Stories-Recompiled-<version>-source.zip - one folder GTA-Stories-Recompiled-<version>-source/ with git archive's
tracked files at --ref (or the working tree), VERSION and RELEASE.json (version, repository, commit, "platform": "source", the
file list tools/update.py updates from) - no python/, deps/ or program. It is THE release file: what Windows, macOS and Linux
players unpack and start with start-windows.bat / ./start.sh (which set themselves up and build their launcher), and what
every source install, an old Windows bundle folder included, updates from (tools/update.py apply). No network needed. Unlike
GitHub's automatic "Source code" archive, it can update itself. The same bytes are also written as
GTA-Stories-Recompiled-<version>-recomplauncher.zip (+ .sha256), for RecompLauncher only: attach both (recomplauncher_name).

windows-source (NOT a release file since 2026-12-03; never attach it): GTA-Stories-Recompiled-<version>-windows-source.zip - a
self-contained Windows folder (an offline PC, a test): the same source plus RELEASE.json
("platform": "windows-source"), python/ (python.org's embeddable CPython), deps/ (tools/deps.py fetch, libraries' own .exe
test files left out), THIRD_PARTY_LICENSES.txt and recomplauncher.json. No GTAStoriesLauncher.exe: the player runs
start-windows.bat, which builds their own launcher (docs/MANUAL_INSTALL.md). Updates come from the release's -source.zip,
which leaves python/ and deps/ alone. Needs the network the first time (Python and the libraries go into build/dist/cache).

There is no macOS DMG, Linux AppImage or prebuilt Windows zip, and this tool never makes the Android APK: it no longer makes them. (tools/update.py
still knows the old DMG / AppImage install kinds, legacy and not offered, only to tell those players how to move to a source
install.) Mobile apps are built by the player from the launcher's Mobile page.

Never game code or data (DECISIONS.md, source-only): before zipping, every file is checked - no disc images, no PS2 executables
(MIPS ELF), nothing from generated/, build/ or the Ghidra project - and the release stops if one is. Every file in the zip is
dated a day before the commit (zip_time): never in the future, whatever the extractor's zone.
"""
import argparse
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import deps  # noqa: E402
import toolchain as tc  # noqa: E402

DIST = os.path.join(tc.BUILD, "dist")
CACHE = os.path.join(DIST, "cache")
FORBIDDEN_DIRS = ("generated/", "build/", "ghidra/project/", "ghidra/export/", "mc0/", "mc1/")
FORBIDDEN_NAME = re.compile(r"(?i)(\.iso|\.gzf|\.chd|\.cso|\.cue)$|(^|/)(SLUS|SLES|SCUS|SLPM|SLPS)_\d{3}\.\d{2}")


def git(*args, **kw):
    return subprocess.run(["git", "-C", tc.ROOT] + list(args), check=True, capture_output=True, **kw).stdout


def repository():
    """[separate] The repository this app's releases are published to and updated from: always ours (toolchain.
    RELEASE_REPOSITORY), whatever `origin` a clone has (a build from a clone of upstream's repository is still ours)."""
    return tc.RELEASE_REPOSITORY


def copy_source(stage, ref, worktree):
    if worktree:
        names = git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split(b"\0")
        for name in filter(None, (n.decode("utf-8") for n in names)):
            src = os.path.join(tc.ROOT, name)
            if not os.path.isfile(src):
                continue  # deleted in the working tree
            dst = os.path.join(stage, name)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
        return
    data = git("archive", "--format=tar", ref)
    with tarfile.open(fileobj=io.BytesIO(data)) as t:
        t.extractall(stage, filter="data")


RECOMPLAUNCHER_FILE = "recomplauncher.json"


def check_recomplauncher(folder):
    """[recomplauncher] folder/recomplauncher.json (RecompLauncher's setup file, tracked at the repository's top) is there
    and is JSON for this app; returns its path. A release without it silently stops working with RecompLauncher, so
    this stops the release instead."""
    path = os.path.join(folder, RECOMPLAUNCHER_FILE)
    if not os.path.isfile(path):
        tc.fail("%s is missing from the release (it belongs at the repository's top, committed): RecompLauncher players "
                "would get no setup" % RECOMPLAUNCHER_FILE, "release_refused")
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
    except (OSError, ValueError) as e:
        tc.fail("%s in the release is not valid JSON (%s)" % (RECOMPLAUNCHER_FILE, e), "release_refused")
    if not isinstance(data, dict) or data.get("format") != 1 or data.get("repo") != tc.RELEASE_REPOSITORY:
        tc.fail("%s in the release is not a format 1 file for %s" % (RECOMPLAUNCHER_FILE, tc.RELEASE_REPOSITORY),
                "release_refused")
    return path


def ship_recomplauncher(source, dest):
    """[recomplauncher] recomplauncher.json from the release's files (source) to where RecompLauncher looks: the top of
    the release folder next to the exe (Windows: source is dest), a legacy layout."""
    path = check_recomplauncher(source)
    target = os.path.join(dest, RECOMPLAUNCHER_FILE)
    if os.path.abspath(path) != os.path.abspath(target):
        shutil.copyfile(path, target)
    check_recomplauncher(dest)




def bundle_python(stage, version):
    name = "python-%s-embed-amd64.zip" % version
    cached = os.path.join(CACHE, name)
    if not os.path.isfile(cached):
        url = "https://www.python.org/ftp/python/%s/%s" % (version, name)
        print("[release] downloading " + url)
        os.makedirs(CACHE, exist_ok=True)
        deps.download(url, cached)
    with zipfile.ZipFile(cached) as z:
        z.extractall(os.path.join(stage, "python"))


def bundle_deps(stage, platform="windows"):
    cached = os.path.join(CACHE, "deps" if platform == "windows" else "deps-" + platform)
    if deps.check(cached, platform):
        if os.path.isdir(cached):
            shutil.rmtree(cached, onerror=lambda f, p, _: (os.chmod(p, 0o666), f(p)))
        deps.fetch(cached, platform)
    # no programs from the libraries' own repositories: libdwarf carries a test fixture, test/testobjLE32PE.exe, that
    # nothing builds or runs, and the Windows bundle promises no .exe but Python's (found on Windows 2026-12-01)
    shutil.copytree(cached, os.path.join(stage, "deps"), ignore=shutil.ignore_patterns("*.exe", "*.EXE"))


def licenses(stage):
    """THIRD_PARTY_LICENSES.txt from the bundled libraries' own licence files (and Python's, FFmpeg's)."""
    parts = []
    for base in sorted(os.listdir(os.path.join(stage, "deps"))):
        folder = os.path.join(stage, "deps", base)
        if not os.path.isdir(folder):
            continue
        for f in sorted(os.listdir(folder)):
            if re.match(r"(?i)(license|licence|copying)(\.(txt|md|rst|mit))?$", f):  # nlohmann/json: LICENSE.MIT
                with open(os.path.join(folder, f), encoding="utf-8", errors="replace") as fh:
                    parts.append("=" * 78 + "\n%s (deps/%s/%s)\n" % (base, base, f) + "=" * 78 + "\n" + fh.read())
    for z in (f for f in os.listdir(os.path.join(stage, "deps")) if f.endswith(".zip")):
        # the FFmpeg build carries no licence of FFmpeg's own, only those of some libraries in it (SDL2's): say what
        # FFmpeg's is and where its source is, then each of those under its own name
        m = re.search(r"-(n[\d.]+)-(\d+)-", z)
        tag, build = (m.group(1), m.group(1) + "-" + m.group(2)) if m else ("master", "?")
        parts.append("=" * 78 + "\nFFmpeg (deps/%s)\n" % z + "=" * 78 + "\n"
                     "FFmpeg %s, an LGPL build (shared DLLs) made by https://github.com/System233/ffmpeg-msvc-prebuilt "
                     "(release %s, its build scripts there). FFmpeg is licensed under the GNU Lesser General Public "
                     "License version 2.1 or later (https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html); its source: "
                     "https://github.com/FFmpeg/FFmpeg/tree/%s (https://ffmpeg.org/legal.html). The libraries the build "
                     "links in are under their own licences, as that release lists them.\n" % (tag[1:], build, tag))
        with zipfile.ZipFile(os.path.join(stage, "deps", z)) as zf:
            for n in zf.namelist():
                if re.search(r"(?i)(^|/)(license|copying)[^/]*$", n) and not n.endswith("/"):
                    lib = n.split("/")[-2] if n.count("/") >= 2 else "FFmpeg"
                    parts.append("=" * 78 + "\n%s, in the FFmpeg build (deps/%s: %s)\n" % (lib, z, n) + "=" * 78 + "\n"
                                 + zf.read(n).decode("utf-8", "replace"))
    py = os.path.join(stage, "python", "LICENSE.txt")
    if os.path.isfile(py):
        with open(py, encoding="utf-8", errors="replace") as fh:
            parts.append("=" * 78 + "\nPython (python/LICENSE.txt)\n" + "=" * 78 + "\n" + fh.read())
    with open(os.path.join(stage, "THIRD_PARTY_LICENSES.txt"), "w", encoding="utf-8") as f:
        f.write("The libraries and tools bundled with this release, under their own licences. The project itself is "
                "GPL-3.0 (LICENSE).\n\n" + "\n\n".join(parts))


def guard(stage):
    """Every file checked for game code or data; the release stops at the first."""
    problems = []
    for d, _, files in os.walk(stage):
        for f in files:
            path = os.path.join(d, f)
            rel = os.path.relpath(path, stage).replace(os.sep, "/")
            if any(rel.startswith(p) for p in FORBIDDEN_DIRS) or FORBIDDEN_NAME.search(rel):
                problems.append(rel + ": a game file's name or folder")
                continue
            size = os.path.getsize(path)
            if size > 200 << 20:
                problems.append(rel + ": %d MB, larger than anything a release carries" % (size >> 20))
                continue
            with open(path, "rb") as fh:
                head = fh.read(20)
            if head[:4] == b"\x7fELF" and len(head) >= 20 and int.from_bytes(head[18:20], "little") == 8:
                problems.append(rel + ": a MIPS ELF (a PS2 executable)")
            elif head[:6] == b"\x01CD001" or (size > 32768 + 6 and _iso_at(path)):
                problems.append(rel + ": a disc image")
    if problems:
        for p in problems:
            print("[release] REFUSED " + p)
        tc.fail("game files in the release (above): nothing was written", "release_refused")










def sha256_of(path):
    """The file's SHA-256 (closed after reading: an open one left behind is a ResourceWarning in the checks)."""
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def zip_time(ref, worktree):
    """The one date every file in the zip carries. Zip dates are a wall-clock time with no time zone: the extractor's
    zone reads them, so a file packed at 23:44 in Adelaide came out 13.5 h in the future in Brazil, and Ninja re-ran
    CMake until it gave up (2026-10-31). The commit's time (SOURCE_DATE_EPOCH when set; now for --worktree) a day
    earlier, written as UTC, is in the past in every zone (UTC-12 to UTC+14) - and the same for every file and run."""
    if os.environ.get("SOURCE_DATE_EPOCH"):
        when = int(os.environ["SOURCE_DATE_EPOCH"])
    elif worktree:
        when = int(time.time())
    else:
        when = int(git("log", "-1", "--format=%ct", ref, text=True).strip())
    return max(time.gmtime(when - 86400)[:6], (1980, 1, 1, 0, 0, 0))


def _iso_at(path):
    with open(path, "rb") as fh:
        fh.seek(16 * 2048)
        return fh.read(6) == b"\x01CD001"
















def recomplauncher_name(version):
    """[recomplauncher] The source archive's second name. RecompLauncher never installs a file with the word "source" in
    its name, so 0.3.3 (only a -source.zip) never reached its players. Never "-windows.zip": the prebuilt 0.3.2's own
    updater takes that name and would lose its launcher program."""
    return tc.ASSET_PREFIX + "%s-recomplauncher.zip" % version


def release_source(a, ref, version):
    """The source archive (module docstring): the tracked files, VERSION and RELEASE.json, zipped, no program or library."""
    name = tc.ASSET_PREFIX + "%s-source" % version
    stage = os.path.join(DIST, name)
    if os.path.isdir(stage):
        shutil.rmtree(stage, onerror=lambda f, p, _: (os.chmod(p, 0o666), f(p)))
    os.makedirs(stage)
    print("[release] %s: source %s" % (name, "working tree" if a.worktree else ref))
    copy_source(stage, ref, a.worktree)
    check_recomplauncher(stage)  # the same file the other kinds need: a source release is the same tree
    with open(os.path.join(stage, "VERSION"), "w", encoding="utf-8") as f:
        f.write(version + "\n")
    files = sorted(os.path.relpath(os.path.join(d, f), stage).replace(os.sep, "/")
                   for d, _, fs in os.walk(stage) for f in fs)
    links = [f for f in files if os.path.islink(os.path.join(stage, f))]
    if links:
        tc.fail("the source holds symlinks (%s): a source archive carries plain files only" % ", ".join(links[:3]),
                "release_refused")
    files = [f for f in files if f != "RELEASE.json"]
    commit = "" if a.worktree else git("rev-parse", ref, text=True).strip()
    with open(os.path.join(stage, "RELEASE.json"), "w", encoding="utf-8") as f:
        json.dump({"version": version, "repository": repository(), "commit": commit, "platform": "source",
                   "files": files + ["RELEASE.json"]}, f, indent=0)
    guard(stage)
    os.makedirs(a.out, exist_ok=True)
    out = os.path.join(a.out, name + ".zip")
    when = zip_time(ref, a.worktree)
    print("[release] zipping %d files, dated %04d-%02d-%02d %02d:%02d:%02d" % ((len(files) + 1,) + when))
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in files + ["RELEASE.json"]:
            info = zipfile.ZipInfo.from_file(os.path.join(stage, rel), name + "/" + rel)
            info.date_time = when
            with open(os.path.join(stage, rel), "rb") as f:
                z.writestr(info, f.read(), zipfile.ZIP_DEFLATED, 9)
    shutil.rmtree(stage, onerror=lambda f, p, _: (os.chmod(p, 0o666), f(p)))
    digest = sha256_of(out)
    twin = os.path.join(a.out, recomplauncher_name(version))
    shutil.copyfile(out, twin)
    for path in (out, twin):
        with open(path + ".sha256", "w", encoding="utf-8") as f:
            f.write("%s  %s\n" % (digest, os.path.basename(path)))
        print("[release] ok: %s (%.1f MB, sha256 %s)" % (path, os.path.getsize(path) / (1 << 20), digest[:16]))
    tc.event(result="ok", path=out, version=version)


def release_windows_source(a, ref, version):
    """The self-contained Windows folder (module docstring; not a release file since 2026-12-03): the source plus Python and
    the libraries, no launcher program. Staged, checked and zipped like the source archive; nothing is built or run, so it
    is made on any system."""
    name = tc.ASSET_PREFIX + "%s-windows-source" % version
    stage = os.path.join(DIST, name)
    if os.path.isdir(stage):
        shutil.rmtree(stage, onerror=lambda f, p, _: (os.chmod(p, 0o666), f(p)))
    os.makedirs(stage)
    print("[release] %s: source %s" % (name, "working tree" if a.worktree else ref))
    print("[release] note: windows-source is not a release file (decision 2026-12-03): releases carry only the -source.zip. "
          "Use this zip yourself; do not attach it to a release.")
    copy_source(stage, ref, a.worktree)
    ship_recomplauncher(stage, stage)  # checked (it stays at the top); RecompLauncher's start of the exe: docs/RELEASING.md
    with open(os.path.join(stage, "VERSION"), "w", encoding="utf-8") as f:
        f.write(version + "\n")
    print("[release] python %s (embeddable)" % a.python)
    bundle_python(stage, a.python)
    print("[release] libraries (deps/)")
    bundle_deps(stage)
    licenses(stage)
    files = sorted(os.path.relpath(os.path.join(d, f), stage).replace(os.sep, "/")
                   for d, _, fs in os.walk(stage) for f in fs)
    links = [f for f in files if os.path.islink(os.path.join(stage, f))]
    if links:
        tc.fail("the bundle holds symlinks (%s): a release carries plain files only" % ", ".join(links[:3]), "release_refused")
    if any(f.lower().endswith("gtastorieslauncher.exe") for f in files):
        tc.fail("a GTAStoriesLauncher.exe is in the windows-source bundle (the player builds it; nothing prebuilt ships)",
                "release_refused")
    programs = [f for f in files if f.lower().endswith(".exe") and not f.startswith("python/")]
    if programs:
        tc.fail("programs in the windows-source bundle besides Python's (%s): nothing prebuilt ships" % ", ".join(programs[:3]),
                "release_refused")
    files = [f for f in files if f != "RELEASE.json"]
    commit = "" if a.worktree else git("rev-parse", ref, text=True).strip()
    with open(os.path.join(stage, "RELEASE.json"), "w", encoding="utf-8") as f:
        json.dump({"version": version, "repository": repository(), "commit": commit, "platform": "windows-source",
                   "files": files + ["RELEASE.json"]}, f, indent=0)
    guard(stage)
    os.makedirs(a.out, exist_ok=True)
    out = os.path.join(a.out, name + ".zip")
    when = zip_time(ref, a.worktree)
    print("[release] zipping %d files, dated %04d-%02d-%02d %02d:%02d:%02d" % ((len(files) + 1,) + when))
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in files + ["RELEASE.json"]:
            info = zipfile.ZipInfo.from_file(os.path.join(stage, rel), name + "/" + rel)
            info.date_time = when
            with open(os.path.join(stage, rel), "rb") as f:
                z.writestr(info, f.read(), zipfile.ZIP_DEFLATED, 9)
    shutil.rmtree(stage, onerror=lambda f, p, _: (os.chmod(p, 0o666), f(p)))
    digest = sha256_of(out)
    with open(out + ".sha256", "w", encoding="utf-8") as f:
        f.write("%s  %s\n" % (digest, os.path.basename(out)))
    print("[release] ok: %s (%.0f MB, sha256 %s)" % (out, os.path.getsize(out) / (1 << 20), digest[:16]))
    print("[release] reminder: not a release file; attach only the -source.zip (and the optional Android APK)")
    tc.event(result="ok", path=out, version=version)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--ref", default=None)
    src.add_argument("--worktree", action="store_true")
    ap.add_argument("--version")
    ap.add_argument("--python", default="%d.%d.%d" % sys.version_info[:3])
    ap.add_argument("--allow-dirty", action="store_true", help="package --ref even with uncommitted changes")
    ap.add_argument("--out", default=DIST)
    ap.add_argument("--platform", choices=("source", "windows-source"), default="source",
                    help="source: the release file for every PC system and the update archive; windows-source: a "
                         "self-contained Windows folder with Python and the libraries, NOT a release file (no program in either)")
    a = ap.parse_args()

    ref = a.ref or "HEAD"
    if not a.worktree and not a.allow_dirty:
        # the source is taken from a commit: with uncommitted changes the archive would not be what the tree says
        changed = git("status", "--porcelain", "--untracked-files=normal", text=True).splitlines()
        if changed:
            for line in changed[:15]:
                print("[release]   " + line)
            if len(changed) > 15:
                print("[release]   ... and %d more" % (len(changed) - 15))
            tc.fail("uncommitted changes (above): the release would package %s's files, not the working tree's. "
                    "Commit them, or use --worktree to package the working tree as it is "
                    "(--allow-dirty to go ahead anyway)" % ref, "release_dirty")
    # VERSION in the repository is the number (the launcher built from the source carries it: launcher/CMakeLists.txt); a
    # version tag must agree with it, or the release would say one number and its launcher another
    if a.worktree:
        repo_version = tc.source_version()["version"]
    else:
        try:
            repo_version = git("show", ref + ":VERSION", text=True).strip()
        except subprocess.CalledProcessError:
            repo_version = ""
    tag_version = re.sub(r"^v", "", a.ref) if a.ref and re.match(r"v?\d+\.\d+", a.ref) else ""
    if tag_version and repo_version and tag_version != repo_version and not a.version:
        tc.fail("the tag says %s, VERSION says %s: bump VERSION (and commit) before tagging" % (tag_version, repo_version),
                "release_version")
    version = a.version or tag_version or repo_version or "0.0.0-dev"
    if a.platform == "source":
        release_source(a, ref, version)
        return
    if a.platform == "windows-source":
        release_windows_source(a, ref, version)
        return


if __name__ == "__main__":
    main()
