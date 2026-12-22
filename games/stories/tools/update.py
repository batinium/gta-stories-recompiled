#!/usr/bin/env python3
"""Update a release folder to the newest release on GitHub. Only when asked; nothing is sent but the request itself.

    python tools/update.py check               the newest release vs this one (RELEASE.json's version)
    python tools/update.py apply [--zip FILE]  a source install: the newest -source.zip put in place; legacy (prebuilt) installs
                                               are told how to move to a source install, unless FILE is given
    python3 tools/update.py apply [--appimage FILE]   Linux: the newest AppImage (or FILE) in place of the running one
    python3 tools/update.py install --from DIR --to FOLDER   Linux / macOS: an AppImage's (or GTAStoriesLauncher.app's)
                                               release files into the folder the game is built in (the launcher runs it
                                               at start when they differ)
    python3 tools/update.py apply [--zip FILE]   macOS: the newest release's GTAStoriesLauncher.app in place of the running
                                               one ($VCS_APP_BUNDLE, set by the launcher); FILE: its .dmg (or a zip)

python tools/update.py apply [--zip FILE --sha256 HEX | --no-checksum]
                                               a source install (the project's own ...-source.zip unpacked: start.sh /
                                               start-windows.bat build its launcher): the newest ...-source.zip's files in place

apply replaces the release's files with the new release's, removes the files the old release had and the new one
doesn't (RELEASE.json lists them), and keeps everything else: build/ (the built game, vcs.ini, the launcher's
settings), generated/, your disc, anything you added. The game then needs building again (the launcher says so;
it is incremental). A git clone isn't a release: update it with git pull.

A source install is a folder whose RELEASE.json says "platform": "source" (tools/package_source.py) or
"windows-source" (--platform windows-source: the old Windows bundle, the same plus python/ and deps/ and no launcher program;
DECISIONS.md 2026-12-01; no longer a release file since 2026-12-03, but such folders keep updating); a git clone has no such
file and uses git pull. Both update from the same ...-source.zip (never a ...-windows-source.zip). After the update the bundled libraries are checked against
the new source's pins (tools/deps.py check): when deps/ is stale, the update says that start-windows.bat will fetch the
missing libraries (it needs git, which it offers to install) instead of leaving a build that fails. Its update is checked and applied with care, since nothing else guards it:
the .sha256 asset next to the zip is required (a --zip needs --sha256 HEX, or --no-checksum), the archive is unpacked into
build/update/ with every path checked (no absolute path, "..", symlink, or file the new RELEASE.json doesn't list), the
changed files are copied over - each old one kept aside, and put back if anything fails - and only then are the files the old
release listed and the new one doesn't removed. build/, generated/, generated-lcs/, generated-vcs/, deps/, python/, .vcs-build-dir,
launcher.ini, disc images, the launcher program and anything not listed in either release are never touched. The launcher
program itself is built from the source, so the update ends with "run start-windows.bat (or ./start.sh) to rebuild the
launcher" (event: restart=false, rebuild_launcher=true).

RecompLauncher (RECOMPLAUNCHER=1 in the environment, set by it for the game and its setup step) installs and updates
this release itself, so `check` says there is nothing newer and `apply` refuses, on every platform.

LEGACY, NOT OFFERED (2026-12-01: releases carry only the two source archives): an install from a prebuilt Windows zip,
a DMG or an AppImage gets no update; `check` and `apply` tell it how to move to a source install (LEGACY_MESSAGE, docs/
MANUAL_INSTALL.md). The code below stays only so that an explicit file (apply --zip FILE / --appimage FILE, e.g. an old
release kept by hand) and the launcher's `install` step in an old AppImage/DMG still work.

Linux releases WERE an AppImage (up to 0.3.2): a read-only image holding the launcher and the release's files.
The game is built in a folder of its own ($XDG_DATA_HOME/GTAStoriesRecomp/install, VCS_INSTALL_DIR), which the launcher fills
from the image with `install` - only files whose bytes changed are written, so a rebuild after an update stays
incremental. `apply` there replaces the AppImage file itself ($APPIMAGE, set by the AppImage runtime); the next start
of the launcher puts the new files in place.

macOS releases WERE a disk image (.dmg, tools/dmg.py) holding GTAStoriesLauncher.app, whose Contents/Resources/release has the
release's files; the game is built in ~/Library/Application Support/GTAStoriesRecomp/install, filled with `install` as from an
AppImage. `apply` mounts the image out of Finder's sight, copies the app out with ditto (its signature and modes stay)
and replaces the app bundle where it is (the old one moved aside first, then removed); the next start puts the new
files in place. An app macOS runs from a quarantined download in place
(App Translocation, a read-only copy) can't be replaced: it has to be moved to Applications first.
"""
import argparse
import filecmp
import hashlib
import json
import os
import re
import shutil
import sys
import time
import urllib.error
import urllib.request
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402  (first: it puts the shared tools on the path)
import deps  # noqa: E402
import dmg  # noqa: E402

