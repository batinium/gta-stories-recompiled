#!/usr/bin/env python3
"""Checks of tools/ios_pack.py (docs/IOS.md "The game pack").

    python3 tools/ios_pack_check.py          putting a made-up pack into a made-up .ipa: what goes in, what is refused (any computer)
    python3 tools/ios_pack_check.py --sdk    a Mac with Xcode: the headers in ios_pack_sdk/ against the real SDK - every constant, the
                                             size of every type, and the layout of every class the pack shares with the app. After a
                                             change of those headers or of the compiler"""
import contextlib
import io
import os
import plistlib
import re
import struct
import subprocess
import sys
import tempfile
import zipfile

import ios_pack

BAD = []


def check(what, ok, more=""):
    print("%s %s%s" % ("ok  " if ok else "FAIL", what, "" if ok or not more else ": %s" % (more,)))
    if not ok:
        BAD.append(what)


def fake_library(game="lcs", abi=1, headers="0123456789abcdef", platform=2, layout="", extra=b""):
    name = b"@rpath/librecomp_game_%s.dylib\0" % game.encode()
    name += b"\0" * (-len(name) % 8)
    commands = struct.pack("<6I", 0xD, 24 + len(name), 24, 0, 0, 0) + name + struct.pack("<6I", 0x32, 24, platform, 16 << 16, 16 << 16, 0)
    header = struct.pack("<8I", 0xFEEDFACF, 0x0100000C, 0, 6, 2, len(commands), 0, 0)
    return header + commands + b"recomp-game-pack format=1 abi=%d headers=%s game=%s%s\0" % (
        abi, headers.encode(), game.encode(), b" layout=" + layout.encode() if layout else b"") + extra


def insertion(folder):
    def pack(file, **kw):
        library = os.path.join(folder, "librecomp_game_%s.dylib" % kw.get("game", "lcs"))
        with open(library, "wb") as f:
            f.write(fake_library(**kw))
        ios_pack.write_ios_pack(library, os.path.join(folder, file), "16.0")
        return os.path.join(folder, file)

    def shell(file, takes=True, **more):
        path, app = os.path.join(folder, file), "Payload/Some App.app/"
        info = {"CFBundleDisplayName": "Some App", "MinimumOSVersion": "16.0"}
        if takes:
            info["RecompGamePack"] = {"format": 1, "abi": 1, "headers": "0123456789abcdef", "games": ["vcs", "lcs"], **more}
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr(app + "Info.plist", plistlib.dumps(info, fmt=plistlib.FMT_BINARY))
            run = zipfile.ZipInfo(app + "SomeApp")
            run.create_system, run.external_attr = 3, 0o100755 << 16
            z.writestr(run, os.urandom(70000))
            z.writestr(app + "picture \u00fc.png", b"picture")
            z.writestr(app + "_CodeSignature/CodeResources", b"old signature")
        return path

    def refused(what, words, *packs, into=None):
        out = os.path.join(folder, "refused.ipa")
        try:
            quiet(ios_pack.insert, into or app, packs, out)
        except ios_pack.PackError as e:
            check(what, words in str(e) and not os.path.exists(out), e)
        else:
            check(what, False, "it went in")

    def quiet(f, *args):
        with contextlib.redirect_stdout(io.StringIO()) as said:
            f(*args)
        return said.getvalue()

    app = shell("shell.ipa")
    with open(app, "rb") as f:
        before = f.read()
    lcs = pack("lcs.iospack")
    first = os.path.join(folder, "one.ipa")
    quiet(ios_pack.insert, app, [lcs], first)
    with zipfile.ZipFile(app) as a, zipfile.ZipFile(first) as b:
        target = "Payload/Some App.app/Frameworks/librecomp_game_lcs.dylib"
        kept = [i for i in a.infolist() if "_CodeSignature" not in i.filename]
        check("the pack's library is in Frameworks/, and nothing else is new", sorted(b.namelist()) == sorted([i.filename for i in kept] + [target]),
              b.namelist())
        check("the library is whole and may be run", b.read(target) == fake_library() and b.getinfo(target).external_attr >> 16 == 0o100755)
        check("the app's own files are the same, with their rights", all(
            a.read(i) == b.read(i.filename) and i.external_attr == b.getinfo(i.filename).external_attr for i in kept))
    with open(app, "rb") as f:
        check("the shell app did not change", f.read() == before)
    two = os.path.join(folder, "two.ipa")
    quiet(ios_pack.insert, first, [pack("lcs2.iospack", extra=b"new"), pack("vcs.iospack", game="vcs")], two)
    shown = ios_pack.file_contents(two)
    with zipfile.ZipFile(two) as z:
        check("a second pack goes in beside it, a new one replaces the old", len(shown["packs"]) == 2 and
              z.read(target) == fake_library(extra=b"new") and z.namelist().count(target) == 1, shown)
    check("other headers with the same interface: in, with a note", "note" in quiet(
        ios_pack.insert, app, [pack("h.iospack", headers="fedcba9876543210")], os.path.join(folder, "h.ipa")))
    refused("another interface is refused", "another version", pack("abi.iospack", abi=2))
    refused("a game the app does not run is refused", "does not run", pack("other.iospack", game="other"))
    refused("a library for the Simulator is refused", "not for an iPhone", pack("sim.iospack", platform=7))
    refused("the same game twice is refused", "same game", lcs, pack("again.iospack"))
    refused("an app that takes no packs is refused", "does not take", lcs, into=shell("plain.ipa", takes=False))
    tables, placed = shell("tables.ipa", layout="00112233445566aa"), pack("placed.iospack", layout="00112233445566aa")
    quiet(ios_pack.insert, tables, [placed], os.path.join(folder, "placed.ipa"))
    refused("tables in other places are refused", "other places", pack("moved.iospack", layout="00112233445566bb"), into=tables)
    refused("a pack that does not name its tables' places is refused where the app does", "other places", lcs, into=tables)
    damaged = os.path.join(folder, "damaged.iospack")
    with zipfile.ZipFile(lcs) as a, zipfile.ZipFile(damaged, "w") as b:
        b.writestr("pack.json", a.read("pack.json"))
        b.writestr("librecomp_game_lcs.dylib", fake_library() + b"x")
    refused("a damaged pack is refused", "damaged", damaged)
    with open(damaged, "wb") as f:
        f.write(b"no zip")
    refused("a file that is no pack is refused", "not a game pack", damaged)


