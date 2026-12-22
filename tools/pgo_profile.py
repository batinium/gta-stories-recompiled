#!/usr/bin/env python3
"""The profile that comes with the source: which parts of the game's code run often (docs/PERFORMANCE.md "Profile-guided
optimisation"). Every ThinLTO build uses it; nobody has to train one.

    python3 tools/pgo_profile.py --show                        what is in it
    python3 tools/pgo_profile.py --fits                        whether it still fits the converted code (after a build): 0 = yes
    python3 tools/pgo_profile.py --pack build/pgo/sa.profdata  put a newly trained profile in its place

game/profile/sa.profdata.z holds, for each function that ran in the training tour (tools/pgo_train.py): its name (fn_<address>, or a
name from this source), a hash of its shape and how often each branch was taken. No code, no data and no text of the disc, no path.
A function whose shape changed since is compiled as without a profile. SA_PGO=0 or `build.py --no-profile`: none is used.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402

PACKED = os.path.join(tc.ROOT, "game", "profile", "sa.profdata.z")
DIGITS = 7  # bits kept of a count after the first (0.4 %): what the compiler needs are proportions, and round numbers pack better
FORMAT = 12  # the newest profile format that clang 19, the oldest compiler the game builds with, reads


def unpacked():
    """build/pgo/shipped-<hash>.profdata, written when it is not there; "" without a packed one. The hash is in the name, so a new
    profile is a new compile command and everything is compiled with it."""
    try:
        with open(PACKED, "rb") as f:
            packed = f.read()
        data = zlib.decompress(packed)
    except (OSError, zlib.error):
        return ""
    path = os.path.join(tc.BUILD, "pgo", "shipped-%s.profdata" % hashlib.sha1(data).hexdigest()[:10])
    if not (os.path.isfile(path) and os.path.getsize(path) == len(data)):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
        for old in glob.glob(os.path.join(os.path.dirname(path), "shipped-*.profdata")):
            if old != path:
                os.remove(old)
    return path


def game_compiler(env):
    """The C++ compiler a fresh build tree gets."""
    for define in tc.compiler_defines(env):
        key, _, value = define.partition("=")
        if key == "-DCMAKE_CXX_COMPILER":
            return value
    return "clang++"


def readable(path, env):
    """Whether the compiler can read the profile: an older clang than the one that wrote it may not."""
    cxx = game_compiler(env)
    with tempfile.TemporaryDirectory(prefix="sa_pgo_") as d:
        src = os.path.join(d, "probe.cpp")
        with open(src, "w", encoding="utf-8") as f:
            f.write("int probe(int x) { return x > 3 ? x : 0; }\n")
        cmd = [cxx, "-c", src, "-fprofile-instr-use=" + path, "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-missing"]
        try:
            r = subprocess.run(tc.resolve(cmd, env), cwd=d, env=env, capture_output=True, text=True, errors="replace")
        except OSError as e:
            return str(e)
    return "" if r.returncode == 0 else (r.stderr or "exit code %d" % r.returncode).strip().splitlines()[0]


def shipped(env):
    """The profile for this build (a path with '/'), or "" - switched off (SA_PGO=0), none in the source, or not readable here."""
    if os.environ.get("SA_PGO", "1") == "0":
        print("[build] profile: not used (SA_PGO=0)")
        return ""
    path = unpacked()
    if not path:
        return ""
    why = readable(path, env)
    if why:
        print("[build] profile: not used, this compiler cannot read it (%s)" % why)
        return ""
    return path.replace(os.sep, "/")


CONVERTED = re.compile(r"fn_[0-9A-F]{8}_0x")  # its record stays when it never ran: the compiler then makes it small and puts it aside


def rounded(count):
    keep = count.bit_length() - 1 - DIGITS
    return count if keep <= 0 else (count >> keep) << keep


def slim(text):
    """(text, functions kept): a profile in llvm-profdata's text form without the functions that never ran and with rounded counts."""
    out = []
    lines = text.splitlines()
    i = 0
    while i < len(lines) and lines[i].startswith(":"):
        out.append(lines[i])
        i += 1
    kept = 0
    while i < len(lines):
        while i < len(lines) and (not lines[i] or lines[i].startswith("#")):
            i += 1
        if i >= len(lines):
            break
        name, shape = lines[i], lines[i + 2]
        i += 3
        while lines[i].startswith("#"):
            i += 1
        n = int(lines[i])
        i += 1
        while lines[i].startswith("#"):
            i += 1
        counts = [int(v) for v in lines[i:i + n]]
        i += n
        while i < len(lines) and lines[i]:  # indirect call targets: not kept, they name functions by a hash of their name
            i += 1
        if not any(counts) and not CONVERTED.search(name):
            continue
        kept += 1
        out += [name, shape, str(n)] + [str(rounded(c)) for c in counts] + [""]
    return "\n".join(out) + "\n", kept