RELEASE_JSON = os.path.join(tc.ROOT, "RELEASE.json")
UPDATE_DIR = os.path.join(tc.BUILD, "update")
KEEP = ("build/", "generated/")  # never replaced or removed
SOURCE_SUFFIX = "-source.zip"
WINDOWS_SOURCE_SUFFIX = "-windows-source.zip"  # the old Windows bundle (python/ + deps/): never an update (it ends in "-source.zip" too)
SOURCE_PLATFORMS = ("source", "windows-source")  # RELEASE.json's "platform" of a folder that updates from the -source.zip
# a source install's own: never written or removed by an update, whatever a release lists (the player's builds and files)
SOURCE_PROTECTED_DIRS = ("build", "generated", "generated-lcs", "generated-vcs", "deps", "python", ".git")
# third_party_licenses.txt: the Windows bundle's licences of python/ and deps/ (0.3.3), which the -source.zip
# does not carry: an update removed it (0.3.3 test) while keeping the folders it describes
SOURCE_PROTECTED_FILES = (".vcs-build-dir", "launcher.ini", "gtastorieslauncher", "gtastorieslauncher.exe", "gtastorieslauncher.exe.old",
                          "third_party_licenses.txt")
REBUILD_MESSAGE = ("Updated to %s. Run start-windows.bat (or ./start.sh) to rebuild the launcher, then Update the build "
                   "in the launcher.")
ASSET_SUFFIX = "-windows.zip" if tc.IS_WINDOWS else "-macos-arm64.dmg" if tc.IS_MACOS else "-x86_64.AppImage"


def own_repository(mine):
    """[separate] The repository to update from: always ours (toolchain.RELEASE_REPOSITORY). RELEASE.json's own
    "repository" (written by tools/package_source.py) must agree: a folder that names another repository (upstream's VCS Recomp)
    is not this app, and is never updated from there."""
    named = (mine or {}).get("repository") or ""
    if named and named.lower() not in [r.lower() for r in (tc.RELEASE_REPOSITORY,) + tc.RELEASE_REPOSITORY_OLD]:
        tc.fail("RELEASE.json names %s, not %s: this is not a GTA Stories Recompiled release" % (named, tc.RELEASE_REPOSITORY),
                "error")
    return tc.RELEASE_REPOSITORY


def this_release():
    try:
        with open(RELEASE_JSON, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def version_key(v):
    return [int(x) for x in re.findall(r"\d+", v)] or [0]


def latest(repo, suffix=None):
    """The newest published release that has this platform's file (suffix: another kind's, "-source.zip" for a source
    install). Not GitHub's releases/latest: the same repository publishes the Android app's releases (android-v0.3.0-1,
    an APK only), and the newest of those would read as version 0.3.0.1 here - "an update is available" with nothing to
    download (2026-11-18). The highest version among the qualifying ones, not the first in GitHub's list (a release
    published or edited later sits above a higher one)."""
    suffix = suffix or ASSET_SUFFIX
    req = urllib.request.Request("https://api.github.com/repos/%s/releases?per_page=50" % repo,
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "gta-stories-recomp-update"})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            releases = json.load(r)
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None  # no release published yet (or the repository isn't public yet)
        tc.fail("GitHub answered %d" % e.code, "network")
    except (OSError, ValueError) as e:
        tc.fail("could not reach GitHub: %s" % e, "network")
    best = None
    for data in releases if isinstance(releases, list) else []:
        if data.get("draft") or data.get("prerelease") or not re.match(r"v?\d", data.get("tag_name", "")):
            continue  # android-v* and anything else not a PC release
        assets = {a["name"]: a["browser_download_url"] for a in data.get("assets", [])}
        # this platform's: the Windows zip, the Linux AppImage, the macOS disk image (or the source zip)
        # [separate] only our own names (GTA-Stories-Recompiled-<v>-..., or the earlier GTA-Stories-Recomp-<v>-...): an upstream release's VCS-Recomp-* is never taken
        zips = [n for n in assets if n.startswith((tc.ASSET_PREFIX, tc.ASSET_PREFIX_OLD)) and n.endswith(suffix)
                and not (suffix == SOURCE_SUFFIX and n.endswith(WINDOWS_SOURCE_SUFFIX))]
        if not zips:
            continue
        version = re.sub(r"^v", "", data.get("tag_name", ""))
        if best is None or version_key(version) > version_key(best["version"]):
            best = {"version": version, "url": data.get("html_url", ""),
                    "zip": assets[zips[0]], "sha256": assets.get(zips[0] + ".sha256", "")}
    return best  # None: releases, but none for this platform yet


MANAGED_MESSAGE = "RecompLauncher keeps this up to date."


def managed():
    """RecompLauncher (RECOMPLAUNCHER=1) installs and updates the release: a self-update would replace files under it."""
    return os.environ.get("RECOMPLAUNCHER") == "1"


