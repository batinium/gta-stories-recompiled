#!/usr/bin/env python3
"""[android] Every version the Android build depends on, in one place (docs/ANDROID.md "Build the app from the launcher").

tools/android.py, preflight.py, toolchain_fetch.py, phone.py and android_doctor.py read this file; nothing else repeats a
number. tools/android_tools_check.py compares it with android/app/build.gradle, android/build.gradle and the Gradle
wrapper, so a change in one place without the other fails the check. The pins that are downloads (JDK, command-line
tools, glslang, platform-tools, SDL, with their hashes) are in tools/toolchain_fetch.py; the libraries the CMake build
fetches are pinned in the CMakeLists.txt files and tools/deps.py.

    python3 tools/android_pins.py        the pins as JSON (the launcher may read this)

Adapted from gta-sa-ps2-recomp's tools/android_pins.py (GPL-3.0, same author).
"""
import json

NDK_VERSION = "28.2.13676358"
CMAKE_VERSION = "3.31.5"
COMPILE_SDK = 35       # android/app/build.gradle compileSdk
TARGET_SDK = 35
MIN_SDK = 33           # android/app/build.gradle minSdk: Vulkan 1.3 ships with Android 13
BUILD_TOOLS = "36.0.0"  # android/app/build.gradle buildToolsVersion (the AGP 8.13 default, pinned so Gradle fetches no other)
GRADLE_VERSION = "8.14.3"
AGP_VERSION = "8.13.2"
JDK_MAJOR = 17

# sdkmanager package ids the APK build needs, with approximate download sizes (MB, said before anything is installed)
SDK_PACKAGES = [
    ("platform-tools", 17),
    ("platforms;android-%d" % COMPILE_SDK, 65),
    ("build-tools;%s" % BUILD_TOOLS, 80),
    ("ndk;%s" % NDK_VERSION, 950),
    ("cmake;%s" % CMAKE_VERSION, 43),
]
CMDLINE_TOOLS_MB, JDK_MB = 156, 190
# The Google licence each package is under (its package.xml `<uses-license ref=...>`). Only these are ever asked for and
# accepted: the SDK knows others (system images, Google TV, ...) that none of our packages needs.
SDK_LICENCES = {package: "android-sdk-license" for package, _ in SDK_PACKAGES}


def as_json():
    return {"min_sdk": MIN_SDK, "compile_sdk": COMPILE_SDK, "target_sdk": TARGET_SDK, "build_tools": BUILD_TOOLS,
            "ndk": NDK_VERSION, "cmake": CMAKE_VERSION, "gradle": GRADLE_VERSION, "agp": AGP_VERSION,
            "jdk_major": JDK_MAJOR, "sdk_packages": [p for p, _ in SDK_PACKAGES],
            "sdk_licences": sorted(set(SDK_LICENCES.values()))}


if __name__ == "__main__":
    print(json.dumps(as_json(), indent=1))
