#!/usr/bin/env python3
"""[android] What building the app needs, what is missing and how to fix it: for people (text) and for the launcher (--json).

Run through tools/android.py:

    python3 tools/android.py doctor [--json]          every tool and package with its state, the exact command that fixes each
                                                      missing one, the phones that are connected (read-only adb)
    python3 tools/android.py licences [--json] [--all-licences]
                                                      the Android SDK licences our packages need and that are not accepted yet:
                                                      id, title and full text (--all-licences: every one the SDK knows)
    python3 tools/android.py accept-licences [--all-licences]
                                                      accept them: writes only those licences' hashes into <sdk>/licenses/. Never
                                                      done silently: only this command, or setup --accept-licences, does it, and
                                                      only after the person has read and agreed
    python3 tools/android.py setup [--json] [--progress json] [--accept-licences] [--dry-run]
                                                      fetch everything missing into the toolchain folder (JDK 17, command-line
                                                      tools, NDK, CMake, platform-tools, glslang, git on Windows). Without accepted
                                                      licences it stops with `licences_pending` and installs no SDK package.
                                                      Safe to run again: it only does what is missing.

Progress with --progress json: `@vcs {...}` lines (stage / title, progress / total, result, error), as everywhere in tools/.
Nothing is installed system-wide (tools/android_env.py, tools/toolchain_fetch.py).

Adapted from gta-sa-ps2-recomp's tools/android_doctor.py (GPL-3.0, same author); the downloads are Stories' own
(tools/toolchain_fetch.py: SHA-256, or the SHA-1 Google publishes for its SDK archives), not SA's.
"""
import glob
import hashlib
import html
import json
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import android_env  # noqa: E402
import android_keys  # noqa: E402
import android_pins as pins  # noqa: E402
import mobile_progress  # noqa: E402
import preflight  # noqa: E402
import toolchain_fetch as tf  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = ".exe" if os.name == "nt" else ""
event = mobile_progress.event
SETUP_CMD = "python3 tools/android.py setup"


def sdk_package_present(sdk, package):
    if not sdk:
        return False
    kind, _, ver = package.partition(";")
    if kind == "platform-tools":
        return os.path.isfile(os.path.join(sdk, "platform-tools", "adb" + EXE))
    if kind == "platforms":
        return os.path.isfile(os.path.join(sdk, "platforms", ver, "android.jar"))
    if kind == "build-tools":
        return os.path.isfile(os.path.join(sdk, "build-tools", ver, "aapt2" + EXE))
    if kind == "ndk":
        return os.path.isdir(os.path.join(sdk, "ndk", ver))
    if kind == "cmake":
        return os.path.isfile(os.path.join(sdk, "cmake", ver, "bin", "cmake" + EXE))
    return False


def gradle_state():
    """(ready, detail): the wrapper downloads Gradle itself (distributionUrl), or it is in ~/.gradle already."""
    dists = glob.glob(os.path.join(os.path.expanduser("~"), ".gradle", "wrapper", "dists", "gradle-%s-bin" % pins.GRADLE_VERSION, "*", "gradle-*"))
    if dists:
        return True, "Gradle %s (in ~/.gradle)" % pins.GRADLE_VERSION
    return True, "Gradle %s: the build's wrapper downloads it on the first build (about 130 MB)" % pins.GRADLE_VERSION


def _strip(text):
    """sdkmanager's progress bars use carriage returns: keep only the lines that were finished."""
    return "\n".join(line.split("\r")[-1] for line in text.replace("\r\n", "\n").split("\n"))


def package_xml(sdk, package):
    """The text of an installed package's package.xml (read-only), or None."""
    path = os.path.join(sdk or "", *package.split(";"), "package.xml")
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError:
        return None


def needed_licence_ids(sdk=None):
    """The licence ids our pinned SDK packages are under: from each installed package's package.xml (`<uses-license ref>`),
    and for a package that is not installed yet from the table in android_pins.py."""
    ids = set()
    for package, _ in pins.SDK_PACKAGES:
        xml = package_xml(sdk, package)
        refs = re.findall(r'<uses-license\s+ref="([^"]+)"', xml) if xml else []
        ids.update(refs or [pins.SDK_LICENCES[package]])
    return sorted(ids)