LEGACY_MESSAGE = ("This install came from a prebuilt download (a Windows zip, macOS disk image or Linux AppImage). The project no "
                  "longer makes those, so it can't update this one. To keep updating, move to a source install: take the "
                  "-source.zip from github.com/%s/releases (Windows: then run start-windows.bat; macOS, Linux: ./start.sh). "
                  "Steps: docs/MANUAL_INSTALL.md.")


def legacy_install(mine):
    """A release folder that is neither a source install nor a git clone: the prebuilt Windows zip, a DMG's or an
    AppImage's install folder (legacy: releases stopped carrying those on 2026-12-01, nothing is offered for them)."""
    return not source_install(mine) and not os.path.exists(os.path.join(tc.ROOT, ".git"))


def source_install(mine):
    """A folder made from the project's own source archive (RELEASE.json says so; a git clone, which has .git, is not one)."""
    return bool(mine) and mine.get("platform") in SOURCE_PLATFORMS and not os.path.exists(os.path.join(tc.ROOT, ".git"))


def check():
    if managed():
        print("[update] " + MANAGED_MESSAGE)
        tc.event(result="ok", newer=False, message=MANAGED_MESSAGE)
        return
    mine = this_release()
    if not mine:
        message = ("This is a git clone, not a release: update it with git pull, then build again."
                   if os.path.exists(os.path.join(tc.ROOT, ".git")) else "No RELEASE.json: not a release folder.")
        print("[update] " + message)
        tc.event(result="ok", newer=False, message=message)
        return
    if mine.get("platform") in SOURCE_PLATFORMS and os.path.exists(os.path.join(tc.ROOT, ".git")):
        message = "This is a git clone, not a release: update it with git pull, then build again."
        print("[update] " + message)
        tc.event(result="ok", newer=False, message=message)
        return
    repo = own_repository(mine)
    if legacy_install(mine):  # nothing is offered: say how to move to a source install
        message = LEGACY_MESSAGE % repo
        print("[update] " + message)
        tc.event(result="ok", newer=False, legacy_install=True, message=message)
        return
    found = latest(repo, SOURCE_SUFFIX if source_install(mine) else None)
    if not found or not found["version"]:
        message = "No release for this system published yet on github.com/%s." % repo
        print("[update] " + message)
        tc.event(result="ok", newer=False, message=message)
        return
    newer = version_key(found["version"]) > version_key(mine["version"])
    print("[update] this: %s, newest: %s%s" % (mine["version"], found["version"], " - an update is available" if newer else ""))
    tc.event(result="ok", newer=newer, current=mine["version"], latest=found["version"], url=found["url"],
             zip=found["zip"], message="" if newer else "You have the latest release (%s)." % mine["version"])


def set_aside(path):
    """A file in use (a running exe or DLL can be renamed, not replaced): moved to <name>.old, removed next time."""
    old = path + ".old"
    if os.path.exists(old):
        os.remove(old)
    os.replace(path, old)


def put(z, name, target):
    """One file of the release zip written to `target`. A file held open is tried again for a few seconds (an
    antivirus scanning it lets go), then renamed aside (running: the launcher, this Python - a running exe or DLL can
    be renamed, not replaced) and written fresh."""
    os.makedirs(os.path.dirname(target), exist_ok=True)
    for attempt in range(5):
        try:
            with z.open(name) as src, open(target, "wb") as dst:
                shutil.copyfileobj(src, dst)
            return
        except PermissionError:
            if attempt == 0:
                try:
                    set_aside(target)
                    continue
                except OSError:
                    pass
            if attempt == 4:
                raise
            time.sleep(0.5 * (attempt + 1))


def remove_set_aside():
    """The .old files a previous update couldn't remove (they were running then)."""
    for d in (tc.ROOT, os.path.join(tc.ROOT, "python")):
        if os.path.isdir(d):
            for f in os.listdir(d):
                if f.endswith(".old"):
                    try:
                        os.remove(os.path.join(d, f))
                    except OSError:
                        pass


def download(url, out):
    tc.stage("download", "Downloading the new release")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with urllib.request.urlopen(url, timeout=60) as r, open(out + ".part", "wb") as f:
        total = int(r.headers.get("Content-Length") or 0)
        done = 0
        while True:
            chunk = r.read(1 << 20)
            if not chunk:
                break
            f.write(chunk)
            done += len(chunk)
            tc.event(progress=done >> 20, total=total >> 20, eta=None, note="MB")
    os.replace(out + ".part", out)


def parse_digest(text):
    """The SHA-256 from a .sha256 file (`<hex>  <name>`), or None when it is empty or not a digest."""
    m = re.match(r"\s*([0-9a-fA-F]{64})(\s|$)", text or "")
    return m.group(1).lower() if m else None


