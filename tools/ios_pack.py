#!/usr/bin/env python3
"""A game pack for iPhone / iPad: build it from your own disc's code, and put it into the app's .ipa. Windows, Linux or a Mac; no
Xcode, no Mac needed, nothing of Apple's (docs/IOS.md "The game pack").

    python3 tools/ios_pack.py build GAME [--generated DIR] [--out FILE.iospack] [--jobs N]
    python3 tools/ios_pack.py insert SHELL.ipa PACK.iospack [PACK ...] [--out FILE.ipa]
    python3 tools/ios_pack.py info FILE              what an .iospack, a library or an .ipa holds

`build` compiles the code recompiled from your disc (generated-*/) with the LLVM the Windows build uses too (llvm-mingw, pinned; it is
downloaded into build/build-tools when it is not there). `insert` puts packs into the shell app, the .ipa without game code that a
release has, and writes a new, unsigned .ipa; a pack that is already in it is replaced. Sign that .ipa with your sideload tool afterwards.
The result holds code made from your disc: it is for you, never share it.

What a game's pack is made of: games/<name>/ios_pack.json (San Andreas: game/sa/ios_pack.json). Exit code 1 and one sentence when something does not fit."""
import argparse
import concurrent.futures
import glob
import hashlib
import json
import os
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import time
import zipfile

from ios_ipa import PACK_FORMAT, PackError, library_name, pack_stamp, read_ios_pack, write_ios_pack

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SDK = os.path.join(HERE, "ios_pack_sdk")
MIN_IOS = "16.0"
CPU = ["-mcpu=apple-a9", "-mtune=apple-m1"]  # the oldest chip iOS / iPadOS 16 runs on, as the app (cmake/ReleaseMode.cmake)
UNITY = 32         # generated files in one compiler run


# ---- the game -------------------------------------------------------------------------------------------------------------------
def game_spec(game):
    found = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "game*", "*", "ios_pack.json"))):
        with open(path, encoding="utf-8") as f:
            spec = json.load(f)
        found.update({g: dict(spec, **own) for g, own in spec["games"].items()})
    if game not in found:
        raise PackError("No game pack for '%s'. Games: %s." % (game, ", ".join(sorted(found)) or "none"))
    return found[game]


def interface(spec):
    """(abi, headers): the interface number, and the hash of the headers as the app's CMake makes it"""
    with open(os.path.join(ROOT, spec["abi"]["file"]), encoding="utf-8") as f:
        abi = re.search(r"^#define %s (\d+)" % spec["abi"]["name"], f.read(), re.M)
    if "own" in spec["headers"]:  # the runtime's headers and the game's own one, as src/core/pack_interface.cmake hashes them
        import pack_abi_check
        if not abi:
            raise PackError("%s does not name the interface" % spec["abi"]["file"])
        return int(abi.group(1)), pack_abi_check.interface_id(ROOT, spec["headers"]["own"])
    with open(os.path.join(ROOT, spec["headers"]["file"]), encoding="utf-8") as f:
        text = f.read()
    block = re.search(r"set\(%s\s(.*?)\)" % spec["headers"]["name"], text, re.S)
    if not abi or not block:
        raise PackError("%s / %s do not name the interface" % (spec["abi"]["file"], spec["headers"]["file"]))
    values = dict(re.findall(r'set\((\w+) "([^"]*)"\)', text), CMAKE_SOURCE_DIR=ROOT)
    digest = hashlib.sha256()
    for path in re.findall(r'"([^"]+)"', block.group(1)):
        while "${" in path:
            path = re.sub(r"\$\{(\w+)\}", lambda m: values[m.group(1)], path)
        with open(path, "rb") as f:
            digest.update(f.read().hex().encode("ascii"))
    return int(abi.group(1)), digest.hexdigest()[:16]


def layout_id(spec, generated=None):
    """Where the recompiler puts the game's tables, as the stamp has it ("" for a game that moves none): of the code in `generated`, or
    of a standard conversion (None)"""
    if not spec.get("layout"):
        return ""
    import table_layout
    try:
        layout = table_layout.generated_layout(generated) if generated else table_layout.standard_layout()
    except table_layout.LayoutError as e:
        raise PackError(str(e))
    return hashlib.sha1(layout.encode()).hexdigest()[:16]