def licence_text_from_packages(sdk, lid):
    """The exact text of a licence as an installed package carries it (the text whose SHA-1 the SDK tools check), or None."""
    for package, _ in pins.SDK_PACKAGES:
        xml = package_xml(sdk, package)
        m = re.search(r'<license\s+id="%s"[^>]*>(.*?)</license>' % re.escape(lid), xml or "", re.S)
        if m:
            return html.unescape(m.group(1)).strip()
    return None


def licence_hash(text):
    return hashlib.sha1(text.strip().encode("utf-8")).hexdigest()


def licence_entry(lid, text):
    text = text.strip()
    return {"id": lid, "title": (text.splitlines() or [""])[0].strip(), "length": len(text), "text": text}


def licences(sdk=None, all_licences=False):
    """{known, accepted, pending: [{id, title, length, text}]}: the licences OUR packages need (android_pins.SDK_LICENCES) that
    are not accepted yet; with all_licences every licence the SDK knows. Asks sdkmanager, answering every question about
    accepting with no, so nothing is accepted. The first question (are there any?) is answered no; only when there are, a
    second run answers yes to "review" and no to each licence, to read the texts."""
    manager = android_env.sdkmanager(sdk)
    if not manager:
        return {"known": False, "accepted": False, "pending": [], "reason": "the SDK command-line tools are not installed yet"}
    sdk = sdk or android_env.find_sdk()
    cmd = [manager, "--sdk_root=" + sdk, "--licenses"]
    out = _strip(subprocess.run(cmd, input="n\n" * 40, capture_output=True, text=True, timeout=240).stdout)
    if "All SDK package licenses accepted" in out:
        return {"known": True, "accepted": True, "pending": []}
    if "not accepted" not in out:
        return {"known": False, "accepted": False, "pending": [], "reason": "sdkmanager could not be asked: " + out.strip()[-200:]}
    out = _strip(subprocess.run(cmd, input="y\n" + "n\n" * 40, capture_output=True, text=True, timeout=240).stdout)
    needed = None if all_licences else set(needed_licence_ids(sdk))
    pending = []
    for m in re.finditer(r"License\s+([\w\-]+):\s*\n-{5,}\s*\n(.*?)\n-{5,}\s*\n+\s*Accept\?", out, re.S):
        if needed is None or m.group(1) in needed:
            pending.append(licence_entry(m.group(1), licence_text_from_packages(sdk, m.group(1)) or m.group(2)))
    return {"known": True, "accepted": not pending, "pending": pending}


def accept_licences(sdk=None, all_licences=False):
    """Writes the SHA-1 of each pending licence's text into <sdk>/licenses/<id> (what `sdkmanager --licenses` does for a
    licence you answer yes to): only the licences our packages need, or with all_licences every one the SDK knows. Others
    are never touched. True when nothing needed is pending afterwards."""
    manager = android_env.sdkmanager(sdk)
    if not manager:
        raise android_env.InstallError("the SDK command-line tools are not installed yet: tools/android.py setup")
    sdk = sdk or android_env.find_sdk()
    todo = licences(sdk, all_licences)
    if not todo["known"]:
        raise android_env.InstallError(todo.get("reason") or "the licences could not be read")
    folder = os.path.join(sdk, "licenses")
    os.makedirs(folder, exist_ok=True)
    for lic in todo["pending"]:
        path = os.path.join(folder, lic["id"])
        digest = licence_hash(lic["text"])
        old = ""
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as f:
                old = f.read()
        if digest not in old.split():
            with open(path, "w", encoding="utf-8") as f:
                f.write((old.rstrip("\n") if old else "") + "\n" + digest)
    return licences(sdk, all_licences)["accepted"]


def public_licences(lic):
    """The licences as the doctor reports them: id, title and length, not the texts (`licences --json` has those)."""
    return dict(lic, pending=[{k: p[k] for k in ("id", "title", "length")} for p in lic["pending"]])


def item(item_id, name, ok, detail, fix=None, mb=0, needs_licence=False, optional=False):
    d = {"id": item_id, "name": name, "ok": bool(ok), "detail": detail,
         "fix": None if ok else {"command": fix or "", "download_mb": mb, "needs_licence": needs_licence}}
    if optional:
        d["optional"] = True
    return d