def fetch_digest(url):
    """The digest in the .sha256 asset at `url`; stops when the asset is empty or malformed."""
    try:
        with urllib.request.urlopen(url, timeout=30) as r:
            text = r.read().decode("utf-8", "replace")
    except (OSError, ValueError) as e:
        tc.fail("could not fetch the checksum file: %s" % e, "network")
    want = parse_digest(text)
    if not want:
        tc.fail("the release's .sha256 file is empty or not a SHA-256 digest: nothing was changed", "network")
    return want


def file_digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def verified_download(found, out, require=False):
    """Downloads found["zip"] to `out` and checks it against its .sha256 asset: a missing asset passes unless `require`
    (a source install: nothing else guards its files); an empty or malformed one never does."""
    if require and not found.get("sha256"):
        tc.fail("this release has no .sha256 file next to its zip, so the download can't be checked: nothing was changed. "
                "Download the zip yourself from the release page and compare its checksum", "network")
    download(found["zip"], out)
    if found.get("sha256"):
        want = fetch_digest(found["sha256"])
        if file_digest(out) != want:
            os.remove(out)
            tc.fail("the download's checksum doesn't match: try again", "network")


def apply_appimage(mine, appimage_path=None):
    """Linux: the new AppImage in place of the running one (renamed over it: the running image stays mounted until the
    launcher ends). Its files go into the install folder when the launcher next starts (install below)."""
    target = os.environ.get("APPIMAGE", "")
    if not target or not os.path.isfile(target):
        tc.fail("not started from an AppImage ($APPIMAGE isn't set): a git clone updates with git pull", "git_checkout")
    new = target + ".new"
    if appimage_path:
        shutil.copyfile(appimage_path, new)
        version = "the new release (%s)" % os.path.basename(appimage_path)  # its number: when it starts
    else:
        found = latest(own_repository(mine))
        if not found or not found["zip"]:
            tc.fail("no AppImage found in the newest release on GitHub", "network")
        if version_key(found["version"]) <= version_key(mine["version"]):
            print("[update] already the newest (%s)" % mine["version"])
            tc.event(result="ok", version=mine["version"])
            return
        verified_download(found, new)
        version = found["version"]
    tc.stage("apply", "Putting the new release in place")
    with open(new, "rb") as f:
        head = f.read(16)
    if head[:4] != b"\x7fELF" or head[8:11] != b"AI\x02":  # an ELF with the AppImage type 2 magic
        os.remove(new)
        tc.fail("not an AppImage: " + (appimage_path or new), "error")
    os.chmod(new, 0o755)
    os.replace(new, target)
    print("[update] %s -> %s: %s. Start the launcher again; it puts the new files in place, then build the game again."
          % (mine["version"], version, target))
    tc.event(result="ok", version=version, restart=True)  # the launcher offers Restart (the new AppImage)


def apply_app(mine, zip_path=None):
    """macOS: the new release's GTAStoriesLauncher.app in place of the running one ($VCS_APP_BUNDLE). Its files go into the
    install folder when the launcher next starts (install below)."""
    import subprocess
    bundle = os.environ.get("VCS_APP_BUNDLE", "")
    if not bundle or not os.path.isdir(os.path.join(bundle, "Contents")):
        tc.fail("not started from GTAStoriesLauncher.app ($VCS_APP_BUNDLE isn't set): a git clone updates with git pull",
                "git_checkout")
    if "/AppTranslocation/" in bundle:
        tc.fail("macOS runs the launcher from a read-only copy of the download: move GTAStoriesLauncher.app to Applications "
                "(drag it there in Finder), start it from there, then update again", "app_translocated")
    version = None
    if not zip_path:
        found = latest(own_repository(mine))
        if not found or not found["zip"]:
            tc.fail("no macOS release found on GitHub", "network")
        if version_key(found["version"]) <= version_key(mine["version"]):
            print("[update] already the newest (%s)" % mine["version"])
            tc.event(result="ok", version=mine["version"])
            return
        zip_path = os.path.join(UPDATE_DIR, found["zip"].rsplit("/", 1)[1])
        verified_download(found, zip_path)
        version = found["version"]
    tc.stage("apply", "Putting the new release in place")
    unpacked = os.path.join(UPDATE_DIR, "app")
    shutil.rmtree(unpacked, ignore_errors=True)
    os.makedirs(unpacked)
    with open(zip_path, "rb") as f:
        is_zip = f.read(4) == b"PK\x03\x04"
    if is_zip:  # a zip of the app given by hand (--zip): releases are disk images, a zip still works
        if subprocess.run(["/usr/bin/ditto", "-x", "-k", zip_path, unpacked]).returncode != 0:
            tc.fail("could not unzip " + zip_path, "error")
    else:  # the release's disk image: mounted out of sight, the app copied out with ditto (modes, signature)
        try:
            with dmg.attached(zip_path) as mount:
                app = dmg.find_app(mount)
                if not app or subprocess.run(["/usr/bin/ditto", app,
                                              os.path.join(unpacked, "GTAStoriesLauncher.app")]).returncode != 0:
                    tc.fail("no GTAStoriesLauncher.app could be copied from " + zip_path, "error")
        except RuntimeError as e:
            tc.fail("could not open the disk image %s: %s" % (zip_path, e), "error")
    new = dmg.find_app(unpacked)
    release = os.path.join(new, "Contents", "Resources", "release", "RELEASE.json")
    if not os.path.isfile(release):
        tc.fail("not a macOS release (no GTAStoriesLauncher.app with its files): " + zip_path, "error")
    with open(release, encoding="utf-8") as f:
        version = version or json.load(f).get("version", "?")
    old = bundle.rstrip("/") + ".old"
    shutil.rmtree(old, ignore_errors=True)
    try:
        os.rename(bundle, old)  # the running launcher keeps its open files
        shutil.move(new, bundle)
    except OSError as e:
        if os.path.isdir(old) and not os.path.isdir(bundle):
            os.rename(old, bundle)
        tc.fail("could not replace %s (%s): move it to a folder you can write to (Applications), or download the new "
                "release yourself" % (bundle, e), "update_incomplete")
    shutil.rmtree(old, ignore_errors=True)
    shutil.rmtree(unpacked, ignore_errors=True)
    print("[update] %s -> %s: %s. Start the launcher again; it puts the new files in place, then build the game again."
          % (mine["version"], version, bundle))
    tc.event(result="ok", version=version, restart=True)


