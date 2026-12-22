#!/usr/bin/env python3
"""Tries the AppImage in bare containers of its processor, x86-64 or ARM64 (Docker, --rm, no privileges, no compiler or Python inside).

    python3 tools/appimage_check.py IMAGE.AppImage [--distro arch|debian] [--steps tools,deps,...] [--work DIR]

IMAGE is unpacked inside the container with `--appimage-extract` (no FUSE needed) and tools/appimage/container_checks.sh
runs the STEPS on it (see its header). --work: a scratch folder mounted as /work (the data home lives there); default a
temporary one, removed afterwards. Only that folder and the image (read-only) are mounted; the disc image and generated game
code are never involved. Stops at the first failing step. docs/LINUX.md "AppImage" says what was proven this way.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

import package_appimage

HERE = os.path.dirname(os.path.abspath(__file__))
IMAGES = {"arch": "archlinux:latest", "debian": "debian:12"}  # SteamOS' stand-in, and a plain Debian 12
DEFAULT_STEPS = "tools,deps,polluted,launcher,loads,build,shaders,sdl,move"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image")
    ap.add_argument("--distro", choices=sorted(IMAGES), help="default: arch, for an ARM64 image debian (Arch has no ARM64 image)")
    ap.add_argument("--steps", default=DEFAULT_STEPS)
    ap.add_argument("--work")
    ap.add_argument("--iso", help="a disc image, mounted read-only at /iso/sa.iso (the `game` step builds from it)")
    ap.add_argument("--saves", help="a folder with the private test saves, mounted read-only at /saves (the `run` step)")
    ap.add_argument("--cpus", default="", help="docker --cpus for the container")
    a = ap.parse_args()
    if not shutil.which("docker"):
        sys.exit("appimage_check: Docker is needed")
    work = os.path.abspath(a.work) if a.work else tempfile.mkdtemp(prefix="sa-appimage-check-")
    os.makedirs(os.path.join(work, "x", "squashfs-root"), exist_ok=True)  # mounted read-only at /app and /app2; filled below
    image = os.path.abspath(a.image)
    with open(image, "rb") as f:
        arch = {0x3E: "x86_64", 0xB7: "aarch64"}[f.read(20)[18]]  # the ELF header's machine
    distro = a.distro or ("debian" if arch == "aarch64" else "arch")
    steps = a.steps.replace(",", " ")
    # Docker Desktop's x86-64 emulation (Rosetta) refuses the AppImage magic ("AI\2") in bytes 8-10 of the ELF header, which a
    # Linux kernel ignores; a copy with those bytes zeroed is only used here to unpack (the contents are the same)
    script = ("set -e; mkdir -p /work/x && cd /work/x && if [ ! -e /work/x/squashfs-root/AppRun ]; then cp /img/app.AppImage /work/unpack.bin && "
              "chmod +x /work/unpack.bin && printf '\\000\\000\\000' | dd of=/work/unpack.bin bs=1 seek=8 conv=notrunc 2>/dev/null && "
              "/work/unpack.bin --appimage-extract >/dev/null && rm /work/unpack.bin; fi; "
              "sh /checks/container_checks.sh /app %s" % steps)
    cmd = ["docker", "run", "--rm", "--platform", "linux/" + package_appimage.ARCHES[arch]["deb"], "-v", image + ":/img/app.AppImage:ro",
           "-v", os.path.join(HERE, "appimage") + ":/checks:ro", "-v", work + ":/work",
           "-v", os.path.join(work, "x", "squashfs-root") + ":/app:ro", "-v", os.path.join(work, "x", "squashfs-root") + ":/app2:ro", IMAGES[distro], "sh", "-c", script]
    if a.iso:
        cmd[3:3] = ["-v", os.path.abspath(a.iso) + ":/iso/sa.iso:ro"]
    if a.saves:
        cmd[3:3] = ["-v", os.path.abspath(a.saves) + ":/saves:ro"]
    if a.cpus:
        cmd[3:3] = ["--cpus", a.cpus]
    print("+ " + " ".join(cmd), flush=True)
    code = subprocess.call(cmd)
    if not a.work:
        shutil.rmtree(work, ignore_errors=True)
    sys.exit(code)


if __name__ == "__main__":
    main()
