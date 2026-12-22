#!/usr/bin/env python3
"""The phone build's compiler and Python as one file for the APK, so the phone downloads nothing (docs/ANDROID.md "Build the pack
on the phone", docs/RELEASING.md "The Android app").

    python3 tools/phonebuild/pack_tools.py pack [--cache DIR]    make phonetools.tar.xz from the locked packages (or say where it is)
    python3 tools/phonebuild/pack_tools.py lock [--cache DIR]    take Termux's packages of today: writes tools_lock.json
    python3 tools/phonebuild/pack_tools.py check [--cache DIR]   the packed file against the lock, nothing is made

tools/android.py puts it into the APK with SA_PHONE_TOOLS=1. Without it the app downloads the same packages when the player asks.

tools_lock.json pins each package by address and SHA-256. Termux keeps only its newest packages, so an address is a 404 within
days: KEEP the cache folder (build/android/phone-tools, or SA_PHONE_TOOLS_CACHE) as long as releases are made from the lock, or run `lock`
and test the build on a phone again.

What goes in is worked out, not listed: the programs (clang, lld, python), clang's headers, Python's library without the parts
launcher/model/phone_build.cpp leaves out, and every shared library those need (their DT_NEEDED entries). A Python module whose library
would need a package outside PACKAGES is left out. No file is changed. Standard library only.
"""
import argparse
import hashlib
import io
import json
import lzma
import os
import re
import shutil
import struct
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import termux_fetch  # noqa: E402

LOCK = os.path.join(HERE, "tools_lock.json")
CACHE = os.environ.get("SA_PHONE_TOOLS_CACHE") or os.path.join(ROOT, "build", "android", "phone-tools")
NAME = "phonetools.tar.xz"
PREFIX = "data/data/com.termux/files/"
# the only packages files are taken from, each with its licence. Not openssl, readline, gdbm, ncurses, sqlite, expat, bzip2, xz: only
# Python modules need them that the pack build never imports (tests: tools/phone_tools_check.py).
PACKAGES = {
    "clang": "Apache-2.0 WITH LLVM-exception", "libllvm": "Apache-2.0 WITH LLVM-exception", "lld": "Apache-2.0 WITH LLVM-exception",
    "python": "PSF-2.0", "libc++": "Apache-2.0 WITH LLVM-exception", "libxml2": "MIT", "libiconv": "LGPL-2.1-or-later (the library)",
    "zstd": "BSD-3-Clause (its choice over GPL-2.0)", "zlib": "Zlib", "libffi": "MIT",
    "libandroid-support": "MIT, BSD and Apache-2.0 parts",
}
# libiconv is LGPL: its source is published next to the APK. Termux builds it unpatched with --enable-extra-encodings
# (github.com/termux/termux-packages, packages/libiconv/build.sh, which this address and checksum are from).
LGPL_SOURCE = {"1.19.1": ("https://mirrors.kernel.org/gnu/libiconv/libiconv-1.19.1.tar.gz",
                          "9a06844846d664d7122161700c10a64480d7c7bcead3091925a785b38c91edab")}
SYSTEM_LIBS = {"libc.so", "libdl.so", "libm.so", "liblog.so", "libandroid.so"}  # Android's own
PROGRAMS = re.compile(r"^usr/bin/(lld|clang-[0-9]+|python3\.[0-9]+)$")
PYTHON_LEFT_OUT = re.compile(r"^usr/lib/python3[^/]*/(test|idlelib|tkinter|ensurepip|site-packages|turtledemo|config-[^/]*)(/|$)")
EPOCH = 1577836800
RECIPE = 1  # raise it when choose_files(), content() or write_tar_xz() makes another file


def fail(text):
    sys.exit("pack_tools: " + text)


def read_lock():
    with open(LOCK, encoding="utf-8") as f:
        return json.load(f)


def needed(data):
    """The DT_NEEDED names of a 64-bit little-endian ELF, [] for anything else."""
    if data[:6] != b"\x7fELF\x02\x01":
        return []
    phoff, = struct.unpack_from("<Q", data, 32)
    phsize, phnum = struct.unpack_from("<HH", data, 54)
    loads, dynamic = [], None
    for i in range(phnum):
        kind, _, off, vaddr, _, size = struct.unpack_from("<IIQQQQ", data, phoff + i * phsize)
        if kind == 1:
            loads.append((vaddr, off, size))
        elif kind == 2:
            dynamic = off, size
    if not dynamic:
        return []
    names, strtab = [], 0
    for at in range(dynamic[0], dynamic[0] + dynamic[1], 16):
        tag, value = struct.unpack_from("<QQ", data, at)
        if tag == 0:
            break
        if tag == 1:
            names.append(value)
        elif tag == 5:
            strtab = value
    base = next(off + strtab - vaddr for vaddr, off, size in loads if vaddr <= strtab < vaddr + size)
    return [data[base + n:data.index(b"\0", base + n)].decode() for n in names]


