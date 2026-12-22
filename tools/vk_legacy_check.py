#!/usr/bin/env python3
"""The Vulkan 1.1 path (tests/vk_legacy/check.cpp, src/rhi/vulkan/legacy_vk.h): the same draws through it and through the
default path give the same pixels, offscreen and on a headless surface where the driver has one. Needs a configured build
(python3 tools/build.py) and a Vulkan device; no window, no game, no disc. The validation layer's errors fail the check
when it is installed.

    python3 tools/vk_legacy_check.py

Exits 0 when every check passed, 77 without a Vulkan build or device, else 1."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402


def run(exe, legacy, window):
    """(exit code, the run's output)"""
    home = tempfile.mkdtemp(prefix="vk_legacy_")
    env = dict(os.environ, SA_HOME=home)
    env.pop("SA_VK_LEGACY", None)
    if legacy:
        env["SA_VK_LEGACY"] = "1"
    try:
        p = subprocess.run([exe, *(["window"] if window else [])], env=env, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, errors="replace", timeout=120)
        return p.returncode, p.stdout
    finally:
        shutil.rmtree(home, ignore_errors=True)


def main():
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    if tc.cached_value(tc.BUILD_DIR, "SA_RHI_VULKAN") != "ON":
        print("vk_legacy_check: no Vulkan build in %s (skipped)" % tc.show(tc.BUILD_DIR))
        return 77
    env = tc.build_env()
    cmd = tc.resolve(["cmake", "--build", tc.BUILD_DIR, "--target", "vk_legacy_check"], env)
    if subprocess.run(cmd, env=env).returncode:
        return 1
    exe = os.path.join(tc.BUILD_DIR, "src", "render", "vk_legacy_check" + (".exe" if os.name == "nt" else ""))
    failed = False
    for window in (False, True):
        hashes = []
        for legacy in (False, True):
            name = "%s, %s" % ("headless surface" if window else "offscreen", "1.1 path" if legacy else "default path")
            code, out = run(exe, legacy, window)
            if code == 77:
                print("skip %s: %s" % (name, out.strip().splitlines()[-1] if out.strip() else "no device"))
                if not window:
                    return 77
                break
            hashes.append([line for line in out.splitlines() if line.startswith("hash ")])
            ok = code == 0 and len(hashes[-1]) == 3 and "Validation Error" not in out
            print("%s %s" % ("ok  " if ok else "FAIL", name))
            if not ok:
                print(out)
                failed = True
        if len(hashes) == 2:
            same = bool(hashes[0]) and hashes[0] == hashes[1]
            print("%s same pixels on both paths" % ("ok  " if same else "FAIL"))
            failed = failed or not same
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
