#!/usr/bin/env python3
"""What a package carries so a first setup does not download it: the `bundled/` folder in the source's root.

tools/package_bundle.py (docs/RELEASING.md "What the packages carry") puts one archive there for each library (macOS and Linux:
also each build tool), <id>.tar.xz. A clone, GitHub's own source zip and the launcher's update have no such folder: everything
downloads as before, the libraries with Git or, on a computer without it, as their projects' archives.

Nothing from the folder is used on trust: tools/bundled_lock.json, which is part of the source, has for each item where it
came from (address and SHA-256, or repository and tag) and the SHA-256 of its contents (every file's path, mode and bytes).
What comes out of an archive must have that number, or it is thrown away and the download runs. An updated source with a
newer pin has another number too, so an old archive is never taken for a new version.

    python3 tools/bundled.py            what this computer's setup finds in bundled/ (nothing is unpacked into the build folder)

Used by tools/toolchain.py (CMake, Ninja: into <build>/build-tools; the libraries: into <build>/libs, given to
CMake as FETCHCONTENT_SOURCE_DIR_<NAME>). Standard library only.
"""
import json
import os
import re
import shutil
import sys
import tarfile
from hashlib import sha256

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(ROOT, "bundled")
LOCK = os.path.join(ROOT, "tools", "bundled_lock.json")
MAX_BYTES = 3 << 30  # no item unpacks to more


class Bad(Exception):
    """An archive that is not what the lock says."""


def items():
    """{id: item} of the lock; {} when it is missing."""
    try:
        with open(LOCK, encoding="utf-8") as f:
            return {i["id"]: i for i in json.load(f)["items"]}
    except (OSError, ValueError, KeyError):
        return {}


def present():
    """Does this source come with bundled files at all?"""
    return os.path.isfile(os.path.join(DIR, "contents.json"))


def downloads(deps_dir):
    """doctor.py's answer about the libraries: with this package (bundled/, or an older one's deps/), or by the first build. Never a
    problem: no setup needs git (library_defines)."""
    message = "dependencies came with this download (bundled/)" if present() else \
        "dependencies bundled (deps/)" if os.path.isdir(deps_dir) else ""
    return {"bundled": bool(message), "git": shutil.which("git") or "", "ok": True, "message": message or "the first build downloads the libraries"}


def archive(item_id):
    """The item's archive in bundled/, None when the package does not carry it."""
    path = os.path.join(DIR, item_id + ".tar.xz")
    return path if os.path.isfile(path) else None


def safe_name(name):
    """A relative path below the folder it is unpacked into."""
    parts = name.split("/")
    return bool(name) and not name.startswith("/") and "\\" not in name and ":" not in name and \
        all(p not in ("", ".", "..") for p in parts)


def contents_hash(entries):
    """The SHA-256 of a tree: entries of (path, "x" / "-" / "l", the bytes' SHA-256 or a link's target), in any order."""
    h = sha256()
    for path, kind, what in sorted(entries):
        h.update(("%s %s %s\n" % (kind, what, path)).encode("utf-8"))
    return h.hexdigest()


def unpack_tree(tar, dest, drop=None, strip=0):
    """The tar's files below dest (a new folder); returns their contents_hash. drop: a regular expression of paths left out;
    strip: leading folders taken off a name (GitHub's archives hold one). Raises Bad for an unsafe name or link."""
    skip = re.compile(drop) if drop else None
    entries, links, total = [], [], 0
    for m in tar:
        name = "/".join(m.name.split("/")[strip:]) if strip else m.name
        if m.isdir() or not name or m.name == "pax_global_header" or (skip and skip.search(name)):
            continue
        if not safe_name(name):
            raise Bad("unsafe name %r" % m.name)
        if m.issym():
            if not safe_name(os.path.normpath(os.path.join(os.path.dirname(name) or ".", m.linkname)).replace(os.sep, "/")):
                raise Bad("link %s leaves the folder" % name)
            entries.append((name, "l", m.linkname))
            links.append((name, m.linkname))
            continue
        if not m.isfile():
            raise Bad("%s is neither a file nor a link" % name)
        total += m.size
        if total > MAX_BYTES:
            raise Bad("too big")
        out = os.path.join(dest, *name.split("/"))
        os.makedirs(os.path.dirname(out), exist_ok=True)
        h = sha256()
        with tar.extractfile(m) as src, open(out, "wb") as f:
            for block in iter(lambda: src.read(1 << 20), b""):
                h.update(block)
                f.write(block)
        run = bool(m.mode & 0o111)
        if run and os.name != "nt":
            os.chmod(out, 0o755)
        entries.append((name, "x" if run else "-", h.hexdigest()))
    for name, target in links:  # after the files: nothing is written through a link
        out = os.path.join(dest, *name.split("/"))
        os.makedirs(os.path.dirname(out), exist_ok=True)
        try:
            os.symlink(target, out)
        except OSError:  # Windows without the right to make links: the file's copy
            shutil.copy2(os.path.join(os.path.dirname(out), *target.split("/")), out)
    return contents_hash(entries)


