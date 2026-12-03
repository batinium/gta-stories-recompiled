#!/usr/bin/env python3
"""[android] Where the Android build's tools are, and installing the missing ones locally (no administrator rights).

A computer that has a JDK 17+, the Android SDK (NDK, CMake, platform-tools) and glslang is used as it is. One that
doesn't gets them in ONE folder, ~/.vcs-toolchain (VCS_ANDROID_TOOLCHAIN): nothing is installed system-wide, deleting
the folder removes it all. Every download is pinned and checked (tools/toolchain_fetch.py: SHA-256, or the SHA-1 Google
publishes for its SDK archives); a file saved by hand in <toolchain>/downloads with the right hash is used with no network
(docs/MANUAL_INSTALL.md "Phone tools by hand"). This module only finds things and calls toolchain_fetch for the rest.

    python3 tools/android_env.py status            what is found and where (JSON)
    python3 tools/android_env.py install-jdk       Temurin 17 into the toolchain folder
    python3 tools/android_env.py install-sdk-tools the Android command-line tools (sdkmanager)

VCS_ADB replaces adb (tests use a stand-in).

Adapted from gta-sa-ps2-recomp's tools/android_env.py (GPL-3.0, same author).
"""
import json
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import preflight  # noqa: E402
import toolchain_fetch as tf  # noqa: E402
import android_pins as pins  # noqa: E402


class InstallError(Exception):
    """A step failed; the message says what to do."""


def host():
    return preflight.Host()


def exe(name):
    return name + (".exe" if os.name == "nt" else "")


def toolchain_dir():
    return preflight.toolchain_dir(host())


def find_sdk():
    return preflight.find_sdk(host()) or None


def sdkmanager(sdk=None):
    sdk = sdk or find_sdk()
    if sdk:
        path = tf.sdkmanager_path(host(), sdk)
        if os.path.isfile(path):
            return path
    return shutil.which("sdkmanager")


def java():
    """(path, major) of the JDK the build uses, or (None, 0)."""
    h = host()
    found = preflight._find_java(h)
    return (found, h.java_major(found) or 0) if found else (None, 0)


def java_ok():
    path, major = java()
    return bool(path) and major >= pins.JDK_MAJOR


def keytool():
    """keytool next to the JDK's java (it is part of the JDK), else on PATH; None when absent."""
    path, _ = java()
    if path:
        cand = os.path.join(os.path.dirname(path), exe("keytool"))
        if os.path.isfile(cand):
            return cand
    return shutil.which("keytool")


def adb_path():
    """adb: VCS_ADB, an SDK's platform-tools, or PATH."""
    return preflight.find_adb(host())


def apply_env():
    """Point this process (and what it starts, Gradle among it) at the toolchain folder's tools, and at the SDK."""
    tf.apply_env()
    sdk = find_sdk()
    if sdk and not os.environ.get("ANDROID_HOME") and not os.environ.get("ANDROID_SDK_ROOT"):
        os.environ["ANDROID_HOME"] = sdk


def install_jdk():
    """Eclipse Temurin 17 into the toolchain folder (a no-op when a JDK 17+ is found). Returns its java."""
    if java_ok():
        return java()[0]
    h = host()
    item = tf._download_item("jdk", "JDK 17 (Eclipse Temurin 17.0.18)", tf.JDK, h, preflight.toolchain_paths(h)["jdk"],
                             "sdkmanager and Gradle run on it")
    if not item:
        raise InstallError("there is no pinned JDK for this computer: install a JDK 17 from https://adoptium.net/")
    try:
        tf.fetch_download(item, h)
    except tf.FetchError as e:
        raise InstallError(str(e))
    apply_env()
    return java()[0]


def install_sdk_tools():
    """Google's command-line tools (sdkmanager) into the toolchain SDK. Returns the SDK folder."""
    h = host()
    sdk = preflight.toolchain_paths(h)["sdk"]
    if os.path.isfile(tf.sdkmanager_path(h, sdk)):
        return sdk
    item = tf._download_item("cmdline-tools", "Android SDK command-line tools (sdkmanager)", tf.CMDLINE_TOOLS, h,
                             h.join(sdk, "cmdline-tools", "latest"), "installs the NDK and CMake")
    if not item:
        raise InstallError("there is no pinned command-line tools archive for this computer")
    try:
        tf.fetch_download(item, h)
    except tf.FetchError as e:
        raise InstallError(str(e))
    return sdk


def status():
    path, major = java()
    return {"toolchain": toolchain_dir(), "java": path or "", "java_major": major, "sdk": find_sdk() or "",
            "sdkmanager": sdkmanager() or "", "adb": adb_path() or "", "keytool": keytool() or ""}


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    try:
        if cmd == "install-jdk":
            print(install_jdk())
        elif cmd == "install-sdk-tools":
            print(install_sdk_tools())
        else:
            print(json.dumps(status(), indent=2))
    except InstallError as e:
        print("android_env.py: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