def report(with_phones=True, check_licences=True, all_licences=False):
    h = preflight.Host()
    sdk = android_env.find_sdk()
    items = []
    java_path, major = android_env.java()
    j_ok = bool(java_path) and major >= pins.JDK_MAJOR
    items.append(item("jdk", "Java %d+ (JDK)" % pins.JDK_MAJOR, j_ok, ("%s (Java %d)" % (java_path, major)) if java_path else "no Java found",
                      SETUP_CMD, pins.JDK_MB))
    has_manager = bool(android_env.sdkmanager(sdk))
    items.append(item("sdk", "Android SDK command-line tools", has_manager,
                      (sdk or "no SDK folder") + ("" if has_manager else ": sdkmanager not found"), SETUP_CMD, pins.CMDLINE_TOOLS_MB))
    for package, mb in pins.SDK_PACKAGES:
        present = sdk_package_present(sdk, package)
        # Gradle installs the platform and the build-tools by itself on the first build (licences accepted)
        optional = package.startswith(("platforms;", "build-tools;"))
        items.append(item("sdk:" + package, package, present, "installed" if present else
                          ("not installed (Gradle installs it by itself on the first build)" if optional else "not installed"),
                          SETUP_CMD, mb, needs_licence=True, optional=optional))
    lic = licences(sdk, all_licences) if (check_licences and has_manager and j_ok) else {"known": False, "accepted": False, "pending": []}
    if check_licences:
        items.append(item("licences", "Android SDK licences", lic["accepted"],
                          "accepted" if lic["accepted"] else ("%d to accept" % len(lic["pending"]) if lic["known"] else
                                                              lic.get("reason") or "not checked: Java or the command-line tools are missing"),
                          "python3 tools/android.py licences  (read them), then python3 tools/android.py accept-licences"))
    g_ok, g_detail = gradle_state()
    items.append(item("gradle", "Gradle %s" % pins.GRADLE_VERSION, g_ok, g_detail, SETUP_CMD, 130))
    glslang = preflight.find_glslang(h, ROOT)
    items.append(item("glslang", "glslangValidator (the Vulkan shaders)", bool(glslang), glslang or "not found", SETUP_CMD, 14))
    git = preflight.find_git(h)
    items.append(item("git", "git", bool(git), git or "not found", SETUP_CMD if h.windows else "install git (xcode-select --install / apt install git)"))
    sh_ok = bool(shutil.which("sh")) and bool(shutil.which("make"))
    items.append(item("sh_make", "POSIX sh and make (FFmpeg for the movies is built from source)", sh_ok,
                      "found" if sh_ok else "sh / make not found: the app builds without movies",
                      "on Windows install Git for Windows; on macOS run: xcode-select --install; on Linux: install build-essential", optional=True))
    key = android_keys.status()
    items.append({"id": "release_key", "name": "Your key (signs the app so it can be updated)", "ok": key["exists"] and key["password_available"],
                  "optional": True, "detail": ("%s, certificate %s" % (key["keystore"], key["fingerprint_sha256"][:23] + "...")) if key["exists"]
                  else "none yet: `python3 tools/android.py keygen --auto` makes one (otherwise the app is signed with this machine's debug key)",
                  "fix": None if key["exists"] and key["password_available"] else {"command": "python3 tools/android.py keygen --auto", "download_mb": 0, "needs_licence": False}})
    adb = android_env.adb_path()
    phones = []
    if with_phones and adb and os.path.isfile(adb):
        import phone
        phones = phone.devices()
    missing = [i["id"] for i in items if not i["ok"] and not i.get("optional")]
    mb = sum(i["fix"]["download_mb"] for i in items if i["fix"] and not i["ok"] and not i.get("optional"))
    needs_lic = any(not i["ok"] and not i.get("optional") and (i["id"] == "licences" or (i["fix"] or {}).get("needs_licence")) for i in items)
    return {"ok": not missing, "min_sdk": pins.MIN_SDK, "target_sdk": pins.TARGET_SDK, "items": items, "missing": missing,
            "download_mb": mb, "licences": public_licences(lic), "phones": phones, "sdk": sdk or "", "os": sys.platform,
            "fix_all": SETUP_CMD + (" --accept-licences" if needs_lic else "")}