def _place(tmp, target):
    """The finished folder to its name; a virus scanner can hold a program just written for a moment."""
    import time
    shutil.rmtree(target, ignore_errors=True)
    for attempt in range(6):
        try:
            os.replace(tmp, target)
            return
        except PermissionError:
            time.sleep(0.5 * (attempt + 1))
    shutil.copytree(tmp, target, symlinks=True)
    shutil.rmtree(tmp, ignore_errors=True)


def unpack_checked(item, target, opened, strip=0, drop=None):
    """`opened()` (a tarfile) into the folder `target`, when its contents are the lock's. True when it is there."""
    tmp = target + ".unpack"
    shutil.rmtree(tmp, ignore_errors=True)
    try:
        os.makedirs(tmp)
        with opened() as tar:
            got = unpack_tree(tar, tmp, drop, strip)
        if got != item["tree"]:
            raise Bad("its contents are not the pinned ones (%s, expected %s)" % (got[:16], item["tree"][:16]))
        _place(tmp, target)
        return True
    except (Bad, OSError, EOFError, tarfile.TarError) as e:  # damaged, cut short, a Python without lzma
        print("[bundled] %s not used: %s" % (item["id"], e))
    except Exception as e:  # lzma.LZMAError, zlib.error: names a Python without the module does not have
        if type(e).__name__ not in ("LZMAError", "error"):
            raise
        print("[bundled] %s not used: damaged (%s)" % (item["id"], e))
    shutil.rmtree(tmp, ignore_errors=True)
    return False


def tool_item(url):
    """The lock's item for the build tool toolchain.py downloads from `url`, None when the package does not carry it."""
    for item in items().values():
        if item.get("folder") and item["url"] == url and archive(item["id"]):
            return item
    return None


def unpack_tool(item, target):
    """A tool_item unpacked into the folder `target`. False: damaged, the download runs."""
    return unpack_checked(item, target, lambda: tarfile.open(archive(item["id"]), "r:xz"))


def file_item(name):
    """A file the package carries as it is (FFmpeg's source, which CMake unpacks itself): its path when it is the pinned one."""
    import filehash
    for item in items().values():
        path = os.path.join(DIR, name)
        if item.get("file") == name and os.path.isfile(path):
            if filehash.file_hash(path) == item["sha256"]:
                return path
            print("[bundled] %s not used: its SHA-256 is not the pinned one" % name)
    return None


# ---- the libraries -------------------------------------------------------------------------------------------------------

def library_item(name, tag):
    item = items().get("lib-" + name.lower())
    return item if item and item.get("tag") == tag else None


def library_dir(item, libs):
    return os.path.join(libs, "%s-%s" % (item["name"], item["tree"][:8]))


def library_source(item, libs, download=False):
    """The library's unpacked source below `libs` (made now when the package has it, or with download=True from the
    project's own archive: no git needed), None when neither."""
    import toolchain as tc
    target = library_dir(item, libs)
    if os.path.isfile(os.path.join(target, ".sa-ok")):
        return target
    if not archive(item["id"]) and not download:
        return None
    os.makedirs(libs, exist_ok=True)
    done = False
    if archive(item["id"]):
        print("[bundled] %s %s: unpacking the package's copy" % (item["name"], item["tag"]))
        done = unpack_checked(item, tc.long_path(target), lambda: tarfile.open(archive(item["id"]), "r:xz"))
    if not done and download:
        done = _download_library(item, tc.long_path(target))
    if not done:
        return None
    with open(os.path.join(target, ".sa-ok"), "w", encoding="utf-8") as f:
        f.write(item["tree"] + "\n")
    return target


def _download_library(item, target):
    import fetch_url
    part = target + ".download"
    print("[bundled] %s %s: downloading %s" % (item["name"], item["tag"], item["url"]))
    try:
        with fetch_url.open_url(item["url"]) as r, open(part, "wb") as f:
            shutil.copyfileobj(r, f, 1 << 20)
        return unpack_checked(item, target, lambda: tarfile.open(part), strip=1, drop=item.get("drop"))
    except (OSError, ValueError) as e:
        print("[bundled] %s: %s" % (item["name"], e))
        return False
    finally:
        if os.path.exists(part):
            os.remove(part)


