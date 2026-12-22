#!/usr/bin/env python3
"""Does the Android native code run on an ARMv8.0 phone (Cortex-A53 / A73: Snapdragon 662 and 680, issues #13 and #15)?

    python3 tools/android_arch_check.py                 the APK's libraries in build/android/jniLibs and every .apk / .sapack
                                                        in build/android/out
    python3 tools/android_arch_check.py FILE_OR_DIR ... .so files, executables, folders of them, .apk and .sapack archives
    python3 tools/android_arch_check.py --self-test      the classifier against two tiny programs built with the NDK
    python3 tools/android_arch_check.py --counts         print the counts only, never fail (before / after tables)

llvm-objdump (the NDK's) disassembles every .so and counts the instructions an ARMv8.0 CPU does not have: LSE atomics
(cas, ldadd, swp ...), RDM (sqrdmlah), fp16 arithmetic, dot product, LDAPR / RCpc, pointer authentication that is not a
hint. LSE inside clang's outline-atomics helpers (__aarch64_cas4_acq_rel ...) is how the code uses LSE where the CPU has
it, with a plain ldxr / stxr loop everywhere else: those functions are left out. Also listed, never an error: the optional
ARMv8.0 extensions (CRC32, AES, SHA, PMULL), which a program may use behind a run-time test; a count there only says
where to look. The exit code is 1 when a pack or library has an instruction ARMv8.0 lacks.

A pack library made for the older baseline is fine on every phone; one that fails here must say "armv8.2" in pack.json
(tools/device_pack.py PACK_ARCH, tools/android.py pack) so an ARMv8.0 phone refuses it with a sentence.
"""
import collections
import glob
import os
import re
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sa_paths  # noqa: E402  the data home's android/ folder (build/android in a source folder)

# clang's outline-atomics helpers (compiler-rt, linked into every library that uses an atomic)
HELPER = re.compile(r"^__aarch64_(cas|swp|ld(add|clr|eor|set))\d+_(relax|acq|rel|acq_rel)(_sync)?$")

LSE = re.compile(r"^(cas|casp|ld(add|clr|eor|set|smax|smin|umax|umin)|st(add|clr|eor|set|smax|smin|umax|umin)|swp)"
                 r"(a|l|al)?(b|h)?$")
FP_ARITH = re.compile(r"^(fabs|fneg|fadd|fsub|fmul|fdiv|fsqrt|fmadd|fmsub|fnmadd|fnmsub|fnmul|fmla|fmls|fmax|fmin|fmaxnm|fminnm|"
                      r"fmaxp|fminp|fmaxnmp|fminnmp|faddp|fcmp|fcmpe|fccmp|fccmpe|fcsel|fcmeq|fcmgt|fcmge|fcmlt|fcmle|facge|"
                      r"facgt|frint\w*|fcvt[mnpaz][su]|scvtf|ucvtf|frecpe|frecps|frsqrte|frsqrts|frecpx|fmulx|fabd|fmov|"
                      r"fmaxv|fminv|fmaxnmv|fminnmv|faddv)$")
CATEGORIES = (  # (name, test on mnemonic, operand text) -> bool
    ("LSE atomics", lambda m, o: bool(LSE.match(m))),
    ("RDM (sqrdmlah)", lambda m, o: m in ("sqrdmlah", "sqrdmlsh")),
    ("fp16 arithmetic", lambda m, o: bool(FP_ARITH.match(m)) and bool(re.search(r"\bh\d+\b|\.[48]h\b", o))),
    ("dot product", lambda m, o: m in ("sdot", "udot", "usdot", "sudot")),
    ("LDAPR / RCpc", lambda m, o: m.startswith(("ldapr", "ldapur", "stlur"))),
    ("pointer authentication", lambda m, o: bool(re.match(
        r"^(pac(i|d)[ab]|pac(i|d)z[ab]|pacga|aut(i|d)[ab]|aut(i|d)z[ab]|bra[ab]z?|blra[ab]z?|reta[ab]|ereta[ab]|ldra[ab]|xpac[id])$", m))),
)
OPTIONAL_NAME = "optional ext (crc, aes, sha, pmull)"
DISPATCHED_NAME = "run-time dispatched (FFmpeg dotprod / i8mm / sve)"
RUNTIME_DISPATCHED = re.compile(r"dotprod|i8mm|_sve|_sme")
OPTIONAL = re.compile(r"^(crc32\w*|aes\w*|sha1\w*|sha256\w*|pmull2?)$")
INSN = re.compile(r"^\s*[0-9a-f]+:\s+([a-z][a-z0-9.]*)\s*(.*)$")
SYMBOL = re.compile(r"^[0-9a-f]+ <(.*)>:$")