def deb_files(path):
    """{name below files/: bytes, or the target of a link as text} and the set of runnable names of a .deb's data."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"!<arch>\n":
        fail(path + " is not a .deb")
    off = 8
    while off < len(data):
        member, size = data[off:off + 16].decode().strip(), int(data[off + 48:off + 58])
        if member.startswith("data.tar"):
            out, runnable = {}, set()
            with tarfile.open(fileobj=io.BytesIO(data[off + 60:off + 60 + size])) as t:
                for m in t:
                    name = m.name[2:] if m.name.startswith("./") else m.name
                    if not name.startswith(PREFIX) or ".." in name.split("/"):
                        continue
                    name = name[len(PREFIX):]
                    if m.issym():
                        out[name] = m.linkname
                    elif m.isfile():
                        out[name] = t.extractfile(m).read()
                        if m.mode & 0o100:
                            runnable.add(name)
            return out, runnable
        off += 60 + size + (size & 1)
    fail(path + " holds no data")


def choose_files(files):
    """The names that go in: the programs and modules, and what they need."""
    def library(name):
        """The links and the file behind lib/<name>, None when no package here has it."""
        chain, path = [], "usr/lib/" + name
        while path in files and len(chain) < 8:
            chain.append(path)
            if isinstance(files[path], bytes):
                return chain
            path = os.path.normpath(os.path.join(os.path.dirname(path), files[path])).replace(os.sep, "/")
        return None

    def closure(name):
        """What `name` needs, itself included; (names, missing libraries)."""
        got, missing, todo = set(), set(), [name]
        while todo:
            at = todo.pop()
            if at in got:
                continue
            got.add(at)
            for lib in needed(files[at]) if isinstance(files[at], bytes) else ():
                chain = library(lib)
                if chain:
                    todo += chain
                elif lib not in SYSTEM_LIBS:
                    missing.add(lib)
        return got, missing

    kept, left_out = set(), {}
    programs = [n for n in files if PROGRAMS.match(n)]
    if len(programs) != 3:
        fail("expected clang, lld and python, found: " + ", ".join(sorted(programs)))
    for name in programs:
        got, missing = closure(name)
        if missing:
            fail("%s needs %s: which package has it (PACKAGES)?" % (name, ", ".join(sorted(missing))))
        kept |= got
    for name, data in files.items():
        if "__pycache__" in name or not isinstance(data, bytes):
            continue
        if re.match(r"^usr/lib/clang/[^/]+/include/", name):
            kept.add(name)
        elif name.startswith("usr/lib/python3") and name.count("/") > 2 and not PYTHON_LEFT_OUT.match(name):
            got, missing = closure(name)
            if missing:
                left_out[name.rsplit("/", 1)[1].split(".")[0]] = sorted(missing)
            else:
                kept |= got
    if files.get("usr/bin/ld.lld") == "lld":
        kept.add("usr/bin/ld.lld")
    return kept, left_out


def package_path(cache, package):
    return os.path.join(cache, "deb", package["sha256"] + ".deb")


def get_packages(cache, lock):
    os.makedirs(os.path.join(cache, "deb"), exist_ok=True)
    for p in lock["packages"]:
        path = package_path(cache, p)
        if not os.path.isfile(path):
            print("[phone-tools] downloading %s %s" % (p["name"], p["version"]))
            try:
                data = termux_fetch.get("", p["url"])
            except OSError as e:
                fail("%s: %s. Termux removes old packages: use the cache folder this lock was made with (SA_PHONE_TOOLS_CACHE), or run "
                     "`pack_tools.py lock` and test the new compiler on a phone" % (p["url"], e))
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
        with open(path, "rb") as f:
            got = hashlib.sha256(f.read()).hexdigest()
        if got != p["sha256"]:
            fail("%s has SHA-256 %s, the lock says %s: delete it" % (path, got, p["sha256"]))


def content(cache, lock):
    """{name: (kind, data)} of the file, with a list of where everything is from."""
    files, runnable, owner = {}, set(), {}
    for p in lock["packages"]:
        got, run = deb_files(package_path(cache, p))
        files.update(got)
        runnable |= run
        owner.update((n, p["name"]) for n in got)
    kept, left_out = choose_files(files)
    out = {n: ("l" if isinstance(files[n], str) else "x" if n in runnable else "-", files[n]) for n in kept}
    used = {owner[n] for n in kept}
    if used != set(PACKAGES):
        fail("no file was taken from " + ", ".join(sorted(set(PACKAGES) - used)))
    notes = ["The compiler and Python of the phone's pack build: files of these Termux packages (https://termux.dev), unchanged.", ""]
    for p in lock["packages"]:
        notes.append("%s %s\n  %s\n  licence: %s\n" % (p["name"], p["version"], p["url"], PACKAGES[p["name"]]))
    notes.append("Their build recipes: https://github.com/termux/termux-packages (packages/<name>). libiconv's source is published next to "
                 "this app's APK.\n")
    out["SOURCES.txt"] = ("-", "\n".join(notes).encode())
    return out, left_out


def package_licences(dest, cache=CACHE):
    """The packages' own licence texts into dest/phone-tools-<package>.txt (the APK's assets/licenses). The texts the packages only
    name (zstd, libiconv, libc++, clang and lld as libllvm's) are in THIRD_PARTY_NOTICES.md and the NDK's notice."""
    lock = read_lock()
    get_packages(cache, lock)
    made = []
    for p in lock["packages"]:
        files, _ = deb_files(package_path(cache, p))
        texts = [files[n] for n in sorted(files) if isinstance(files[n], bytes) and
                 re.match(r"^usr/share/doc/%s/(copyright|LICENSE)[^/]*$" % re.escape(p["name"]), n)]
        if texts:
            made.append(p["name"])
            with open(os.path.join(dest, "phone-tools-%s.txt" % p["name"]), "wb") as f:
                f.write(b"\n\n".join(texts))
    missing = {"libllvm", "python", "libxml2", "zlib", "libffi", "libandroid-support"} - set(made)
    if missing:
        fail("no licence text in " + ", ".join(sorted(missing)))


def write_tar_xz(entries, path):
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.GNU_FORMAT) as t:
        for name in sorted(entries, key=lambda n: (entries[n][0] == "l", os.path.splitext(n)[1], n)):
            kind, data = entries[name]
            info = tarfile.TarInfo(name)
            info.mtime, info.mode = EPOCH, 0o755 if kind == "x" else 0o644
            if kind == "l":
                info.type, info.linkname = tarfile.SYMTYPE, data
                t.addfile(info)
            else:
                info.size = len(data)
                t.addfile(info, io.BytesIO(data))
    # an 8 MB dictionary, as the packages themselves: what the phone needs to unpack it (64 MB saves 1.2 MB of 45)
    filters = [{"id": lzma.FILTER_LZMA2, "preset": 9 | lzma.PRESET_EXTREME, "dict_size": 8 << 20}]
    with open(path + ".part", "wb") as f:
        f.write(lzma.compress(raw.getvalue(), check=lzma.CHECK_CRC32, filters=filters))
    os.replace(path + ".part", path)
    return len(raw.getvalue())


def recipe(lock):
    """What decides the file: the packages and the rules above."""
    rules = [RECIPE, PROGRAMS.pattern, PYTHON_LEFT_OUT.pattern, sorted(PACKAGES.items()), lock["packages"]]
    return hashlib.sha256(json.dumps(rules, sort_keys=True).encode()).hexdigest()[:16]


def packed_tools(cache=CACHE):
    """The packed file's path; made when the cache has none of this recipe."""
    lock = read_lock()
    path = os.path.join(cache, "%s-%s" % (recipe(lock), NAME))
    if not os.path.isfile(path):
        get_packages(cache, lock)
        entries, left_out = content(cache, lock)
        size = write_tar_xz(entries, path)
        print("[phone-tools] %d files, %.0f MB unpacked; Python modules left out: %s" % (len(entries), size / 1e6, ", ".join(sorted(left_out))))
    print("[phone-tools] %s (%.1f MB)" % (path, os.path.getsize(path) / 1e6))
    return path


def lgpl_source(dest, cache=CACHE):
    """libiconv's source into dest, checked: published with an APK that carries these tools."""
    version = next(p["version"] for p in read_lock()["packages"] if p["name"] == "libiconv")
    if version not in LGPL_SOURCE:
        fail("libiconv %s: put the address and SHA-256 of its source into LGPL_SOURCE (Termux's build.sh has both)" % version)
    url, sha256 = LGPL_SOURCE[version]
    path = os.path.join(cache, url.rsplit("/", 1)[1])
    if not os.path.isfile(path):
        os.makedirs(cache, exist_ok=True)
        with open(path + ".part", "wb") as f:
            f.write(termux_fetch.get("", url))
        os.replace(path + ".part", path)
    with open(path, "rb") as f:
        if hashlib.sha256(f.read()).hexdigest() != sha256:
            fail("%s is not the source it should be: delete it" % path)
    shutil.copy2(path, dest)


def lock_packages():
    packages = termux_fetch.read_index(termux_fetch.BASE)
    termux_fetch.choose(packages)  # stops when the compiler's packages are not one version
    lock = {"comment": "made by tools/phonebuild/pack_tools.py lock", "packages": [
        {"name": n, "version": packages[n]["Version"], "url": termux_fetch.BASE + packages[n]["Filename"], "sha256": packages[n]["SHA256"]}
        for n in PACKAGES]}
    with open(LOCK, "w", encoding="utf-8", newline="\n") as f:
        json.dump(lock, f, indent=1)
        f.write("\n")
    print("[phone-tools] wrote %s: now `pack`, then build a pack on a phone with it" % LOCK)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=("pack", "lock", "check"))
    ap.add_argument("--cache", default=CACHE)
    a = ap.parse_args()
    if a.what == "lock":
        lock_packages()
    elif a.what == "pack":
        packed_tools(os.path.abspath(a.cache))
    else:
        path = os.path.join(a.cache, "%s-%s" % (recipe(read_lock()), NAME))
        print("[phone-tools] " + (path if os.path.isfile(path) else "not made yet for this lock: " + path))
        sys.exit(0 if os.path.isfile(path) else 1)


if __name__ == "__main__":
    main()