def prepare_generated(spec, generated):
    """What a build makes from the converted code before it compiles it (San Andreas: tools/fast_functions.py)"""
    for script in spec.get("before", []):
        if subprocess.run([sys.executable, "-X", "utf8", os.path.join(ROOT, script), generated], cwd=ROOT).returncode != 0:
            raise PackError("%s could not work with the code in %s." % (os.path.basename(script), generated))


# ---- build ----------------------------------------------------------------------------------------------------------------------
LLVM_URL = "https://github.com/mstorsjo/llvm-mingw/releases/download/20261020/"
LLVM = {  # the release Windows builds use (toolchain.LLVM_MINGW_DOWNLOADS), for the other computers
    "macos": (LLVM_URL + "llvm-mingw-20261020-ucrt-macos-universal.tar.xz",
              "e9c13e4ede38e715003ffc674d4d00a1088df8235439d1f0c16188ff0704c17e", "llvm-mingw-20261020-ucrt-macos-universal"),
    "linux-x86_64": (LLVM_URL + "llvm-mingw-20261020-ucrt-ubuntu-22.04-x86_64.tar.xz",
                     "55064b60b991a1e1e8090b8c2f84e82b22cfe5903d12c159d65064cf5e8ae335",
                     "llvm-mingw-20261020-ucrt-ubuntu-22.04-x86_64"),
    "linux-aarch64": (LLVM_URL + "llvm-mingw-20261020-ucrt-ubuntu-22.04-aarch64.tar.xz",
                      "ca16bb0f4f485876496fa46ad8d353c525eba57d0cf9e9e49ec1738fe4810151",
                      "llvm-mingw-20261020-ucrt-ubuntu-22.04-aarch64"),
}
SSE2NEON = ("https://raw.githubusercontent.com/DLTcollab/sse2neon/v1.9.1/sse2neon.h",
            "78632498a57bf7e080e84cb8d74c47ce93b204cece77eab79de2908eb8bc92ed")


def llvm_root():
    import toolchain as tc
    if tc.IS_WINDOWS:
        return os.path.dirname(tc.llvm_mingw_bin())
    given = os.environ.get("SA_LLVM_MINGW")
    if given:
        return given
    key = tc.download_platform()
    folder = os.path.join(tc.TOOLS_DIR, LLVM.get(key, ("", "", "?"))[2])
    if not os.path.isfile(os.path.join(folder, "bin", "clang")):
        tc._download_tool("llvm-mingw", LLVM, tc._clang_probe, (tc.MIN_CLANG,), ["clang"], code="no_clang",
                          hint="unpack an llvm-mingw (github.com/mstorsjo/llvm-mingw) and set SA_LLVM_MINGW to its folder")
    return folder


