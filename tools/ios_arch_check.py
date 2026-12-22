#!/usr/bin/env python3
"""Does the iOS app or a game pack run on the oldest chip iOS / iPadOS 16 runs on (A9, ARMv8.0)?

    python3 tools/ios_arch_check.py FILE ...    programs, .dylib files, .iospack, .ipa, .app folders; exit code 1 when one does not

It counts the instructions an ARMv8.0 CPU does not have, with the classifier of tools/android_arch_check.py. The baseline is set in
ps2xRuntime/cmake/ReleaseMode.cmake (the app) and tools/ios_pack.py (a pack). tools/ios.py runs it before it writes a shell."""
import os
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import android_arch_check as arch  # noqa: E402
import ios_ipa  # noqa: E402


def objdump():
    try:
        return subprocess.run(["xcrun", "--find", "llvm-objdump"], capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return arch.objdump_path()


def compiled_files(path):
    """(name, bytes) of every arm64 program or library in a file, a folder or an archive."""
    if os.path.isdir(path) or zipfile.is_zipfile(path):
        for name, data in ios_ipa.app_files(path):
            if data[:8] == ios_ipa.MACHO_ARM64:
                yield "%s!%s" % (os.path.basename(path.rstrip("/")), name), data
        return
    with open(path, "rb") as f:
        yield os.path.basename(path), f.read()


def report(paths):
    bad, tool = 0, objdump()
    with tempfile.TemporaryDirectory(prefix="ios_arch_") as d:
        copy = os.path.join(d, "program")
        for path in paths:
            for name, data in compiled_files(path):
                with open(copy, "wb") as f:
                    f.write(data)
                count, where, _ = arch.beyond_v8_0(copy, tool)
                hard = [k for k in count if k not in (arch.OPTIONAL_NAME, arch.DISPATCHED_NAME)]
                bad += bool(hard)
                print("%-5s %s: %s" % ("FAIL" if hard else "ok", name, ", ".join(
                    "%s %d (%s)" % (k, v, ", ".join(s[:60] for s in where[k])) for k, v in sorted(count.items())) or "clean"))
    return int(bool(bad))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(report(sys.argv[1:]))