def objdump_path():
    import android_env
    import android_pins as pins
    sdk = android_env.find_sdk()
    if os.environ.get("SA_OBJDUMP"):
        return os.environ["SA_OBJDUMP"]
    if sdk:
        for p in glob.glob(os.path.join(sdk, "ndk", pins.NDK_VERSION, "toolchains", "llvm", "prebuilt", "*", "bin", "llvm-objdump*")):
            return p
    raise SystemExit("android_arch_check: no llvm-objdump (the NDK %s, or SA_OBJDUMP)" % pins.NDK_VERSION)


def classify(mnem, ops):
    """The category of an instruction an ARMv8.0 CPU does not have (or may not have), else None."""
    for name, test in CATEGORIES:
        if test(mnem, ops):
            return name
    return OPTIONAL_NAME if OPTIONAL.match(mnem) else None


def beyond_v8_0(path, objdump):
    """({category: count}, {category: [first symbols]}, helper_instructions) of one ELF file."""
    count, where, helpers = collections.Counter(), collections.defaultdict(list), 0
    p = subprocess.Popen([objdump, "-d", "--no-show-raw-insn", "--demangle", path], stdout=subprocess.PIPE, text=True, errors="replace",
                         bufsize=1 << 20)
    symbol, in_helper = "", False
    history = []    # the last two instructions: (mnemonic, operands)
    pending = None  # an LSE instruction not yet counted: (category, symbol, after a `ldrb w16; cbz w16` guard); the next one decides

    def settle(next_mnem):
        nonlocal pending, helpers
        if pending is None:
            return
        name, where_, guarded = pending
        pending = None
        # clang's helper: `ldrb w16, [x16, ..]; cbz w16, L; <LSE>; ret; L: ldxr / stxr loop` (stripped libraries have no names)
        if in_helper or (guarded and next_mnem == "ret"):
            helpers += 1
            return
        count[name] += 1
        if len(where[name]) < 3 and where_ not in where[name]:
            where[name].append(where_)

    for line in p.stdout:
        if line.endswith(">:\n") and not line.startswith(" "):
            settle("")
            m = SYMBOL.match(line.rstrip())
            symbol = m.group(1) if m else ""
            in_helper = bool(HELPER.match(symbol))
            history = []
            continue
        m = INSN.match(line)
        if not m:
            continue
        mnem, ops = m.group(1), m.group(2)
        settle(mnem)
        name = classify(mnem, ops)
        if name == "LSE atomics":
            guarded = len(history) == 2 and history[1][0] == "cbz" and history[1][1].startswith("w16,") and history[0][0] == "ldrb" \
                and history[0][1].startswith("w16,")
            pending = (name, symbol, guarded)
        elif name:
            if name == "dot product" and RUNTIME_DISPATCHED.search(symbol):
                name = DISPATCHED_NAME  # FFmpeg picks these by HWCAP at run time
            count[name] += 1
            if len(where[name]) < 3 and symbol not in where[name]:
                where[name].append(symbol)
        history = (history + [(mnem, ops)])[-2:]
    settle("")
    p.wait()
    return count, where, helpers


def is_elf(path):
    try:
        with open(path, "rb") as f:
            return f.read(4) == b"\x7fELF"
    except OSError:
        return False