def install(source, target):
    """An AppImage's release files (source: its usr/share/gta-stories-recomp/release) into the install folder: the files whose
    bytes differ written, the ones the previous release had and this one doesn't removed (RELEASE.json lists them),
    build/ and generated/ left alone. RELEASE.json last, so an interrupted install is redone."""
    new = None
    try:
        with open(os.path.join(source, "RELEASE.json"), encoding="utf-8") as f:
            new = json.load(f)
    except (OSError, ValueError):
        tc.fail("not a release's files (no RELEASE.json): " + source, "install_failed")
    try:
        with open(os.path.join(target, "RELEASE.json"), encoding="utf-8") as f:
            old = json.load(f)
    except (OSError, ValueError):
        old = {}
    tc.stage("install", "Putting the game's files in place" if not old else
             "Putting version %s's files in place" % new.get("version", "?"))
    names = [n for n in new.get("files", []) if n != "RELEASE.json" and not n.startswith(KEEP)]
    written = 0
    for i, rel in enumerate(names):
        src = os.path.join(source, *rel.split("/"))
        dst = os.path.join(target, *rel.split("/"))
        if not os.path.abspath(dst).startswith(os.path.abspath(target) + os.sep) or not os.path.isfile(src):
            continue
        if os.path.isfile(dst) and os.path.getsize(dst) == os.path.getsize(src) and filecmp.cmp(src, dst, shallow=False):
            continue  # the same bytes: its date stays, and nothing rebuilds for it
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        tmp = dst + ".new"
        shutil.copyfile(src, tmp)
        shutil.copymode(src, tmp)  # the scripts' executable bits
        os.replace(tmp, dst)
        written += 1
        if i % 200 == 0:
            tc.event(progress=i, total=len(names), eta=None, note="files")
    gone = sorted(set(old.get("files", [])) - set(new.get("files", [])))
    removed = 0
    for rel in gone:
        if rel.startswith(KEEP):
            continue
        path = os.path.join(target, *rel.split("/"))
        if os.path.isfile(path):
            os.remove(path)
            removed += 1
    shutil.copyfile(os.path.join(source, "RELEASE.json"), os.path.join(target, "RELEASE.json"))
    print("[update] %s: %d files written, %d already current, %d removed (%s)"
          % (new.get("version", "?"), written, len(names) - written, removed, target))
    tc.event(result="ok", version=new.get("version", ""), written=written, removed=removed)


def unsafe_name(name):
    """Why a path inside an archive or a RELEASE.json list can't be used (None when it can): it must be relative, plain
    forward slashes, no empty / "." / ".." parts and no drive letter."""
    if not name or name.startswith(("/", "\\")) or "\\" in name or "\0" in name:
        return "absolute or backslash path"
    parts = name.split("/")
    if re.match(r"^[A-Za-z]:", parts[0]):
        return "drive letter"
    if any(p in ("", ".", "..") for p in parts):
        return "empty, . or .. part"
    return None


def protected(rel):
    """A path an update of a source install never writes or removes."""
    parts = rel.lower().split("/")
    return (parts[0] in SOURCE_PROTECTED_DIRS or parts[0].endswith(".app") or parts[-1] in SOURCE_PROTECTED_FILES
            or parts[-1].endswith((".iso", ".exe")))


