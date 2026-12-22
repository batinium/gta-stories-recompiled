#!/usr/bin/env python3
"""After an update, only what really changed is compiled: the source files' times say what their content says.

Ninja compiles what is dated after its last build. An updated source lies about that. GitHub's tarball dates every file at the
tag's commit: everything newer than the player's build (the whole game again), or, when the player built after the tag was made,
everything older (changed files are NOT compiled). RecompLauncher's archives date everything 2020. So build/source_times.json
remembers each file's content and time; before a build, a file whose content is the same gets its old time back (the very same:
clang refuses a precompiled header whose files have another one) and a changed or new one gets today's.

A game built by 0.1.1 or older has no such list. It is made from the source that game was built from, when that is still there
(the launcher's update keeps it as <install>.prev, tools/sa_paths.py sync-source calls remember() before it copies the new one
over it); for RecompLauncher, whose files all have one date, the released source's checksums (tools/released_sources.txt) do. When
none of that is certain, every file counts as changed and the whole game is compiled once.

Not in a git clone (git writes exactly the files it changes) and not in the AppImage until the
launcher's Update has replaced its source (tools/sa_paths.py _sync_incremental).

    python3 tools/source_times.py record VERSION TREE     adds a released source to tools/released_sources.txt
"""
import hashlib
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402

RELEASED = os.path.join(tc.ROOT, "tools", "released_sources.txt")
NAME = "source_times.json"
FEWEST = 1000  # files a real source tree has at least
PACKAGED = 1577836800 * 10**9  # 2020-01-01: the date of every file in RecompLauncher's archives (tools/package_recomplauncher.py)
DAY = 86400 * 10**9 * 3 // 2  # a zip says local time


def build_files(root):
    """What a build reads: the game's inputs, the launcher's, the phones' own code and the scripts the build runs."""
    out = set(tc.game_input_files(root))
    for base in ("launcher", "src/android", "src/ios", "tools"):
        for d, dirs, names in os.walk(os.path.join(root, *base.split("/"))):
            dirs[:] = [x for x in dirs if x != "__pycache__"]
            rel = os.path.relpath(d, root).replace(os.sep, "/")
            out.update(rel + "/" + n for n in names if not n.endswith((".pyc", ".md")))
    return sorted(out - {"tools/released_sources.txt"})


def source_sum(path):
    with open(path, "rb") as f:
        return hashlib.sha1(f.read().replace(b"\r\n", b"\n")).hexdigest()[:16]


def released(info):
    """{file: checksum} of the released source the finished game was built from (build_info.json `info`), {} when not known."""
    out, mine = {}, None
    try:
        with open(RELEASED, encoding="utf-8") as f:
            for line in f:
                word = line.split()
                if line.startswith("@"):
                    mine = word[2] == info.get("inputs_hash")
                elif mine and len(word) == 2:
                    out[word[1]] = word[0]
    except OSError:
        pass
    return out


def ninja_logs(build):
    """Ninja's logs of what was built from the source here."""
    return [p for p in (os.path.join(build, *d, ".ninja_log") for d in (("release",), ("launcher",), ("android", "cxx-pack"), ("android", "cxx-runtime"),
                                                                         ("android", "cxx-launcher"))) if os.path.isfile(p)]


def finished_game(build):
    """build_info.json when every object in `build` is surely from the source it names: nothing was compiled after that game, and
    no object twice (an earlier update may have left old objects behind files with a wrong date). Else {}."""
    info_path = os.path.join(build, "build_info.json")
    try:
        with open(info_path, encoding="utf-8") as f:
            info = json.load(f)
        done = os.path.getmtime(info_path) + 60
        for log in ninja_logs(build):
            if os.path.getmtime(log) > done:
                return {}
        with open(os.path.join(build, "release", ".ninja_log"), encoding="utf-8", errors="replace") as f:
            objects = [w[3] for w in (line.rstrip("\n").split("\t") for line in f) if len(w) > 3 and w[3].endswith((".o", ".obj"))]
        return info if len(objects) == len(set(objects)) else {}
    except (OSError, ValueError):
        return {}


def listed(tree):
    out = {}
    for rel in build_files(tree):
        path = os.path.join(tree, rel)
        try:
            st = os.stat(path)
        except OSError:
            continue
        out[rel] = [st.st_size, st.st_mtime_ns, source_sum(path)]
    return out


