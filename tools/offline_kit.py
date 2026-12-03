#!/usr/bin/env python3
"""The offline kit: every file the build downloads, in one list, to save by hand when a download is blocked.

    python tools/offline_kit.py list    [--platform P] [--json]
    python tools/offline_kit.py status  [--platform P] [--full] [--json]   present / missing / wrong-hash (hash only with --full)
    python tools/offline_kit.py make    DIR [--platform P|all]   (default: this PC's platform) [--group tools|phone|libs|all] [--no-deps]
    python tools/offline_kit.py install DIR                                 put a kit's files where the build looks
    python tools/offline_kit.py gen [--check]                               docs/OFFLINE_SETUP.md + launcher/model/offline_data.h

Why: a company or school network, a proxy or an antivirus can stop the build's downloads (CMake, Ninja, the Windows
compiler, the phone's JDK and SDK tools, the libraries in deps/). On a PC that can download, `make` saves them, SHA-256
checked, into DIR (a download that stopped continues on the next run); copy DIR to the blocked PC (a USB stick) and run
`install` there: each file whose SHA-256 is the pinned one goes into the folder the build looks in, and the next build
does not go online for it. The launcher's Help > Manual setup page lists the same files with the folder to open and a
button for each address (docs/OFFLINE_SETUP.md prints them).

One source of truth: the entries are built from the pins the build itself uses (tools/toolchain.py CMAKE_DOWNLOADS,
NINJA_DOWNLOADS, LLVM_MINGW_DOWNLOADS; tools/toolchain_fetch.py JDK, CMDLINE_TOOLS, GLSLANG, MINGIT; tools/deps.py for
deps/), never copied by hand. `gen` writes the two generated files from them; `gen --check` is the sync check (CI).
Standard library only. The NDK and Android CMake are not in the kit: Google's sdkmanager downloads them and checks
them itself.

The design (a manifest of the downloads, a kit made and installed from it, a Manual setup page) comes from the SA fork of
this launcher (GPL-3.0, gothamor's launcher lineage); this is its Stories version, with the hash checks in Python.
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import deps as deps_tool  # noqa: E402
import preflight  # noqa: E402
import toolchain as tc  # noqa: E402
import toolchain_fetch as tf  # noqa: E402

ROOT = tc.ROOT
DOC = os.path.join(ROOT, "docs", "OFFLINE_SETUP.md")
HEADER = os.path.join(ROOT, "launcher", "model", "offline_data.h")
PLATFORMS = ("windows", "macos", "linux-x86_64", "linux-aarch64")
GROUPS = ("tools", "phone", "libs")
GROUP_TITLES = {"tools": "Build tools", "libs": "Libraries the build compiles (deps/)",
                "phone": "Android build tools (only to build the phone's game library)"}
# android host key (toolchain_fetch.host_key) -> the platform names used here
HOST_PLATFORM = {"windows-x64": "windows", "mac-arm64": "macos", "mac-x64": "macos", "linux-x64": "linux-x86_64",
                 "linux-arm64": "linux-aarch64"}
DEPS_PLATFORMS = {"windows": ("windows",), "macos": ("macos",), "linux": ("linux-x86_64", "linux-aarch64")}
FOLDERS = {"tools": "<build>/build-tools", "downloads": "<home>/.vcs-toolchain/downloads", "deps": "<source>/deps"}


def this_platform():
    """This machine's platform name (the key of CMAKE_DOWNLOADS / NINJA_DOWNLOADS; None when there is no build for it)."""
    return tc.download_platform()


def folder_for(token):
    """The real folder of a kind: tools (the build tools), downloads (the phone toolchain's), deps."""
    if token == "tools":
        return tc.TOOLS_DIR
    if token == "downloads":
        return os.path.join(preflight.toolchain_dir(preflight.Host()), "downloads")
    return tc.DEPS_DIR


# ---------------------------------------------------------------------------------------------------- the entries
def _entry(id_, group, title, why, url, sha256, size, platforms, folder, marker, kind="archive", filename=None, command="", sha1=""):
    """sha1: only for Google's SDK archives, which Google publishes with a SHA-1 and no SHA-256 (sha256 is then "")."""
    return {"id": id_, "group": group, "title": title, "why": why, "url": url, "filename": filename or url.rsplit("/", 1)[-1],
            "sha256": sha256, "sha1": sha1, "size": size, "platforms": list(platforms), "folder": folder, "marker": marker,
            "kind": kind, "command": command}