def unpack_source(zip_path, stage):
    """The source zip unpacked into `stage` with every path checked; returns (RELEASE.json's content, [relative paths]).
    Stops, writing nothing outside `stage`, on an absolute or .. path, a symlink or other special entry, a second top
    folder, a file the archive's RELEASE.json doesn't list or a listed one it lacks."""
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(stage)
    real_stage = os.path.realpath(stage)
    try:
        z = zipfile.ZipFile(zip_path)
    except (OSError, zipfile.BadZipFile) as e:
        tc.fail("not a zip file (%s): nothing was changed" % e, "error")
    with z:
        infos = z.infolist()
        tops = set()
        for info in infos:
            why = unsafe_name(info.filename.rstrip("/") if info.is_dir() else info.filename)
            if why:
                tc.fail("the archive holds an unsafe path (%r: %s): nothing was changed" % (info.filename, why), "error")
            mode = (info.external_attr >> 16) & 0o170000
            if mode and mode not in (0o100000, 0o040000):
                tc.fail("the archive holds a link or special file (%r): nothing was changed" % info.filename, "error")
            tops.add(info.filename.split("/", 1)[0])
        if len(tops) != 1:
            tc.fail("not a source archive (one folder expected): nothing was changed", "error")
        prefix = tops.pop() + "/"
        files = {}
        for info in infos:
            if info.is_dir():
                continue
            if not info.filename.startswith(prefix) or info.filename == prefix:
                tc.fail("the archive holds a file outside its folder (%r): nothing was changed" % info.filename, "error")
            rel = info.filename[len(prefix):]
            if rel in files:
                tc.fail("the archive lists %r twice: nothing was changed" % rel, "error")
            target = os.path.join(stage, *rel.split("/"))
            if not os.path.realpath(target).startswith(real_stage + os.sep):
                tc.fail("the archive holds a path that leaves its folder (%r): nothing was changed" % rel, "error")
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with z.open(info) as s_, open(target, "wb") as d_:
                shutil.copyfileobj(s_, d_)
            if (info.external_attr >> 16) & 0o111:
                os.chmod(target, 0o755)
            files[rel] = True
    try:
        with open(os.path.join(stage, "RELEASE.json"), encoding="utf-8") as f:
            new = json.load(f)
    except (OSError, ValueError):
        tc.fail("not a source archive (no valid RELEASE.json): nothing was changed", "error")
    listed = new.get("files") if isinstance(new, dict) else None
    if (not isinstance(listed, list) or new.get("platform") != "source" or not new.get("version")
            or not all(isinstance(n, str) for n in listed)):
        tc.fail("not a source archive (its RELEASE.json isn't a source release's): nothing was changed", "error")
    for n in listed:
        why = unsafe_name(n)
        if why:
            tc.fail("the archive's file list holds an unsafe path (%r: %s): nothing was changed" % (n, why), "error")
    if set(listed) != set(files):
        extra, lacking = sorted(set(files) - set(listed)), sorted(set(listed) - set(files))
        what = (["unlisted " + extra[0]] if extra else []) + (["missing " + lacking[0]] if lacking else [])
        tc.fail("the archive doesn't match its own file list (%s): nothing was changed" % ", ".join(what), "error")
    return new, listed


def stale_deps(mine):
    """Problems of the bundled libraries (deps/) against the source now in place, [] when complete or when there is no
    deps/ (a source install without the bundle: the build downloads them). The Windows bundle's deps/ are Windows'."""
    folder = os.path.join(tc.ROOT, "deps")
    if not os.path.isdir(folder):
        return []
    try:
        return deps.check(folder, "windows" if mine.get("platform") == "windows-source" else None)
    except Exception as e:  # a source the check can't read is itself a reason to look at the libraries again
        return ["could not be checked (%s)" % e]


DEPS_MESSAGE = ("The libraries in deps/ are not the ones this version needs (%s). start-windows.bat will fetch the missing "
                "libraries when you run it (that needs git, which it offers to install).")