def write_packed(source, env):
    """game/profile/sa.profdata.z from a trained profile."""
    tool = tc.llvm_profdata(env)
    text = subprocess.run([tool, "merge", "-text", "-o", "-", source], env=env, capture_output=True, text=True, check=True).stdout
    small, kept = slim(text)
    leak = [m for m in re.findall(r"[^\s]*[/\\][^\s]*", small)]
    if leak:
        tc.fail("the profile holds paths: %s" % ", ".join(sorted(set(leak))[:5]))
    with tempfile.TemporaryDirectory(prefix="sa_pgo_") as d:
        a, b = os.path.join(d, "a.proftext"), os.path.join(d, "b.profdata")
        with open(a, "w", encoding="utf-8") as f:
            f.write(small)
        subprocess.run([tool, "merge", "-o", b, a], env=env, check=True)
        with open(b, "rb") as f:
            data = f.read()
    version = int.from_bytes(data[8:12], "little")
    if version > FORMAT:
        tc.fail("%s writes format %d; clang 19 reads up to %d: train and pack with an older clang (Xcode's)" % (tool, version, FORMAT))
    os.makedirs(os.path.dirname(PACKED), exist_ok=True)
    with open(PACKED, "wb") as f:
        f.write(zlib.compress(data, 9))
    print("[profile] %s: %d functions, %.1f MB, %.1f MB packed"
          % (tc.show(PACKED), kept, len(data) / 1e6, os.path.getsize(PACKED) / 1e6))


def fits(tree, env):
    """Compiles three batches of converted functions of a build that uses the profile and counts the ones it no longer matches."""
    with open(os.path.join(tree, "compile_commands.json"), encoding="utf-8") as f:
        batches = [c for c in json.load(f) if re.search(r"unity_\d+_cxx\.cxx$", c["file"]) and "-fprofile-instr-use=" in c["command"]]
    if len(batches) < 10:
        sys.exit("%s was not built with the profile: nothing to compare" % tc.show(tree))
    functions = stale = 0
    for c in (batches[len(batches) * i // 4] for i in (1, 2, 3)):
        command = c["command"].rsplit(" -o ", 1)[0] + " %s -S -emit-llvm -Xclang -disable-llvm-passes -Wprofile-instr-out-of-date -o %s" % (
            c["file"], os.devnull)
        said = subprocess.run(command, shell=True, cwd=c["directory"], env=env, capture_output=True, text=True, errors="replace")
        if said.returncode:
            sys.exit("a batch did not compile:\n" + said.stderr[-1500:])
        m = re.search(r"of (\d+) functions?, (\d+) ha", said.stderr)
        with open(c["file"], encoding="utf-8") as f:
            functions += f.read().count("#include")
        stale += int(m.group(2)) if m else 0
    print("[profile] converted functions looked at: %d, with another shape than when trained: %d" % (functions, stale))
    if stale * 20 > functions:
        print("[profile] it no longer fits: train a new one (docs/PERFORMANCE.md \"Profile-guided optimisation\")")
        return 1
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--show", action="store_true")
    p.add_argument("--fits", action="store_true")
    p.add_argument("--tree", default=tc.BUILD_DIR, help="with --fits: the build")
    p.add_argument("--pack", metavar="PROFDATA")
    a = p.parse_args()
    env = tc.build_env()
    if a.fits:
        sys.exit(fits(a.tree, env))
    if a.pack:
        write_packed(a.pack, env)
    path = unpacked()
    if not path:
        sys.exit("no profile in " + tc.show(PACKED))
    subprocess.call([tc.llvm_profdata(env), "show", "--topn=20", path], env=env)
    print("[profile] %s: %s" % (tc.show(path), readable(path, env) or "readable by this compiler"))


if __name__ == "__main__":
    main()