def expected(e):
    """The hash an entry's file must have: its SHA-256, else the SHA-1 Google publishes for it."""
    return e["sha256"] or e["sha1"]


def entries():
    """Every entry, from the pins the build uses. kind "archive": one file, SHA-256 pinned, saved in `folder`; marker is what
    the build leaves once it has unpacked it (relative to the folder), so a file that was used and removed still counts
    as there. kind "deps": the libraries (a folder made by tools/deps.py fetch, no single file)."""
    out = []
    for title, table, why in (
            ("CMake", tc.CMAKE_DOWNLOADS, "Configures the build. Only needed when the PC has no CMake 3.21 or newer."),
            ("Ninja", tc.NINJA_DOWNLOADS, "Runs the build. Only needed when the PC has no Ninja 1.10 or newer.")):
        for key, (url, sha, folder) in table.items():
            out.append(_entry("%s-%s" % (title.lower(), key), "tools", "%s (%s)" % (title, key),
                              why, url, sha, 0, [key], "tools", folder))
    for key, (url, sha, folder) in tc.LLVM_MINGW_DOWNLOADS.items():
        out.append(_entry("llvm-mingw", "tools", "llvm-mingw (the Windows compiler)",
                          "The compiler the Windows build uses (clang, lld and the Windows headers): no Visual Studio needed.",
                          url, sha, 0, [key], "tools", folder))
    # the phone's tools: toolchain_fetch's pins, identical files shared by the platforms that use them
    phone = (("jdk", "JDK 17 (Eclipse Temurin)", "sdkmanager and Gradle run on it.", tf.JDK),
             ("cmdline-tools", "Android SDK command-line tools", "Google's sdkmanager, which installs the NDK and CMake.",
              tf.CMDLINE_TOOLS),
             ("glslang", "glslangValidator (glslang)", "Compiles the Vulkan shaders.", tf.GLSLANG),
             ("mingit", "git (MinGit)", "Fetches SDL3 and the other libraries, on a Windows PC without git.", tf.MINGIT))
    # what the setup leaves (beside the downloads folder) once it has unpacked a download and removed the archive
    markers = {"jdk": "../jdk-17", "cmdline-tools": "../android-sdk/cmdline-tools/latest", "glslang": "../glslang/bin",
               "mingit": "../mingit/cmd"}
    for name, title, why, table in phone:
        merged = {}
        distinct_mac = len({u for k, (u, _s, _z) in table.items() if k.startswith("mac-")}) > 1
        for hostkey, (url, sha, size) in table.items():
            e = merged.setdefault(url, _entry("%s-%s" % (name, hostkey), "phone", title, why, url, sha, size, [], "downloads", markers[name]))
            if HOST_PLATFORM[hostkey] not in e["platforms"]:
                e["platforms"].append(HOST_PLATFORM[hostkey])
            if distinct_mac and hostkey.startswith("mac-"):
                e["title"] = title + (" (Apple silicon)" if hostkey == "mac-arm64" else " (Intel)")
        for e in merged.values():
            if e["platforms"] == ["macos"] and not distinct_mac:
                e["id"] = name + "-macos"  # one universal file for both Mac kinds
        out.extend(merged.values())
    # the SDK's own archives (what sdkmanager would download): Google lists a SHA-1 for them and no SHA-256, so the kit checks
    # that one; tools/toolchain_fetch.py unpacks a hand-saved copy instead of calling sdkmanager
    sdk_platforms = {"windows": "windows", "macosx": "macos", "linux": "linux-x86_64"}
    sdk_why = {"ndk;" + tf.NDK_VERSION: ("Android NDK r28c (%s)" % tf.NDK_VERSION, "The compiler for the phone: builds the app and your game library.",
                                         "../android-sdk/ndk/" + tf.NDK_VERSION),
               "cmake;" + tf.CMAKE_VERSION: ("Android SDK CMake %s (with Ninja)" % tf.CMAKE_VERSION, "Runs the phone build.",
                                             "../android-sdk/cmake/%s/bin" % tf.CMAKE_VERSION),
               "platform-tools": ("Android platform-tools (adb)", "adb installs the app on your phone and copies the game library to it.",
                                  "../android-sdk/platform-tools")}
    for package, (title, why, marker) in sdk_why.items():
        for host, plat in sdk_platforms.items():
            name, size = tf.SDK_ARCHIVES[package][host]
            out.append(_entry("sdk-%s-%s" % (package.split(";")[0], plat), "phone", title, why, tf.REPOSITORY + name, "", size, [plat],
                              "downloads", marker, sha1=tf.SDK_SHA1[package][host]))
    url, sha, size = tf.SDL_SOURCE
    out.append(_entry("sdl-source", "phone", "SDL3 source (%s)" % tf.SDL_TAG,
                      "The app's Java side and the C side are this one SDL version: the build unpacks it instead of `git clone`.",
                      url, sha, size, list(HOST_PLATFORM.values())[:1] + ["macos", "linux-x86_64", "linux-aarch64"], "downloads", ""))
    for plat, platforms in DEPS_PLATFORMS.items():
        libs, ffmpeg = deps_tool.declared(plat)
        names = ", ".join(d["name"] for d in libs) + (", FFmpeg" if ffmpeg else "")
        out.append(_entry("deps-" + plat, "libs", "Libraries (%s)" % plat,
                          "The source of the libraries the build compiles (%s). Without this folder the build downloads them with "
                          "git, which a blocked network stops." % names,
                          "", "", 0, platforms, "deps", "manifest.json", kind="deps", filename="deps/",
                          command="python tools/offline_kit.py make KIT --group libs --platform " + plat))
    return out