def sse2neon():
    """The folder of sse2neon.h: the one the Mac build fetched, else downloaded"""
    for folder in (os.path.join(ROOT, "deps", "sse2neon"), os.path.join(ROOT, "build", "build-tools", "sse2neon-1.9.1")):
        path = os.path.join(folder, "sse2neon.h")
        if os.path.isfile(path) and hashlib.sha256(open(path, "rb").read()).hexdigest() == SSE2NEON[1]:
            return folder
    import fetch_url
    with fetch_url.open_url(SSE2NEON[0]) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != SSE2NEON[1]:
        raise PackError("sse2neon.h was downloaded damaged. Try again.")
    os.makedirs(folder, exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return folder


def compile_flags(spec, llvm, generated_ee, simulator=False, abi=0):
    """What the app's own build passes to the generated code (ps2xRuntime's CMakeLists.txt and cmake/ReleaseMode.cmake)"""
    clang_dirs = glob.glob(os.path.join(llvm, "lib", "clang", "*", "include"))
    cxx = [os.path.dirname(p) for p in glob.glob(os.path.join(llvm, "*", "include", "c++", "v1", "__config"))] + \
          [os.path.dirname(p) for p in glob.glob(os.path.join(llvm, "include", "c++", "v1", "__config"))]
    if not clang_dirs or not cxx:
        raise PackError("The LLVM in %s has no C++ library headers." % llvm)
    runtime = os.path.join(ROOT, "third_party", "PS2Recomp")
    flags = ["--target=arm64-apple-ios" + MIN_IOS + ("-simulator" if simulator else ""), "--no-default-config", "-nostdinc", "-nostdinc++"]
    for d in (os.path.join(SDK, "cxx"), cxx[0], clang_dirs[0], os.path.join(SDK, "include")):
        flags += ["-isystem", d]
    for d in [os.path.join(ROOT, p) for p in spec.get("includes", [])] + [
            sse2neon(), generated_ee, os.path.join(ROOT, "src"), os.path.join(runtime, "ps2xRuntime", "include"),
            os.path.join(runtime, "ps2xRuntime", "src", "lib", "Kernel"), os.path.join(runtime, "ps2xIOP", "include")]:
        flags += ["-I", d]
    defines = ["PS2X_ENABLE_IOP_RPC_TRACE=1", "PS2_RUNTIME_LOGS=1", "USE_SSE2NEON", "SSE2NEON_PRECISE_DIV=1", "SSE2NEON_PRECISE_DP=1",
               "SSE2NEON_PRECISE_MINMAX=1", "SSE2NEON_PRECISE_SQRT=1", "NDEBUG"] + [d.replace("{abi}", str(abi)) for d in spec.get("defines", [])]
    flags += ["-D" + d for d in defines]
    return flags + ["-std=gnu++20", "-O2", "-fPIC", "-ffp-contract=off", "-fno-strict-aliasing", "-fno-math-errno",
                    "-fno-stack-protector", "-w"] + CPU


def run(cmd):
    kw = {"creationflags": 0x4000} if os.name == "nt" else {"preexec_fn": lambda: os.nice(10)}  # below normal: the PC stays usable
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", **kw)
    if r.returncode != 0:
        raise PackError("%s failed:\n%s" % (os.path.basename(cmd[0]), (r.stdout + r.stderr)[-3000:]))


def light_vu1_flags(clang, work):
    """(the big programs' flags, the fast ones'): the top CMakeLists.txt's, "The VU1 programs were half of the whole compile". LLVM's own
    switches come and go with its versions: each only where this compiler takes it"""
    probe = os.path.join(work, "probe.cpp")
    with open(probe, "w", encoding="utf-8") as f:
        f.write("int main() { return 0; }\n")
    light, fast = ["-O1", "-fno-unroll-loops"], ["-O2", "-fno-unroll-loops"]
    for switch in ("rotation-max-header-size=0", "enable-misched=false", "enable-load-pre=false", "enable-pre=false"):
        option = ["-mllvm", "-" + switch]
        if subprocess.run([clang, "--target=arm64-apple-ios" + MIN_IOS, "-c", probe, "-o", os.devnull] + option, capture_output=True).returncode == 0:
            fast += option
            light += option if "pre=" not in switch else []
    return light, fast


def build_ios_pack(game, generated=None, out=None, jobs=None, simulator=False, on_progress=None):
    started = time.time()
    spec = game_spec(game)
    generated = os.path.abspath(generated or os.path.join(ROOT, spec["generated"]))
    ee = os.path.join(generated, "ee")
    sources = [f for f in sorted(glob.glob(os.path.join(glob.escape(ee), "*.cpp")))]
    if not sources:
        raise PackError("No code from your disc in %s. Convert the disc first (the launcher's Setup, or the game's build with its disc)."
                        % generated)
    prepare_generated(spec, generated)
    single = [f for f in sources if os.path.basename(f).startswith("register_functions")]  # these kinds: one file, one compiler run
    batched = [f for f in sources if f not in single]
    for folder in ["vu1"] + spec.get("folders", []):
        single += sorted(glob.glob(os.path.join(glob.escape(generated), folder, "*.cpp")))
    single += [os.path.join(ROOT, *p.split("/")) for p in spec.get("sources", [])]
    abi, headers = interface(spec)
    layout = layout_id(spec, generated)
    llvm = llvm_root()
    exe = ".exe" if os.name == "nt" else ""
    clang, lld = (os.path.join(llvm, "bin", n + exe) for n in ("clang++", "ld.lld"))
    flags = compile_flags(spec, llvm, ee, simulator, abi)
    kind = "-simulator" if simulator else ""
    work = os.path.join(ROOT, "build", "iospack", game + kind)
    os.makedirs(work, exist_ok=True)
    own_flags = {}  # of a file that is compiled otherwise than the rest
    if spec.get("light_vu1"):
        import device_pack
        light, fast = light_vu1_flags(clang, work)
        for f in single:
            if os.path.basename(f).startswith("vu1_fast_part"):
                own_flags[f] = fast
            elif os.path.basename(f).startswith("vu1_compiled_part") and device_pack.heavy_vu1(f):
                own_flags[f] = light

    pch_text = "".join('#include "%s"\n' % h for h in ("ps2_runtime_macros.h", "ps2_runtime.h", "ps2_recompiled_functions.h",
                                                       "ps2_recompiled_stubs.h", "ps2_syscalls.h", "ps2_stubs.h"))
    # everything a compiler run sees besides its own source: an object whose name has the same key is still good
    seen = hashlib.sha256(json.dumps([flags, pch_text]).encode())
    header_files = [p for d in (os.path.join(ROOT, "third_party", "PS2Recomp"), SDK) for p in glob.glob(d + "/**/*.h", recursive=True)]
    for p in sorted(header_files + glob.glob(os.path.join(glob.escape(generated), "*", "*.h"))):
        with open(p, "rb") as f:
            seen.update(f.read())
    pch_source, pch = os.path.join(work, "pack_pch.hxx"), os.path.join(work, "pack-%s.pch" % seen.hexdigest()[:16])
    if not (os.path.isfile(pch) and os.path.isfile(pch_source)):  # the text is also included as it is, by files the precompiled one does not fit
        with open(pch_source, "w", encoding="utf-8") as f:
            f.write(pch_text)
        run([clang] + flags + ["-x", "c++-header", pch_source, "-o", pch + ".new"])
        os.replace(pch + ".new", pch)

    units = [batched[i:i + UNITY] for i in range(0, len(batched), UNITY)] + [[f] for f in single]
    stamp = "recomp-game-pack format=%d abi=%d headers=%s game=%s%s" % (PACK_FORMAT, abi, headers, game, " layout=" + layout if layout else "")
    stamp_source = os.path.join(work, "stamp.cpp")
    with open(stamp_source, "w", encoding="utf-8") as f:
        f.write('extern "C" __attribute__((visibility("default"), used)) const char recomp_game_stamp[] = "%s";\n' % stamp)
    units.append([stamp_source])

    def compile_unit(files):
        key, own = seen.copy(), own_flags.get(files[0], [])
        key.update("".join(own).encode())
        for path in files:
            with open(path, "rb") as f:
                key.update(f.read())
        base = os.path.join(work, key.hexdigest()[:24])
        if not os.path.isfile(base + ".o"):
            with open(base + ".cpp", "w", encoding="utf-8") as f:
                f.writelines('#include "%s"\n' % p.replace("\\", "/") for p in files)
            run([clang] + flags + own + (["-include", pch_source] if own else ["-include-pch", pch]) + ["-c", base + ".cpp", "-o", base + ".o.new"])
            os.replace(base + ".o.new", base + ".o")
            os.remove(base + ".cpp")
        return base + ".o"

    print("[ios-pack] %s: %d files of code from your disc, %d compiler runs" % (game, len(sources), len(units)), flush=True)
    jobs = jobs or os.cpu_count() or 4
    objects = [None] * len(units)
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        order = sorted(range(len(units)), key=lambda i: -sum(os.path.getsize(f) for f in units[i]))
        todo = {pool.submit(compile_unit, units[i]): i for i in order}
        try:
            for n, done in enumerate(concurrent.futures.as_completed(todo), 1):
                objects[todo[done]] = done.result()
                if on_progress:
                    on_progress(n, len(units))
                if n % 20 == 0 or n == len(units):
                    print("[ios-pack] %d of %d" % (n, len(units)), flush=True)
        except BaseException:
            for waiting in todo:
                waiting.cancel()
            raise
    for old in set(glob.glob(os.path.join(glob.escape(work), "*.o"))) - set(objects):
        os.remove(old)

    name = library_name(game)
    library = os.path.join(work, name)
    response = os.path.join(work, "objects.txt")
    with open(response, "w", encoding="utf-8") as f:
        f.write("\n".join(objects) + "\n")
    run([lld, "-flavor", "ld64", "-dylib", "-arch", "arm64", "-platform_version", "ios" + kind, MIN_IOS, MIN_IOS,
         "-install_name", "@rpath/" + name, "-undefined", "dynamic_lookup", "-dead_strip", "-x",
         "-adhoc_codesign",  # leaves the place for the player's signature
         "-filelist", response, os.path.join(SDK, "lib", "libSystem.tbd"), os.path.join(SDK, "lib", "libc++.tbd"), "-o", library])
    out = os.path.abspath(out or os.path.join(ROOT, "build", "iospack", "%s%s.iospack" % (game, kind)))
    write_ios_pack(library, out, MIN_IOS)
    print("[ios-pack] %s: %.0f MB, %.0f s\n[ios-pack] It holds code from your disc: keep it for yourself."
          % (out, os.path.getsize(out) / 1e6, time.time() - started))
    return out


# ---- the library file (Mach-O) ------------------------------------------------------------------------------------
def read_library(data):
    """{arch, platform, min_os, kind, name, libraries} of a Mach-O library; PackError when it is none for an iPhone"""
    if len(data) < 32 or data[:4] == b"\xca\xfe\xba\xbe" or struct.unpack_from("<I", data)[0] != 0xFEEDFACF:
        raise PackError("The library in the pack is not one for an iPhone.")
    _, cpu, _, kind, count = struct.unpack_from("<5I", data)
    info = {"arch": "arm64" if cpu == 0x0100000C else "cpu 0x%x" % cpu, "kind": kind, "platform": None, "min_os": None, "name": None,
            "libraries": []}
    at = 32
    for _ in range(count):
        cmd, size = struct.unpack_from("<2I", data, at)
        if size < 8 or at + size > len(data):
            raise PackError("The library in the pack is damaged.")
        if cmd == 0x32:  # LC_BUILD_VERSION
            platform, minos = struct.unpack_from("<2I", data, at + 8)
            info["platform"] = {2: "ios", 7: "ios-simulator", 1: "macos"}.get(platform, str(platform))
            info["min_os"] = "%d.%d" % (minos >> 16, (minos >> 8) & 255)
        elif cmd in (0xD, 0xC, 0x80000018):  # LC_ID_DYLIB, LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB
            start = at + struct.unpack_from("<I", data, at + 8)[0]
            text = data[start:at + size].split(b"\0")[0].decode("utf-8", "replace")
            if cmd == 0xD:
                info["name"] = text
            else:
                info["libraries"].append(text)
        at += size
    return info


def checked_pack(path):
    """(pack.json, the library's bytes); PackError when the pack is damaged or its library is not one an iPhone loads"""
    meta, data = read_ios_pack(path)
    info = read_library(data)
    if info["arch"] != "arm64" or info["platform"] != "ios" or info["kind"] != 6 or info["name"] != "@rpath/" + library_name(meta["game"]):
        raise PackError("%s is made for %s %s, not for an iPhone or iPad." % (path, info["platform"], info["arch"]))
    return meta, data


# ---- insert ---------------------------------------------------------------------------------------------------------------------
def shell_info(z):
    """(the app's folder in the .ipa, Info.plist)"""
    plists = [n for n in z.namelist() if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist", n)]
    if len(plists) != 1:
        raise PackError("This is not an .ipa with one app in it.")
    return plists[0][:-len("Info.plist")], plistlib.loads(z.read(plists[0]))


def shell_takes(shell):
    """What the shell .ipa says it takes: {format, abi, headers, games}; PackError when it is no app for packs."""
    try:
        with zipfile.ZipFile(shell) as z:
            want = shell_info(z)[1].get("RecompGamePack")
    except (OSError, zipfile.BadZipFile) as e:
        raise PackError("%s can't be read (%s)." % (shell, e))
    if not want:
        raise PackError("The app in %s does not take game packs." % shell)
    return want


def insert(shell, packs, out=None):
    out = os.path.abspath(out or os.path.splitext(shell)[0] + "-with-game.ipa")
    if os.path.exists(out) and os.path.samefile(shell, out):
        raise PackError("Choose another name for the new .ipa: the shell app stays as it is.")
    new = {}
    try:
        z = zipfile.ZipFile(shell)
    except (OSError, zipfile.BadZipFile) as e:
        raise PackError("%s can't be read (%s)." % (shell, e))
    with z:
        app, info = shell_info(z)
        want = info.get("RecompGamePack")
        if not want:
            raise PackError("The app in %s does not take game packs." % shell)
        for path in packs:
            meta, data = checked_pack(path)
            if meta["format"] != want["format"] or meta["abi"] != want["abi"]:
                raise PackError("%s is for another version of the app (interface %s, this app has %s). Build the pack again with the version "
                                "the app came from." % (path, meta["abi"], want["abi"]))
            if meta["game"] not in want["games"]:
                raise PackError("%s: this app does not run %s, only %s." % (path, meta["game"], ", ".join(want["games"])))
            if tuple(map(int, meta["min_os"].split("."))) > tuple(map(int, info["MinimumOSVersion"].split(".")[:2])):
                print("[ios-pack] note: this pack needs iOS %s" % meta["min_os"])
            if meta.get("layout", "") != want.get("layout", ""):
                raise PackError("%s: the game's tables are in other places than this app expects. Convert the disc again with the version the "
                                "app came from, then build the pack again." % path)
            if meta["headers"] != want["headers"]:
                print("[ios-pack] note: %s was made with other sources than this app; the interface is the same." % path)
            target = app + "Frameworks/" + library_name(meta["game"])
            if target in new:
                raise PackError("Two packs for the same game (%s)." % meta["game"])
            new[target] = data
        signature = app + "_CodeSignature/"  # it would no longer be right; the sideload tool makes a new one
        tmp = out + ".new"
        try:
            with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as w:
                for item in z.infolist():
                    if item.filename in new or item.filename.startswith(signature) or item.filename == app + "embedded.mobileprovision":
                        continue
                    with z.open(item) as src, w.open(item, "w", force_zip64=item.file_size > 1 << 31) as dst:  # name, date, rights, links
                        shutil.copyfileobj(src, dst, 1 << 20)
                for name, data in sorted(new.items()):
                    item = zipfile.ZipInfo(name, time.localtime()[:6])
                    item.create_system, item.external_attr, item.compress_type = 3, 0o100755 << 16, zipfile.ZIP_DEFLATED
                    w.writestr(item, data)
            os.replace(tmp, out)
        finally:
            if os.path.exists(tmp):
                os.remove(tmp)
    print("[ios-pack] %s: %s\n[ios-pack] Not signed yet: sign and install it with your sideload tool. It holds code from your disc: "
          "never share it." % (out, ", ".join(sorted(os.path.basename(n) for n in new))))
    return out


def file_contents(path):
    with open(path, "rb") as f:
        head = f.read(4)
    if head[:2] != b"PK":
        with open(path, "rb") as f:
            data = f.read()
        return dict(read_library(data), **pack_stamp(data))
    with zipfile.ZipFile(path) as z:
        if "pack.json" in z.namelist():
            meta, data = checked_pack(path)
            return dict(meta, libraries=read_library(data)["libraries"])
        app, info = shell_info(z)
        packs = [n for n in z.namelist() if re.fullmatch(re.escape(app) + r"Frameworks/librecomp_game_\w+\.dylib", n)]
        return {"app": info.get("CFBundleDisplayName"), "takes": info.get("RecompGamePack"), "packs": [pack_stamp(z.read(n)) for n in packs]}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    b = sub.add_parser("build")
    b.add_argument("game")
    b.add_argument("--generated")
    b.add_argument("--out")
    b.add_argument("--jobs", type=int)
    b.add_argument("--simulator", action="store_true", help="development: for the iOS Simulator, not a phone")
    i = sub.add_parser("insert")
    i.add_argument("shell")
    i.add_argument("packs", nargs="+")
    i.add_argument("--out")
    s = sub.add_parser("info")
    s.add_argument("file")
    a = p.parse_args()
    try:
        if a.command == "build":
            build_ios_pack(a.game, a.generated, a.out, a.jobs, a.simulator)
        elif a.command == "insert":
            insert(a.shell, a.packs, a.out)
        else:
            print(json.dumps(file_contents(a.file), indent=1))
    except PackError as e:
        print("[ios-pack] " + str(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
