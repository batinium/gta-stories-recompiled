#!/usr/bin/env python3
"""The on-phone build's job (launcher/model/phone_build.h) on a computer: a folder of made-up packages stands for
Termux's server and a script for Python. No network.

Usage:  python3 tools/phone_build_check.py
"""
import gzip
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import headless  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
USR = "./data/data/com.termux/files/usr/"
# stands for Python: shows what it was given, fails when asked to, else writes the pack (and the file to keep, when asked for).
# What device_pack.py itself does with that file: tools/device_pack_check.py
SCRIPT = """#!/bin/sh
echo "$@"
echo "PYTHONHOME=$PYTHONHOME"
echo 'SA_PACK {"stage": "compile", "done": 1, "total": 2}'
[ -f "%s" ] && { echo "device_pack: no luck"; exit 1; }
[ -f "%s" ] && { echo "error: ps2_recomp failed, killed by SIGILL (this phone's processor lacks an instruction the program uses)"; exit 1; }
while [ $# -gt 1 ]; do
  [ "$1" = --out ] && echo pack > "$2"
  [ "$1" = --kept ] && kept="$2"
  [ "$1" = --keep ] && mkdir -p "${kept%%/*}" && echo "build files" > "$kept"
  shift
done
exit 0
"""


KIT = [("kit/kit.json", b"{}", 0o644), ("kit/tools/device_pack.py", b"", 0o644)]


def tar_bytes(files, links=()):
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.GNU_FORMAT) as t:
        for name, text, mode in files:
            info = tarfile.TarInfo(name)
            info.size, info.mode = len(text), mode
            t.addfile(info, io.BytesIO(text))
        for name, target in links:
            info = tarfile.TarInfo(name)
            info.type, info.linkname = tarfile.SYMTYPE, target
            t.addfile(info)
    return data.getvalue()


def deb(data_tar):
    out = b"!<arch>\n"
    for name, body in (("debian-binary", b"2.0\n"), ("data.tar.xz", data_tar)):
        out += ("%-16s%-12s%-6s%-6s%-8s%-10d`\n" % (name, "0", "0", "0", "644", len(body))).encode() + body
        out += b"\n" if len(body) & 1 else b""
    return out


def make_fixture(dir_):
    server = os.path.join(dir_, "server")
    os.makedirs(os.path.join(server, "pool"))
    os.makedirs(os.path.join(server, "dists", "stable", "main", "binary-aarch64"))
    script = (SCRIPT % (os.path.join(dir_, "fail"), os.path.join(dir_, "sigill"))).encode()
    packages = {
        "clang": (deb(tar_bytes([(USR + "bin/clang-21", b"clang", 0o755), (USR + "bin/other", b"x", 0o755),
                                 (USR + "../../../../../../escape", b"x", 0o644)])), "libx"),
        "lld": (deb(tar_bytes([(USR + "bin/lld", b"lld", 0o755)])), ""),
        "libx": (deb(tar_bytes([(USR + "lib/libx.so.1", b"library", 0o644)],
                               [(USR + "lib/libx.so", "libx.so.1"), (USR + "lib/out.so", "/etc/hosts")])), ""),
        "python": (deb(tar_bytes([(USR + "bin/python3.14", script, 0o755)])), "libx"),
    }
    index = ""
    for name, (body, depends) in packages.items():
        index += "Package: %s\nVersion: 1\nFilename: pool/%s.deb\nSize: %d\nSHA256: %s\n%s\n" % (
            name, name, len(body), hashlib.sha256(body).hexdigest(), "Depends: %s\n" % depends if depends else "")
        with open(os.path.join(server, "pool", name + ".deb"), "wb") as f:
            f.write(body)
    # python's file is first a broken one: its checksum differs from the index's
    shutil.move(os.path.join(server, "pool", "python.deb"), os.path.join(dir_, "good.deb"))
    with open(os.path.join(server, "pool", "python.deb"), "wb") as f:
        f.write(b"broken")
    with gzip.open(os.path.join(server, "dists", "stable", "main", "binary-aarch64", "Packages.gz"), "wt") as f:
        f.write(index)
    with open(os.path.join(dir_, "kit.tar"), "wb") as f:
        f.write(tar_bytes(KIT))
    # an app that carries the tools (tools/android_phonebuild.py _add_tools), and one whose copy is damaged
    tools = tar_bytes([("usr/bin/clang-21", b"clang", 0o755), ("usr/bin/lld", b"lld", 0o755), ("usr/lib/libx.so.1", b"library", 0o644),
                       ("usr/bin/python3.14", script, 0o755), ("SOURCES.txt", b"x", 0o644), ("usr/../../escape", b"x", 0o644)],
                      [("usr/lib/libx.so", "libx.so.1"), ("usr/lib/out.so", "/etc/hosts")])
    for name, body in (("kit-carried.tar", tools), ("kit-damaged.tar", tools[:-1] + b"x")):
        with open(os.path.join(dir_, name), "wb") as f:
            f.write(tar_bytes(KIT + [("phonetools.sha256", hashlib.sha256(tools).hexdigest().encode(), 0o644), ("phonetools.tar.xz", body, 0o644)]))


def main():
    work = tempfile.mkdtemp(prefix="sa_phone_build_")
    try:
        fixture, scratch = os.path.join(work, "fixture"), os.path.join(work, "scratch")
        os.makedirs(scratch)
        make_fixture(fixture)
        zflags, zlibs = headless.zlib_args("phone_build_check")
        exe = headless.build_test("phone_build_check", ["tests/phone_build/phone_build_check.cpp", "launcher/model/phone_build.cpp",
                                                        "launcher/model/json.cpp"],
                                  includes=["launcher"], flags=list(headless.FLAGS) + ["-DSA_MODS_ZLIB", *zflags], libs=zlibs,
                                  deps=["launcher/model/phone_build.h"])
        return subprocess.call([exe, fixture, scratch])
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