def for_platform(items, platform):
    return [e for e in items if platform is None or platform == "all" or platform in e["platforms"]]


# ---------------------------------------------------------------------------------------------------- status
def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def state_of(e, full=False, folders=None):
    """"present" (the file is there, hash right when `full`), "unpacked" (used already: the marker is there),
    "wrong-hash" (a file of that name with another hash: only with `full`), or "missing"."""
    folder = (folders or {}).get(e["folder"]) or folder_for(e["folder"])
    if e["kind"] == "deps":
        return "present" if os.path.isfile(os.path.join(folder, "manifest.json")) else "missing"
    path = os.path.join(folder, e["filename"])
    if os.path.isfile(path):
        if full and tf.hash_file(path, expected(e)) != expected(e):
            return "wrong-hash"
        return "present"
    if e["marker"] and os.path.exists(os.path.join(folder, e["marker"])):
        return "unpacked"
    return "missing"


def cmd_list(a):
    items = for_platform(entries(), a.platform or this_platform())
    if a.json:
        print(json.dumps(items, indent=1))
        return 0
    for e in items:
        print("%-28s %-6s %s" % (e["id"], e["group"], e["url"] or e["command"]))
        print("%-28s        %s  (%s)" % ("", e["filename"], e["sha256"] or ("SHA-1 " + e["sha1"] if e["sha1"] else "no hash")))
    return 0


def cmd_status(a, folders=None):
    items = for_platform(entries(), a.platform or this_platform())
    rows = [{"id": e["id"], "group": e["group"], "file": e["filename"], "state": state_of(e, a.full, folders)} for e in items]
    if a.json:
        print(json.dumps(rows, indent=1))
    else:
        for r in rows:
            print("%-28s %-10s %s" % (r["id"], r["state"], r["file"]))
        if not a.full:
            print("(file names only; add --full to check each file's SHA-256)")
    return 0


# ---------------------------------------------------------------------------------------------------- make
def _fetch_file(e, dest, out=print, opener=None):
    """One archive into `dest` (SHA-256 checked, resumed from dest.part); returns the path."""
    kwargs = {"opener": opener} if opener else {}
    try:
        return tf.download(e["url"], expected(e), dest, out=out, **kwargs)
    except tf.FetchError as err:
        raise SystemExit("[offline] %s: %s" % (e["id"], err))