def sdk(folder):
    sdk_path = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    llvm = ios_pack.llvm_root()
    own = ios_pack.compile_flags({}, llvm, folder)
    real, i = [], 0
    while i < len(own):
        if own[i] == "-isystem":
            i += 2
            continue
        real += [own[i]] if own[i] not in ("--no-default-config", "-nostdinc", "-nostdinc++") else []
        i += 1
    builds = {"own": [os.path.join(llvm, "bin", "clang++")] + own, "sdk": ["xcrun", "clang++"] + real + ["-isysroot", sdk_path]}

    def both(name, text, extra):
        path, out = os.path.join(folder, name), {}
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        for k, cmd in builds.items():
            r = subprocess.run(cmd + extra + [path, "-o", "-"], capture_output=True, text=True)
            if r.returncode:
                raise SystemExit("%s: %s" % (k, r.stderr[-2000:]))
            out[k] = r.stdout
        return out["own"], out["sdk"]

    include = os.path.join(ios_pack.SDK, "include")
    headers = sorted(os.path.relpath(os.path.join(d, f), include).replace(os.sep, "/") for d, _, files in os.walk(include) for f in files)
    texts = {h: open(os.path.join(include, h), encoding="utf-8").read() for h in headers}
    skip = r"_PACK|__DARWIN_C_LEVEL|.*_INITIALIZER$|PTHREAD_ONCE_INIT|errno|std(in|out|err)$|PRI|SCN|HUGE_VAL|INFINITY|NAN$|M_|math_errhandling|MB_CUR_MAX|FE_DFL"
    names = sorted({n for t in texts.values() for n in re.findall(r"^#define (\w+) ", t, re.M) if not re.match(skip, n)})
    types = sorted({n for h, t in texts.items() for n in re.findall(r"^typedef .*?(\w+);$", t, re.M)} - {"FILE", "__uint8_t"})
    source = "".join("#include <%s>\n" % h for h in headers if not h.startswith("_"))
    source += "".join("extern \"C\" { extern const long long c_%s; const long long c_%s = (long long)(%s); }\n" % (n, n, n) for n in names)
    source += "".join("extern \"C\" { extern const long long s_%s; const long long s_%s = sizeof(%s) * 100 + alignof(%s); }\n" % (
        t, t, t, t) for t in types)
    values = [dict(re.findall(r"^@([cs]_\w+) = .*constant i64 (-?\d+)", text, re.M)) for text in both("constants.cpp", source, ["-S", "-emit-llvm"])]
    wrong = ["%s %s, SDK %s" % (n, v, values[1].get(n)) for n, v in values[0].items() if values[1].get(n) != v]
    check("%d constants and %d types are the SDK's" % (len(names), len(types)), not wrong and len(values[0]) == len(names) + len(types), wrong)

    source = "".join('#include "%s"\n' % h for h in ("ps2_runtime_macros.h", "ps2_runtime.h", "ps2_syscalls.h", "ps2_stubs.h",
                                                      "runtime/ps2_vu1.h", "runtime/ps2_vu1_compiled.h"))
    source += "int a = sizeof(PS2Runtime) + sizeof(PS2Memory) + sizeof(R5900Context) + sizeof(VU1Interpreter);\n"
    layouts = []
    for text in both("layouts.cpp", source, ["-Xclang", "-fdump-record-layouts-complete", "-fsyntax-only"]):
        found = {}
        for block in text.split("*** Dumping AST Record Layout")[1:]:
            lines = [x for x in block.splitlines() if "|" in x]
            # the class: its size, and where its own members (one step in) are
            found[lines[0].split("|", 1)[1].strip()] = (lines[-1].strip(), [
                (x.split("|")[0].strip(), x.split()[-1]) for x in lines if re.match(r"\s*[\d:-]+ \|   \S.*\bm_\w+$", x)])
        layouts.append(found)
    common = set(layouts[0]) & set(layouts[1])
    wrong = sorted(n for n in common if layouts[0][n] != layouts[1][n])
    ours = [n for n in common if re.search(r"PS2Runtime$|PS2Memory$|R5900Context$|VU1Interpreter$", n)]
    check("%d classes have the same layout in both, PS2Runtime (%d members) among them" % (
        len(common), max([len(layouts[0][n][1]) for n in ours] or [0])), len(ours) >= 4 and not wrong, wrong[:10])


def main():
    with tempfile.TemporaryDirectory() as folder:
        (sdk if "--sdk" in sys.argv[1:] else insertion)(folder)
    print("%s: %s" % (os.path.basename(__file__), "%d FAILED" % len(BAD) if BAD else "all right"))
    return 1 if BAD else 0


if __name__ == "__main__":
    sys.exit(main())
