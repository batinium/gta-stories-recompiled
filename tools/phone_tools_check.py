#!/usr/bin/env python3
"""The phone build's tools as tools/phonebuild/pack_tools.py packs them, looked at on a computer (nothing in them is run):

  * every library the programs and Python's modules need is in the file or Android's own
  * nothing in it comes from a package that is not listed with its licence, and no link leaves the folder
  * the kit's Python scripts work without the Python modules that were left out (run here with those modules blocked)

Usage:  python3 tools/phone_tools_check.py [FILE]     default: the packed file of the lock in the cache; 2 when it is not made
"""
import json
import os
import subprocess
import sys
import tarfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "phonebuild"))
import device_pack  # noqa: E402
import pack_tools  # noqa: E402

# modules of Python's own whose libraries are not in the file (pack_tools.py prints them)
BLOCKED = ("_hashlib", "_ssl", "_lzma", "_bz2", "_sqlite3", "readline", "_curses", "_curses_panel", "_dbm", "_gdbm", "_crypt", "pyexpat",
           "_multiprocessing")
PROBE = """
import sys
class Block:
    def find_spec(self, name, path=None, target=None):
        if name in %r:
            raise ImportError("blocked: " + name)
sys.meta_path.insert(0, Block())
for name in list(sys.modules):
    if name in %r:
        del sys.modules[name]
sys.path.insert(0, %r)
import hashlib, importlib, io, json, zipfile
assert hashlib.sha1(b"a").hexdigest().startswith("86f7e437") and hashlib.sha256(b"a").hexdigest().startswith("ca978112")
b = io.BytesIO()
with zipfile.ZipFile(b, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("a", "b" * 1000)
assert zipfile.ZipFile(b).read("a") == b"b" * 1000
for name in %r:
    importlib.import_module(name)
print("imported", len(%r))
"""


def main():
    failures = 0

    def check(ok, what):
        nonlocal failures
        print(("ok   " if ok else "FAIL ") + what)
        failures += 0 if ok else 1

    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "games", "sa.json"), encoding="utf-8") as f:
        modules = [os.path.basename(rel)[:-len(".py")] for rel in device_pack.kit_modules(json.load(f))]
    code = PROBE % (BLOCKED, BLOCKED, os.path.dirname(os.path.abspath(__file__)), modules, modules)
    r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True)
    check(r.returncode == 0, "the kit's %d scripts load, hash and zip without %s%s" % (
        len(modules), ", ".join(BLOCKED), "" if r.returncode == 0 else ": " + r.stderr.strip()[-600:]))

    lock = pack_tools.read_lock()
    check({p["name"] for p in lock["packages"]} == set(pack_tools.PACKAGES), "the lock has every package of PACKAGES")
    check(len({p["version"] for p in lock["packages"] if p["name"] in ("clang", "lld", "libllvm")}) == 1, "the compiler's packages are one version")
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(pack_tools.CACHE, "%s-%s" % (pack_tools.recipe(lock), pack_tools.NAME))
    if not os.path.isfile(path):
        print("SKIP the packed file is not made (tools/phonebuild/pack_tools.py pack): " + path)
        return 1 if failures else 2
    with tarfile.open(path, "r:xz") as t:
        members = {m.name: m for m in t}
        check(all(m.isfile() or m.issym() for m in members.values()) and
              all(n == "SOURCES.txt" or (n.startswith("usr/") and ".." not in n.split("/")) for n in members), "only files and links below usr/")
        bad = [n for n, m in members.items() if m.issym() and
               os.path.normpath(os.path.join(os.path.dirname(n), m.linkname)).replace(os.sep, "/") not in members]
        check(not bad, "every link leads to something in the file %s" % (bad or ""))
        missing, modules_in, runnable = {}, set(), 0
        for n, m in members.items():
            if not m.isfile():
                continue
            runnable += bool(m.mode & 0o100) and n.startswith("usr/bin/")
            if "/lib-dynload/" in n:
                modules_in.add(os.path.basename(n).split(".")[0])
            if ".so" in os.path.basename(n) or n.startswith("usr/bin/"):
                for lib in pack_tools.needed(t.extractfile(m).read()):
                    if lib not in pack_tools.SYSTEM_LIBS and "usr/lib/" + lib not in members:
                        missing.setdefault(lib, []).append(n)
    check(not missing, "every library they need is there or Android's own %s" % (missing or ""))
    check(runnable >= 3, "the three programs are runnable")
    check(not modules_in & set(BLOCKED), "the modules tried without above are the ones not in the file %s" % (sorted(modules_in & set(BLOCKED)) or ""))
    print("phone_tools_check: %s, %.1f MB, %d files" % ("FAILED" if failures else "ok", os.path.getsize(path) / 1e6, len(members)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
