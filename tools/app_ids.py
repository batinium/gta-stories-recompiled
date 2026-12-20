"""[android] The app's identity, in one place for the tools: the Android application id, the file names of what the build
makes, and the check that these agree with android/app/build.gradle and the manifest.

The application id (what `adb install` and `pm` call the app) is `com.batinium.gtastories` (android/app/build.gradle
`applicationId`). The Java package of the sources is a different thing, `io.github.batinium.vcsrecomp` (the `namespace`,
the activities' package): tools/android.py used the application id already, so nothing changed; tools/android_tools_check.py
reads both files and fails if they drift from this table. An LCS personal build adds ".lcs" to the application id; a
side-by-side test build adds VCS_APP_ID_SUFFIX (build.gradle).

Adapted from gta-sa-ps2-recomp's tools/app_ids.py (GPL-3.0, same author).
"""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

ANDROID_APP_ID = "com.batinium.gtastories"
JAVA_PACKAGE = "io.github.batinium.vcsrecomp"
LAUNCHER_ACTIVITY = "LauncherActivity"
APP_NAME = "GTA Stories Recompiled"
APK_NAME = "GTAStoriesRecompiled"  # + "-<version>[-debugsigned].apk"
PACK_FILE = "libvcs_game.so.gz"    # the player's game library (tools/android_pack.py)


def apk_file(version, signed):
    """The shareable-looking file name: GTAStoriesRecompiled-0.3.3-1.apk, or ...-debugsigned.apk when the debug key signed it."""
    return "%s-%s%s.apk" % (APK_NAME, version, "" if signed == "own" else "-debugsigned")


def read_gradle():
    """{application_id, namespace, min_sdk, ...} read from android/app/build.gradle (None for what is not found)."""
    with open(os.path.join(ROOT, "android", "app", "build.gradle"), encoding="utf-8") as f:
        text = f.read()

    def one(pattern):
        m = re.search(pattern, text)
        return m.group(1) if m else None

    return {"application_id": one(r"applicationId\s*=\s*'([^']+)'"), "namespace": one(r"namespace\s*=\s*'([^']+)'"),
            "min_sdk": one(r"minSdk\s*=\s*(\d+)"), "compile_sdk": one(r"compileSdk\s*=\s*(\d+)"),
            "target_sdk": one(r"targetSdk\s*=\s*(\d+)"), "build_tools": one(r"buildToolsVersion\s*=\s*'([^']+)'"),
            "ndk": one(r"ndkVersion\s*=\s*'([^']+)'")}


def app_version():
    """The app's versionName as build.gradle makes it: X.Y.Z (VERSION), X.Y.Z-N from build 2 on (android/BUILD_NUMBER)."""
    def read(rel):
        with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
            return f.read().strip()
    v, n = read("VERSION"), read("android/BUILD_NUMBER")
    return v if n == "1" else "%s-%s" % (v, n)
