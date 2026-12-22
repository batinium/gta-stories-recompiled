#!/usr/bin/env python3
"""The plain source zip that updates itself (GTA Stories' release file), and the committed source every package is made of.

    python3 tools/package_source.py [--ref HEAD] [--out DIR] [--allow-dirty]

Writes <name>-<VERSION>-source.zip, the same bytes under the game's other names (RecompLauncher takes no file with "source" in its
name) and a .sha256 of each (`<digest>  <file name>`) into DIR: attach them all. The zip has ONE folder,
<name>-<VERSION>-source/, with every committed file and RELEASE.json (version, repository, commit, "platform": "source", the list of
files). The updater of the players' folders (games/stories/tools/update.py) reads all of that and takes only this zip: names, layout
and RELEASE.json stay as they are. The names are in tools/games/<game>.json; run it in the game's public repository.

Nothing is built, run or uploaded, and no program or library is in it. Every file is checked first: no disc image, PS2 program,
generated code or memory card. A file's date in the zip is the commit's, a day earlier: a zip has no time zone, and a date in the
future made Ninja start over until it gave up.
"""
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
import games  # noqa: E402

ROOT = games.ROOT
FORBIDDEN = re.compile(r"(?i)\.(iso|gzf|cso|cue|elf|chd|pss|irx|img|sapack|bullypack|apk|ipa|mp4|ps2|mcd)$|(^|/)(SLUS|SLES|SCUS|SLPM|SLPS)_|"
                       r"(^|/)generated[^/]*/|(^|/)(mc0|mc0_[^/]*|mc1|sa\.ini|vcs\.ini|bully\.ini)(/|$)")
RELEASE_JSON = "RELEASE.json"


def git(*args):
    return subprocess.run(["git", "-C", ROOT, *args], check=True, capture_output=True).stdout


def game_data(name, data):
    """Why a file is not shipped (its name, or what it begins with), "" when it may be."""
    if FORBIDDEN.search(name) and not (name.startswith("docs/media/") and name.endswith(".mp4")):  # our own clips for the pages
        return "looks like game data or a package"
    if data[:4] == b"\x7fELF" and data[18:20] == b"\x08\x00":
        return "a PS2 program"
    if b"\x01CD001" in (data[:6], data[32768:32774]):
        return "a disc image"
    return ""


def committed_tree(game, ref, left_out=lambda name: False):
    """[(name, mode, bytes)] of the committed tree (git archive: line endings as .gitattributes says) without what left_out(name) names."""
    out = []
    with tarfile.open(fileobj=io.BytesIO(git("archive", "--format=tar", ref))) as t:
        for m in t.getmembers():
            if m.isdir() or left_out(m.name):
                continue
            if not m.isfile():
                sys.exit("package: not a plain file: " + m.name)
            data = t.extractfile(m).read()
            why = game_data(m.name, data)
            if why:
                sys.exit("package: %s, not shipped: %s" % (why, m.name))
            out.append((m.name, 0o755 if m.mode & 0o100 else 0o644, data))
    names = {name: data for name, _, data in out}
    missing = [n for n in game["needed"] if n not in names]
    if missing:
        sys.exit("package: %s is not in %s (commit it first)" % (", ".join(missing), ref))
    if game["recomplauncher"]:
        try:
            setup = json.loads(names["recomplauncher.json"])
        except ValueError as e:
            sys.exit("package: recomplauncher.json is not valid JSON (%s)" % e)
        if setup.get("format") != 1 or setup.get("repo") != game["repository"]:
            sys.exit("package: recomplauncher.json is not a format 1 file for " + game["repository"])
    return out


def version_of(files):
    return next(data for name, _, data in files if name == "VERSION").decode().strip()


def update_manifest(game, version, ref, names):
    """RELEASE.json: what the updater of a source folder reads (which files are the release's own, where newer ones come from)."""
    commit = git("rev-parse", ref + "^{commit}").decode().strip()
    return json.dumps({"version": version, "repository": game["repository"], "commit": commit, "platform": "source",
                       "files": sorted(n for n in names if n != RELEASE_JSON) + [RELEASE_JSON]}, indent=0).encode()


def zip_time(ref):
    """The one date of every file in the zip (the module's text says why a day earlier); SOURCE_DATE_EPOCH names another."""
    when = int(os.environ.get("SOURCE_DATE_EPOCH") or git("log", "-1", "--format=%ct", ref))
    return max(time.gmtime(when - 86400)[:6], (1980, 1, 1, 0, 0, 0))


def write_checksum(path):
    with open(path, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    with open(path + ".sha256", "w", encoding="utf-8", newline="\n") as f:
        f.write("%s  %s\n" % (digest, os.path.basename(path)))
    return digest


def write_source_zip(game, ref, out):
    """The source zip and its other names in `out`; returns their paths."""
    files = committed_tree(game, ref)
    version = version_of(files)
    tag = re.fullmatch(r"v?(\d+\.\d+.*)", ref)
    if tag and tag.group(1) != version:
        sys.exit("package: the tag says %s, VERSION says %s: change VERSION (and commit) before the tag" % (tag.group(1), version))
    files = sorted(f for f in files if f[0] != RELEASE_JSON)
    files.append((RELEASE_JSON, 0o644, update_manifest(game, version, ref, [n for n, _, _ in files])))
    kind = game["packages"]["source"]
    path = os.path.join(out, game.asset(kind["name"], version))
    folder, when = os.path.basename(path)[:-len(".zip")], zip_time(ref)
    os.makedirs(out, exist_ok=True)
    with zipfile.ZipFile(path + ".part", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, mode, data in files:
            info = zipfile.ZipInfo(folder + "/" + name, date_time=when)
            info.create_system, info.external_attr = 3, (0o100000 | mode) << 16
            z.writestr(info, data, zipfile.ZIP_DEFLATED, 9)
    os.replace(path + ".part", path)
    paths = [path] + [os.path.join(out, game.asset(n, version)) for n in kind["same_as"]]
    for same in paths[1:]:
        shutil.copyfile(path, same)
    for p in paths:
        digest = write_checksum(p)
        print("package: %s (%d files, %.1f MB, sha256 %s)" % (p, len(files), os.path.getsize(p) / (1 << 20), digest[:16]))
    return paths


def main(argv=None):
    ap = games.package_options(__doc__, "build/dist, or \"out\" in the game's description")
    ap.add_argument("--allow-dirty", action="store_true", help="go on with uncommitted changes, which are not in the zip")
    a = ap.parse_args(argv)
    game = games.only_game(a.game)
    if not game["packages"].get("source"):
        sys.exit("package: %s has no plain source zip (tools/games/%s.json); tools/package_bundle.py makes its packages" % (game["name"], game["id"]))
    if not a.allow_dirty:
        changed = git("status", "--porcelain", "--untracked-files=normal").decode().splitlines()
        if changed:
            sys.exit("package: uncommitted changes, which would not be in the zip (commit them, or --allow-dirty):\n  " + "\n  ".join(changed[:15]))
    write_source_zip(game, a.ref, os.path.abspath(a.out or os.path.join(ROOT, *game["packages"]["source"].get("out", "build/dist").split("/"))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