def libraries(args, scratch):
    """(label, path of an ELF file) for every argument: a file, a folder (its .so files) or an archive (its .so entries)."""
    for a in args:
        if os.path.isdir(a):
            for p in sorted(glob.glob(os.path.join(a, "**", "*.so"), recursive=True) + glob.glob(os.path.join(a, "**", "*.sapack"), recursive=True)
                            + glob.glob(os.path.join(a, "**", "*.apk"), recursive=True)):
                yield from libraries([p], scratch)
        elif zipfile.is_zipfile(a):
            with zipfile.ZipFile(a) as z:
                for name in z.namelist():
                    if name.endswith(".so"):
                        dest = os.path.join(scratch, str(len(os.listdir(scratch))) + "_" + os.path.basename(name))
                        with open(dest, "wb") as f:
                            f.write(z.read(name))
                        yield "%s!%s" % (os.path.basename(a), name), dest
        elif is_elf(a):
            yield os.path.basename(a), a


def report(args, counts_only=False):
    objdump = objdump_path()
    bad = 0
    total = collections.Counter()
    with tempfile.TemporaryDirectory(prefix="arch_check_") as scratch:
        for label, path in libraries(args, scratch):
            count, where, helpers = beyond_v8_0(path, objdump)
            hard = {k: v for k, v in count.items() if k not in (OPTIONAL_NAME, DISPATCHED_NAME)}
            bad += bool(hard)
            total.update(count)
            note = ", ".join("%s %d (%s)" % (k, v, ", ".join(s[:48] for s in where[k])) for k, v in sorted(count.items())) or "clean"
            print("%-5s %-58s outline-atomics helper insns %-5d %s" % ("FAIL" if hard else "ok", label[:58], helpers, note))
    print("total: " + (", ".join("%s %d" % (k, v) for k, v in sorted(total.items())) or "no instruction beyond ARMv8.0"))
    return 0 if counts_only else int(bool(bad))


SAMPLE = """#include <atomic>
#include <arm_neon.h>
std::atomic<int> a; std::atomic<long> b;
__attribute__((noinline)) int add(int x) { return a.fetch_add(x) + (int)b.exchange(x); }
__attribute__((noinline)) bool cas(int e, int d) { return a.compare_exchange_strong(e, d); }
int main(int argc, char **) { return add(argc) + cas(1, 2); }
"""


def check_classifier():
    import android_env
    import android_pins as pins
    sdk = android_env.find_sdk()
    clangs = glob.glob(os.path.join(sdk or "/nonexistent", "ndk", pins.NDK_VERSION, "toolchains", "llvm", "prebuilt", "*", "bin", "clang++"))
    if not clangs:
        print("skip self-test: no NDK")
        return 0
    objdump = objdump_path()
    fails = 0
    with tempfile.TemporaryDirectory(prefix="arch_check_") as d:
        src = os.path.join(d, "t.cpp")
        with open(src, "w") as f:
            f.write(SAMPLE)
        for flags, expect_lse, expect_helper in ((["-march=armv8.2-a", "-mno-outline-atomics"], True, False),
                                                  (["-march=armv8-a", "-moutline-atomics"], False, True),
                                                  (["-march=armv8-a", "-mno-outline-atomics"], False, False)):
            out = os.path.join(d, "t.out")
            subprocess.run([clangs[0], "--target=aarch64-linux-android29", "-O2", "-fno-exceptions", "-static-libstdc++", "-fuse-ld=lld"]
                           + flags + [src, "-o", out], check=True, capture_output=True)
            count, _, helpers = beyond_v8_0(out, objdump)
            lse = count.get("LSE atomics", 0)
            ok = bool(lse) == expect_lse and bool(helpers) == expect_helper
            print(("ok   " if ok else "FAIL ") + "%s: LSE %d, helper instructions %d" % (" ".join(flags), lse, helpers))
            fails += not ok
    return fails


def default_targets():
    out = sa_paths.PATHS["android"]
    return [p for p in (os.path.join(out, "jniLibs"), os.path.join(out, "out")) if os.path.isdir(p)]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if "--self-test" in sys.argv:
        sys.exit(int(bool(check_classifier())))
    args = args or default_targets()
    if not args:
        raise SystemExit("android_arch_check: nothing to check (build/android is empty): give files or folders")
    sys.exit(report(args, "--counts" in sys.argv))


if __name__ == "__main__":
    main()