def print_report(r):
    for i in r["items"]:
        mark = "ok     " if i["ok"] else ("optional" if i.get("optional") else "MISSING")
        print("%-8s %-52s %s" % (mark, i["name"], i["detail"]))
        if not i["ok"] and i["fix"] and i["fix"]["command"]:
            print("         fix: " + i["fix"]["command"])
    for p in r["phones"]:
        print("phone    %s  %s  Android %s (API %s)  %s" % (p["serial"], p.get("model") or "?", p.get("android") or "?",
                                                           p.get("sdk") or "?", p.get("verdict", {}).get("text", "")))
    if r["ok"]:
        print("Everything the build needs is there.")
    else:
        print("About %d MB to download. One command: %s" % (r["download_mb"], r["fix_all"]))


def setup(accept=False, dry_run=False, all_licences=False):
    """Fetches what `report` finds missing, into the toolchain folder. Returns 0, or an exit code after an `error` event."""
    def fail(code, message, **extra):
        event(error=code, message=message, **extra)
        print("android.py setup: " + message, file=sys.stderr)
        return 1

    before = report(with_phones=False, check_licences=False)
    event(stage="plan", title="Checking what is missing", missing=before["missing"], download_mb=before["download_mb"])
    if dry_run:
        rc = tf.setup(root=ROOT, apk=True, adb=True, dry_run=True, interactive=False)
        event(result="plan", missing=before["missing"], download_mb=before["download_mb"])
        return rc
    try:
        if not android_env.java_ok():
            event(stage="jdk", title="Fetching Java 17")
            android_env.install_jdk()
        sdk_dir = preflight.toolchain_paths(preflight.Host())["sdk"]
        if not android_env.sdkmanager():
            event(stage="sdk_tools", title="Fetching the Android command-line tools")
            sdk_dir = android_env.install_sdk_tools()
        android_env.apply_env()
        sdk = android_env.find_sdk() or sdk_dir
        todo = [p for p in ("ndk;" + pins.NDK_VERSION, "cmake;" + pins.CMAKE_VERSION, "platform-tools") if not sdk_package_present(sdk, p)]
        if todo and not accept:
            lic = licences(sdk, all_licences)
            if lic["known"] and not lic["accepted"]:
                return fail("licences_pending", "the Android SDK licences must be accepted first: python3 tools/android.py licences "
                            "shows them, then run setup again with --accept-licences", licences=[x["id"] for x in lic["pending"]])
        if todo and accept:
            event(stage="licences", title="Accepting the Android SDK licences")
            if not accept_licences(sdk, all_licences):
                return fail("licences_failed", "the licences could not be accepted: run `sdkmanager --licenses` by hand")
            if os.path.abspath(sdk) != os.path.abspath(sdk_dir):  # the packages go into the toolchain SDK: the same licences there
                for lid in needed_licence_ids(sdk):
                    src = os.path.join(sdk, "licenses", lid)
                    if os.path.isfile(src):
                        os.makedirs(os.path.join(sdk_dir, "licenses"), exist_ok=True)
                        shutil.copyfile(src, os.path.join(sdk_dir, "licenses", lid))
    except android_env.InstallError as e:
        return fail("install_failed", str(e))
    event(stage="tools", title="Fetching the NDK, CMake, adb and the shader compiler")
    rc = tf.setup(root=ROOT, apk=True, adb=True, yes=True, accept_licenses=False, interactive=False)
    if rc == 2:
        return fail("licences_pending", "the Android SDK licences must be accepted first: python3 tools/android.py licences, "
                    "then setup --accept-licences")
    if rc != 0:
        return fail("install_failed", "some tools could not be fetched: see the lines above (run setup again, it continues)")
    after = report(with_phones=False)
    event(result="ok" if after["ok"] else "incomplete", missing=after["missing"])
    print("Setup finished. " + ("Everything is there." if after["ok"] else "Still missing: " + ", ".join(after["missing"])))
    return 0 if after["ok"] else 1


def main_licences(as_json, all_licences=False):
    r = licences(all_licences=all_licences)
    if as_json:
        print(json.dumps(r))
    elif r["accepted"]:
        print("All Android SDK licences are accepted.")
    else:
        for l in r["pending"]:
            print("== %s ==\n%s\n" % (l["id"], l["text"]))
        print(r.get("reason") or "Accept them with: python3 tools/android.py accept-licences")
    return 0 if r["accepted"] else 1