def make(out_dir, platform="all", group="all", no_deps=False, out=print, opener=None, items=None):
    """Saves the entries' files into out_dir and writes out_dir/KIT.json. Returns the list written. A file already there
    with the right hash is not downloaded again."""
    items = for_platform(items if items is not None else entries(), platform)
    items = [e for e in items if group in ("all", e["group"])]
    os.makedirs(out_dir, exist_ok=True)
    done, seen = [], set()
    for e in items:
        if e["kind"] == "deps":
            if no_deps:
                continue
            target = os.path.join(out_dir, e["id"])  # deps-windows/ ... : made by tools/deps.py fetch
            plat = e["id"].split("-", 1)[1]
            out("[offline] %s: tools/deps.py fetch (needs git)" % e["id"])
            deps_tool.fetch(target, plat)
            done.append({"id": e["id"], "kind": "deps", "path": e["id"]})
            continue
        key = (e["filename"], expected(e))
        if key in seen:
            continue
        seen.add(key)
        _fetch_file(e, os.path.join(out_dir, e["filename"]), out, opener)
        done.append({"id": e["id"], "kind": "archive", "path": e["filename"], "sha256": e["sha256"], "sha1": e["sha1"], "folder": e["folder"]})
    with open(os.path.join(out_dir, "KIT.json"), "w", encoding="utf-8") as f:
        json.dump({"made": time.strftime("%Y-%m-%d"), "platform": platform, "group": group, "files": done}, f, indent=1)
    out("[offline] %d item(s) in %s (KIT.json written)" % (len(done), out_dir))
    return done


def _copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst + ".part")
    os.replace(dst + ".part", dst)


def install(kit_dir, out=print, folders=None, items=None):
    """Copies a kit's files whose SHA-256 is the pinned one into the folders the build looks in. A file with another
    hash is skipped and said so. Returns (installed ids, skipped ids)."""
    items = items if items is not None else entries()
    by_name = {}
    for e in items:
        if e["kind"] == "archive":
            by_name.setdefault(e["filename"], e)
    installed, skipped = [], []
    for name in sorted(os.listdir(kit_dir)):
        path = os.path.join(kit_dir, name)
        e = by_name.get(name)
        if os.path.isfile(path) and e:
            if tf.hash_file(path, expected(e)) != expected(e):
                out("[offline] %s: its hash is not the pinned one: skipped (download it again)" % name)
                skipped.append(e["id"])
                continue
            dest = os.path.join((folders or {}).get(e["folder"]) or folder_for(e["folder"]), name)
            if os.path.isfile(dest) and tf.hash_file(dest, expected(e)) == expected(e):
                out("[offline] %s: already there" % name)
            else:
                _copy(path, dest)
                out("[offline] %s -> %s" % (name, dest))
            installed.append(e["id"])
        elif os.path.isdir(path) and name.startswith("deps-"):
            plat = name.split("-", 1)[1]
            if plat != deps_tool.this_platform():
                continue
            problems = deps_tool.check(path, plat)
            if problems:
                out("[offline] %s: incomplete (%s): skipped" % (name, "; ".join(problems)))
                skipped.append(name)
                continue
            dest = (folders or {}).get("deps") or folder_for("deps")
            shutil.copytree(path, dest, dirs_exist_ok=True)
            out("[offline] %s -> %s" % (name, dest))
            installed.append(name)
    if not installed and not skipped:
        out("[offline] nothing in %s matches a file the build downloads (made with `offline_kit.py make`?)" % kit_dir)
    return installed, skipped


# ---------------------------------------------------------------------------------------------------- gen
def size_text(e):
    if not e["size"]:
        return "not listed"
    mb = e["size"] / 1e6
    return "%.1f MB" % mb if mb < 10 else "%d MB" % round(mb)