def read_ledger(root, build):
    try:
        with open(os.path.join(build, NAME), encoding="utf-8") as f:
            old = json.load(f)
        return old["files"] if old.get("root") == os.path.abspath(root) else {}
    except (OSError, ValueError, KeyError):
        return {}


def write_ledger(root, build, files):
    os.makedirs(build, exist_ok=True)
    path = os.path.join(build, NAME)
    with open(path + ".part", "w", encoding="utf-8") as f:
        json.dump({"root": os.path.abspath(root), "files": files}, f)
    os.replace(path + ".part", path)


def remember(tree, build, root=None):
    """`tree` is the source of the finished game in `build` (and about to be replaced, or already kept elsewhere; the source's
    place is `root`): its files' times go into the list, when there is none yet. The files, {} when that is not certain."""
    root = root or tree
    if read_ledger(root, build) or not os.path.isfile(os.path.join(tree, "VERSION")):
        return {}
    info = finished_game(build)
    if not info or info.get("inputs_hash") != tc.game_inputs_hash(tree, cache=False):
        return {}
    files = listed(tree)
    write_ledger(root, build, files)
    return files


def date_files(root=None, build=None, log=print):
    """Sets the times as described above. (files kept as they were, files changed) or None where nothing is done."""
    root, build = root or tc.ROOT, build or tc.BUILD
    if os.path.exists(os.path.join(root, ".git")):
        return None
    # the AppImage's own copy writes only what changed; once the launcher's Update replaced the source, dates lie there too
    if os.environ.get("SA_SYNC_INCREMENTAL") == "1" and not (os.path.isdir(os.path.abspath(root) + ".prev") or read_ledger(root, build)):
        return None
    old = read_ledger(root, build)
    fresh = not ninja_logs(build)
    base = {}
    if not old and not fresh:
        old = remember(os.path.abspath(root) + ".prev", build, root)
        base = {} if old else released(finished_game(build))
    now, new, kept, changed, refused = time.time_ns(), {}, 0, 0, 0
    for rel in build_files(root):
        path = os.path.join(root, rel)
        try:
            st = os.stat(path)
        except OSError:
            continue
        was = old.get(rel)
        if was and was[:2] == [st.st_size, st.st_mtime_ns]:
            new[rel] = was
            continue
        sha, want = source_sum(path), st.st_mtime_ns
        if fresh:
            want = min(want, now)
        elif was and was[2] == sha:
            want, kept = was[1], kept + 1
        elif base.get(rel) == sha and abs(want - PACKAGED) < DAY:
            kept += 1  # RecompLauncher's one date: the file has the time it had
        else:
            want, changed = now, changed + 1
        if want != st.st_mtime_ns:
            try:
                os.utime(path, ns=(want, want))
                want = os.stat(path).st_mtime_ns  # a file system with coarser times
            except OSError:
                refused += 1  # read-only: its own time stays
                want = st.st_mtime_ns
        new[rel] = [st.st_size, want, sha]
    if new != old:
        write_ledger(root, build, new)
    if kept or changed:
        log("[build] the source was updated: %d files changed, %d are the same as before" % (changed, len(new) - changed))
    if refused:
        log("[build] the time of %d source files could not be set (read-only?)" % refused)
    return kept, changed


def record(version, tree):
    names = build_files(tree)
    if len(names) < FEWEST:
        sys.exit("source_times: %s is not this project's source" % tree)
    lines = []
    try:
        with open(RELEASED, encoding="utf-8") as f:
            lines = f.read().splitlines()
    except OSError:
        lines = ["# The sources of released versions, by checksum (tools/source_times.py): what did not change since is not compiled again."]
    lines.append("@ %s %s" % (version, tc.game_inputs_hash(tree, cache=False)))
    lines += ["%s %s" % (source_sum(os.path.join(tree, rel)), rel) for rel in names]
    with open(RELEASED, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("%s: %s" % (tc.show(RELEASED), version))


if __name__ == "__main__":
    if len(sys.argv) != 4 or sys.argv[1] != "record":
        sys.exit(__doc__)
    record(sys.argv[2], os.path.abspath(sys.argv[3]))