def apply_source(mine, zip_path=None, sha256=None, no_checksum=False):
    """A source install: the newest -source.zip's files in place (see the module docstring). The old file of every
    replaced path is kept in build/update/backup until the end and put back if anything fails."""
    root = os.path.abspath(tc.ROOT)
    if not zip_path:
        found = latest(own_repository(mine), SOURCE_SUFFIX)
        if not found or not found["zip"]:
            # nothing to update from yet (the releases before the first -source.zip): as check() says, not an error
            # (tested on Windows 2026-12-01: start-windows.bat update stopped with "the update did not finish")
            print("[update] no source archive (...-source.zip) published yet on github.com/%s: this is %s, nothing "
                  "to update" % (own_repository(mine), mine["version"]))
            tc.event(result="ok", version=mine["version"])
            return
        if version_key(found["version"]) <= version_key(mine["version"]):
            print("[update] already the newest (%s)" % mine["version"])
            tc.event(result="ok", version=mine["version"])
            return
        zip_path = os.path.join(UPDATE_DIR, found["zip"].rsplit("/", 1)[1])
        verified_download(found, zip_path, require=True)
    else:
        if not os.path.isfile(zip_path):
            tc.fail("no such file: " + zip_path, "error")
        if sha256:
            if not parse_digest(sha256):
                tc.fail("--sha256 isn't a SHA-256 digest (64 hex digits)", "error")
            if file_digest(zip_path) != parse_digest(sha256):
                tc.fail("the zip's checksum doesn't match --sha256: nothing was changed", "error")
        elif not no_checksum:
            tc.fail("a source archive needs its checksum: give --sha256 HEX (the .sha256 file next to it), or "
                    "--no-checksum if you made it yourself", "error")
    tc.stage("apply", "Checking the new source archive")
    stage = os.path.join(UPDATE_DIR, "stage")
    new, listed = unpack_source(zip_path, stage)
    own_repository(new)
    tc.stage("apply", "Putting the new source in place")
    backup = os.path.join(UPDATE_DIR, "backup")
    shutil.rmtree(backup, ignore_errors=True)
    os.makedirs(backup)
    names = [n for n in listed if not protected(n)]
    # VERSION and RELEASE.json last: an update that stopped halfway still says the old version (and is offered again)
    names = [n for n in names if n not in ("VERSION", "RELEASE.json")] + [n for n in ("VERSION", "RELEASE.json") if n in names]
    done = []  # (relative path, backup path or None when the file is new)
    try:
        for i, rel in enumerate(names):
            src = os.path.join(stage, *rel.split("/"))
            dst = os.path.join(root, *rel.split("/"))
            if not os.path.realpath(os.path.dirname(dst)).startswith(os.path.realpath(root)) or os.path.islink(dst):
                raise OSError("%s would be written outside the folder" % rel)
            if os.path.isfile(dst) and filecmp.cmp(src, dst, shallow=False):
                continue  # the same bytes: its date stays, and nothing rebuilds for it
            kept = None
            if os.path.lexists(dst):
                kept = os.path.join(backup, "%d" % i)
                shutil.copy2(dst, kept)
            done.append((rel, kept))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            tmp = dst + ".upd"
            shutil.copyfile(src, tmp)
            shutil.copymode(src, tmp)
            os.replace(tmp, dst)
            if i % 200 == 0:
                tc.event(progress=i, total=len(names), eta=None, note="files")
    except (OSError, shutil.Error) as e:
        for rel, kept in reversed(done):
            dst = os.path.join(root, *rel.split("/"))
            try:
                if kept:
                    shutil.copy2(kept, dst)
                elif os.path.isfile(dst):
                    os.remove(dst)
                if os.path.isfile(dst + ".upd"):
                    os.remove(dst + ".upd")
            except OSError:
                pass
        shutil.rmtree(stage, ignore_errors=True)
        shutil.rmtree(backup, ignore_errors=True)
        tc.fail("the update stopped (%s). The folder is as it was: close anything using it and update again" % e,
                "update_incomplete")
    gone = sorted(set(mine.get("files", [])) - set(listed))
    removed = 0
    for rel in gone:
        if unsafe_name(rel) or protected(rel):
            continue
        path = os.path.join(root, *rel.split("/"))
        if os.path.isfile(path) and not os.path.islink(path):
            try:
                os.remove(path)
                removed += 1
            except OSError as e:  # an old file left behind is harmless: the new release doesn't use it
                print("[update] could not remove %s: %s" % (rel, e))
    shutil.rmtree(stage, ignore_errors=True)
    shutil.rmtree(backup, ignore_errors=True)
    if mine.get("platform") == "windows-source":  # the folder stays what it is: the Windows bundle (python/, deps/)
        try:
            path = os.path.join(root, "RELEASE.json")
            with open(path, encoding="utf-8") as f:
                data = json.load(f)
            data["platform"] = "windows-source"
            with open(path, "w", encoding="utf-8") as f:
                json.dump(data, f, indent=0)
        except (OSError, ValueError) as e:
            print("[update] could not mark RELEASE.json as the Windows bundle (%s): harmless" % e)
    message = REBUILD_MESSAGE % new["version"]
    problems = stale_deps(mine)
    if problems:
        message += " " + DEPS_MESSAGE % "; ".join(problems[:3])
    print("[update] %s -> %s (%d files written, %d removed). %s" % (mine["version"], new["version"], len(done), removed, message))
    tc.event(result="ok", version=new["version"], restart=False, rebuild_launcher=True, deps_stale=bool(problems), message=message)