def doc_text(items):
    L, w = [], None
    w = L.append
    w("# Manual setup (when downloads are blocked)")
    w("")
    w("<!-- Generated by tools/offline_kit.py gen from the pins in tools/toolchain.py, toolchain_fetch.py and deps.py. Do not edit by hand. -->")
    w("<!-- The design comes from the SA fork of this launcher (GPL-3.0, gothamor's launcher lineage). -->")
    w("")
    w("If your antivirus, your company or school network, or a proxy blocks the build's downloads (a certificate error, "
      "\"SSL\", \"could not resolve host\", a download that never ends), save the files below by hand. The next build finds "
      "them and does not go online for them. Nothing here is needed when the downloads work, and each file is needed only "
      "on the system named for it.")
    w("")
    w("Two ways:")
    w("")
    w("- **A kit** (all files at once). On a PC that can download: `python tools/offline_kit.py make KIT_FOLDER` (add `--platform "
      "windows` for another PC's files, `--group tools` to leave out the phone's tools and the libraries). Copy the folder to the "
      "blocked PC and run `python tools/offline_kit.py install KIT_FOLDER`. `python tools/offline_kit.py status --full` then shows "
      "what is there, with each file's SHA-256 checked.")
    w("- **By hand.** The launcher's **Help > Manual setup** page lists the files for your system with a button to copy each "
      "address and one to open the folder. Download each in a browser and put it in the folder below.")
    w("")
    w("A file whose SHA-256 is not the pinned one is never used (a blocked download often arrives cut short or replaced by a web "
      "page): the build says so and downloads it. Check one yourself: `certutil -hashfile FILE SHA256` (Windows), "
      "`shasum -a 256 FILE` (macOS), `sha256sum FILE` (Linux).")
    w("")
    w("## The folders")
    w("")
    w("| Name below | Windows | macOS | Linux |")
    w("| --- | --- | --- | --- |")
    w("| `<source>` | the folder with `tools` and `src` (a zip's folder, or the clone) | same | same |")
    w("| `<build>` | `<source>\\build` (or the folder chosen in Settings) | `<source>/build` | `<source>/build` |")
    w("| `<build>/build-tools` | `<build>\\build-tools` | `<build>/build-tools` | `<build>/build-tools` |")
    w("| `<home>/.vcs-toolchain/downloads` | `%USERPROFILE%\\.vcs-toolchain\\downloads` | `~/.vcs-toolchain/downloads` | `~/.vcs-toolchain/downloads` |")
    w("| `<source>/deps` | `<source>\\deps` | `<source>/deps` | `<source>/deps` |")
    w("")
    w("Make a folder that does not exist yet. `VCS_ANDROID_TOOLCHAIN` moves the `.vcs-toolchain` folder, "
      "`VCS_BUILD_DIR` the build folder.")
    w("")
    for g in GROUPS:
        group = [e for e in items if e["group"] == g]
        if not group:
            continue
        w("## " + GROUP_TITLES[g])
        w("")
        for e in group:
            w("### %s" % e["title"])
            w("")
            w(e["why"])
            w("")
            w("- **id**: `%s`   **for**: %s" % (e["id"], ", ".join(e["platforms"])))
            if e["kind"] == "deps":
                w("- **make it** on a PC that can download: `python tools/deps.py fetch DIR --platform %s` (needs git), or %s"
                  % (e["id"].split("-", 1)[1], "`" + e["command"] + "`"))
                w("- **put it in**: `%s` (the folder's contents, with `manifest.json`)" % FOLDERS["deps"])
                w("- **then**: nothing; the build uses `deps/` instead of downloading")
                w("- **done when**: `%s/manifest.json` exists" % FOLDERS["deps"])
            else:
                w("- **download**: <%s>" % e["url"])
                w("- **saved as**: `%s`   **size**: %s" % (e["filename"], size_text(e)))
                if e["sha256"]:
                    w("- **SHA-256**: `%s`" % e["sha256"])
                else:
                    w("- **SHA-1**: `%s` (Google publishes no SHA-256 for its SDK archives; `shasum FILE` / `sha1sum FILE` / "
                      "`certutil -hashfile FILE SHA1`)" % e["sha1"])
                w("- **put it in**: `%s` (the file as it is, not unpacked)" % FOLDERS[e["folder"]])
                if e["folder"] == "tools":
                    w("- **then**: nothing; the build unpacks it (to `%s`) and removes the archive" % e["marker"])
                else:
                    w("- **then**: nothing; `python tools/android.py setup` finds it and unpacks it, without downloading")
                w("- **done when**: the file is there, or `%s` exists" % e["marker"] if e["marker"] else "- **done when**: the file is there")
            w("")
    w("## What the build does with these files")
    w("")
    w("- Build tools (`<build>/build-tools`): `tools/toolchain.py` uses an archive that is already there when its SHA-256 is the pinned one, "
      "and unpacks it. Without such a file it downloads.")
    w("- The phone's tools (`~/.vcs-toolchain/downloads`): `tools/toolchain_fetch.py` uses a file there with the pinned SHA-256 instead of downloading.")
    w("- Libraries (`<source>/deps`): a `deps/` folder with `manifest.json` replaces every library download (`tools/deps.py`).")
    w("- The Android NDK, CMake and platform-tools (adb): `python tools/android.py setup` unpacks a hand-saved archive (its SHA-1 checked) "
      "instead of calling Google's `sdkmanager`. The Android SDK licences still have to be accepted by you (`--accept-licences`).")
    w("- SDL3's source: `tools/android.py` unpacks the saved release (SHA-256 checked) instead of `git clone`.")
    w("")
    return "\n".join(L)