def _cached_dir(tc, build_dir, name):
    return tc.cached_value(build_dir, "FETCHCONTENT_SOURCE_DIR_" + name.upper()) or "" if build_dir else ""


def _ours(path, libs):
    return bool(path) and os.path.normcase(os.path.abspath(path)).startswith(os.path.normcase(os.path.abspath(libs)) + os.sep)


def outdated(build_dir, libs):
    """Was the build tree set up with a library that is gone, or with one from here that this source pins at another version?"""
    import deps
    import toolchain as tc
    if not os.path.isfile(os.path.join(build_dir, "CMakeCache.txt")):
        return False
    for d in deps.declared(vulkan=tc.IS_WINDOWS)[0]:
        path = _cached_dir(tc, build_dir, d["name"])
        if not path:
            continue
        item = library_item(d["name"], d["tag"])
        if not os.path.isdir(path) or (_ours(path, libs) and not (
                item and os.path.basename(path) == os.path.basename(library_dir(item, libs)))):
            return True
    return False


def library_defines(build_dir, libs, deps_dir, vulkan=False):
    """CMake's -D for the libraries this source's package carries. A library in deps/ (by hand, an AppImage) is left to
    toolchain.deps_defines, and a tree whose own copy CMake cloned keeps it. Without a package (a clone) and with git: [], CMake
    downloads as always. Without git, what the package does not have at this version is the project's own archive, checked
    against the lock: no setup needs git."""
    import deps
    import toolchain as tc
    wanted, ffmpeg = deps.declared(vulkan=vulkan)
    git = bool(shutil.which("git"))
    if os.path.isfile(os.path.join(deps_dir, "manifest.json")) or (git and not (present() or os.path.isdir(libs))):
        return []
    defines, complete = [], True
    for d in wanted:
        if os.path.isdir(os.path.join(deps_dir, d["name"])):
            continue
        cached = _cached_dir(tc, build_dir, d["name"])
        stale = bool(cached) and (_ours(cached, libs) or not os.path.isdir(cached))
        cloned = build_dir and os.path.isdir(os.path.join(build_dir, "_deps", d["name"].lower() + "-src"))
        item = library_item(d["name"], d["tag"])
        if item and not (cloned and not cached and git):
            path = library_source(item, libs, download=stale or not git)
            if path:
                defines.append("-DFETCHCONTENT_SOURCE_DIR_%s=%s" % (d["name"].upper(), path.replace(os.sep, "/")))
                continue
        complete = False
        if stale:  # CMake's own download again
            defines.append("-DFETCHCONTENT_SOURCE_DIR_%s=" % d["name"].upper())
    if ffmpeg and ffmpeg["file"].endswith(".tar.xz") and not os.path.isfile(os.path.join(deps_dir, ffmpeg["file"])):
        variable = "FFMPEG_SOURCE_URL"  # macOS
        cached = tc.cached_value(build_dir, variable) or "" if build_dir else ""
        fetched = build_dir and os.path.isfile(os.path.join(build_dir, "ThirdParty", "ffmpeg-prefix", "src", ffmpeg["file"]))
        path = file_item(ffmpeg["file"])
        if path and (cached or not fetched):  # a tree that downloaded its own keeps it: another address builds FFmpeg again
            defines.append("-D%s=%s" % (variable, path.replace(os.sep, "/")))
        elif cached and (not path or not os.path.isfile(cached)):
            defines.append("-D%s=" % variable)
    if defines:  # with a library missing CMake must be allowed to fetch it, whatever the tree was set up with
        defines.append("-DFETCHCONTENT_FULLY_DISCONNECTED=" + ("ON" if complete else "OFF"))
    return defines


def main():
    if not present():
        print("[bundled] this source carries no bundled files (%s): the build downloads what it needs" % DIR)
        return 1
    with open(os.path.join(DIR, "contents.json"), encoding="utf-8") as f:
        contents = json.load(f)
    for e in contents["items"]:
        path = os.path.join(DIR, e["archive"])
        print("%-28s %8.1f MB  %s" % (e["id"], e["bytes"] / 1e6, "here" if os.path.exists(path) else "MISSING"))
    for e in contents["not_bundled"]:
        print("%-28s still downloads: %s" % (e["id"], e["why"]))
    return 0


if __name__ == "__main__":
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    sys.exit(main())