def apply(zip_path=None, appimage_path=None, sha256=None, no_checksum=False):
    if managed():  # before every platform's branch below (Windows zip, macOS app, Linux AppImage)
        tc.fail(MANAGED_MESSAGE + " Updating from inside the game would break its version tracking.", "managed")
    mine = this_release()
    if not mine:
        tc.fail("not a release folder (no RELEASE.json): a git clone updates with git pull", "git_checkout")
    if os.path.exists(os.path.join(tc.ROOT, ".git")) and mine.get("platform") in SOURCE_PLATFORMS:
        tc.fail("this is a git clone: update it with git pull", "git_checkout")
    if source_install(mine):
        apply_source(mine, zip_path, sha256, no_checksum)
        return
    if not zip_path and not appimage_path:  # legacy install (prebuilt zip, DMG, AppImage): never downloaded any more
        tc.fail(LEGACY_MESSAGE % own_repository(mine), "legacy_install")
    if tc.IS_MACOS:
        apply_app(mine, zip_path)
        return
    if not tc.IS_WINDOWS:
        apply_appimage(mine, appimage_path)
        return
    if not zip_path:
        found = latest(own_repository(mine))
        if not found or not found["zip"]:
            tc.fail("no release zip found on GitHub", "network")
        if version_key(found["version"]) <= version_key(mine["version"]):
            print("[update] already the newest (%s)" % mine["version"])
            tc.event(result="ok", version=mine["version"])
            return
        zip_path = os.path.join(UPDATE_DIR, found["zip"].rsplit("/", 1)[1])
        verified_download(found, zip_path)
    tc.stage("apply", "Putting the new release in place")
    failed = []  # (relative path, error): files that could not be written - the rest still goes in
    with zipfile.ZipFile(zip_path) as z:
        top = {n.split("/", 1)[0] for n in z.namelist()}
        if len(top) != 1:
            tc.fail("not a release zip (one folder expected): " + zip_path, "error")
        prefix = top.pop() + "/"
        new = json.loads(z.read(prefix + "RELEASE.json"))
        names = [n for n in z.namelist() if not n.endswith("/")]
        # VERSION and RELEASE.json last, and only when every other file is in: an update that stopped halfway once
        # left a folder saying 0.2.1 with half of 0.1.1's tools (issue 66). With RELEASE.json still the old one, the
        # launcher offers the update again and a second run writes what the first could not.
        last = [prefix + "VERSION", prefix + "RELEASE.json"]
        for i, n in enumerate([n for n in names if n not in last] + [n for n in last if n in names]):
            rel = n[len(prefix):]
            if not rel or rel.startswith(KEEP):
                continue
            if rel in ("VERSION", "RELEASE.json") and failed:
                continue
            target = os.path.join(tc.ROOT, *rel.split("/"))
            if not os.path.abspath(target).startswith(os.path.abspath(tc.ROOT) + os.sep):
                continue
            try:
                put(z, n, target)
            except OSError as e:
                print("[update] could not write %s: %s" % (rel, e))
                failed.append((rel, e))
            if i % 200 == 0:
                tc.event(progress=i, total=len(names), eta=None, note="files")
    if failed:
        locked = [rel for rel, e in failed if isinstance(e, PermissionError)]
        tc.fail("%d of the new release's files could not be written (%s%s)%s. The folder is still the old release: "
                "close the game and anything else using the folder, then update again - or extract the new release's "
                "zip into a new folder." % (
                    len(failed), ", ".join(rel for rel, _ in failed[:3]), ", ..." if len(failed) > 3 else "",
                    "; in use by another program - often an antivirus or a cloud-synced folder" if locked else ""),
                "update_incomplete")
    gone = sorted(set(mine.get("files", [])) - set(new.get("files", [])))
    for rel in gone:
        if rel.startswith(KEEP):
            continue
        path = os.path.join(tc.ROOT, *rel.split("/"))
        if os.path.isfile(path):
            try:
                os.remove(path)
            except PermissionError:
                try:
                    set_aside(path)
                except OSError as e:  # an old file left behind is harmless: the new release doesn't use it
                    print("[update] could not remove %s: %s" % (rel, e))
    print("[update] %s -> %s (%d files, %d removed). Build the game again (the launcher, or python tools/build.py "
          "--recompile-if-needed)." % (mine["version"], new["version"], len(names), len(gone)))
    tc.event(result="ok", version=new["version"], restart=True)  # the launcher offers Restart (its new exe)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("check")
    p = sub.add_parser("apply")
    p.add_argument("--zip", help="a release zip (macOS: its .dmg) to apply instead of downloading the newest")
    p.add_argument("--appimage", help="Linux: an AppImage to put in place instead of downloading the newest")
    p.add_argument("--sha256", help="a source install with --zip: the zip's SHA-256 (the .sha256 file's digest)")
    p.add_argument("--no-checksum", action="store_true", help="a source install with --zip: apply it without a checksum")
    p = sub.add_parser("install")
    p.add_argument("--from", dest="source", required=True, help="the release's files (an AppImage's)")
    p.add_argument("--to", dest="target", required=True, help="the install folder")
    a = ap.parse_args()
    if a.cmd == "install":
        install(a.source, a.target)
        return
    remove_set_aside()
    if a.cmd == "check":
        check()
    else:
        apply(a.zip, a.appimage, a.sha256, a.no_checksum)


if __name__ == "__main__":
    main()