def c_string(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def header_text(items):
    L = ["// GENERATED by tools/offline_kit.py gen from the pins in tools/toolchain.py, toolchain_fetch.py and deps.py: do not edit by hand.",
         "// The downloads an antivirus or proxy can block, for the Manual setup page (screens/offline_page.cpp, model/offline.h).",
         "// The design comes from the SA fork of this launcher (GPL-3.0, gothamor's launcher lineage).",
         "#pragma once", "", "namespace launcher::offline", "{",
         "    struct EntryData", "    {",
         "        const char *id, *group, *title, *why, *url, *filename, *sha256;",
         "        long long size;",
         "        const char *folder, *marker, *kind, *platforms, *command; // folder: tools, downloads or deps; platforms: words separated by spaces",
         "        const char *sha1; // Google's SDK archives only (sha256 is then empty): check this one",
         "    };", "", "    inline constexpr EntryData kEntries[] = {"]
    for e in items:
        L.append("        {%s, %s, %s, %s, %s, %s, %s, %dLL, %s, %s, %s, %s, %s, %s}," % (
            c_string(e["id"]), c_string(e["group"]), c_string(e["title"]), c_string(e["why"]), c_string(e["url"]),
            c_string(e["filename"]), c_string(e["sha256"]), e["size"], c_string(e["folder"]), c_string(e["marker"]),
            c_string(e["kind"]), c_string(" ".join(e["platforms"])), c_string(e["command"]), c_string(e["sha1"])))
    L += ["    };", "    inline constexpr int kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);", "}", ""]
    return "\n".join(L)


def read(path):
    try:
        with open(path, encoding="utf-8", newline="") as f:
            return f.read()
    except OSError:
        return None


def cmd_gen(a):
    items = entries()
    want = {DOC: doc_text(items), HEADER: header_text(items)}
    if a.check:
        stale = [os.path.relpath(p, ROOT) for p, t in want.items() if read(p) != t]
        for p in stale:
            print("[offline] %s is out of date: run python tools/offline_kit.py gen" % p)
        if not stale:
            print("[offline] docs/OFFLINE_SETUP.md and launcher/model/offline_data.h agree with the pins (%d entries)" % len(items))
        return 1 if stale else 0
    for p, t in want.items():
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(t)
        print("[offline] wrote " + os.path.relpath(p, ROOT))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list")
    p.add_argument("--platform", choices=PLATFORMS + ("all",))
    p.add_argument("--json", action="store_true")
    p = sub.add_parser("status")
    p.add_argument("--platform", choices=PLATFORMS + ("all",))
    p.add_argument("--full", action="store_true")
    p.add_argument("--json", action="store_true")
    p = sub.add_parser("make")
    p.add_argument("dir")
    p.add_argument("--platform", choices=PLATFORMS + ("all",), default=None)
    p.add_argument("--group", choices=GROUPS + ("all",), default="all")
    p.add_argument("--no-deps", action="store_true")
    p = sub.add_parser("install")
    p.add_argument("dir")
    p = sub.add_parser("gen")
    p.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    if a.cmd == "list":
        return cmd_list(a)
    if a.cmd == "status":
        return cmd_status(a)
    if a.cmd == "make":
        make(a.dir, a.platform or this_platform() or "all", a.group, a.no_deps)
        return 0
    if a.cmd == "install":
        installed, skipped = install(a.dir)
        return 1 if skipped and not installed else 0
    return cmd_gen(a)


if __name__ == "__main__":
    sys.exit(main())
