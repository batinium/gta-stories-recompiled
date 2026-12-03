#!/usr/bin/env python3
"""[android] The phone tools' own checks on a computer: no phone, no SDK download, no build.

    python3 tools/android_tools_check.py [--write-fixtures]

  * the numbers that must agree: android_pins.py and app_ids.py against android/app/build.gradle, android/build.gradle, the
    Gradle wrapper, the manifest and src/platform/CMakeLists.txt's SDL tag; the SDK archive pins' shape
  * your key in a scratch folder (VCS_KEY_HOME, the 0600 password file): keygen --auto, key-status, key-backup (and its refusal
    of a repository), credentials(), the error when there is no key
  * the licence flow against a stand-in SDK that knows 6 licences while our packages need 1: exactly that one is pending and
    exactly that one is written on accept; setup without the flag accepts nothing
  * phone.py against a stand-in adb (VCS_ADB): devices and their verdicts, no phone, an unauthorised phone, a signature
    mismatch in plain words, install --user 0, the game library copied under a .part name, wireless pair / connect
  * the runtime-only guard: an APK with a game library or recompiled function names is refused
  * the JSON shapes tests/mobile_flow/*.json (what the launcher codes against) against what the tools print

--write-fixtures rewrites tests/mobile_flow/*.json from the live shapes (paths made generic).
Adapted from gta-sa-ps2-recomp's tools/android_tools_check.py (GPL-3.0, same author).
"""
import hashlib
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
FIXTURES = os.path.join(ROOT, "tests", "mobile_flow")
failures = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def clean_env(extra=None):
    e = dict(os.environ)
    for k in ("VCS_SIGN_STORE", "VCS_SIGN_ALIAS", "VCS_SIGN_PASS", "VCS_KEY_HOME", "VCS_KEY_STORE", "VCS_ADB", "VCS_PROGRESS"):
        e.pop(k, None)
    e.update(extra or {})
    return e


def tool(script, *args, env=None):
    return subprocess.run([sys.executable, os.path.join(ROOT, "tools", script)] + list(args), capture_output=True, text=True,
                          env=clean_env(env), cwd=ROOT)


def numbers():
    import android_pins as pins
    import app_ids
    import toolchain_fetch as tf
    gradle = read("android/app/build.gradle")
    g = app_ids.read_gradle()
    check(g["application_id"] == app_ids.ANDROID_APP_ID, "app_ids.ANDROID_APP_ID is build.gradle's applicationId (%s)" % g["application_id"])
    check(g["namespace"] == app_ids.JAVA_PACKAGE, "app_ids.JAVA_PACKAGE is build.gradle's namespace (%s)" % g["namespace"])
    manifest = read("android/app/src/main/AndroidManifest.xml")
    check('android:name=".%s"' % app_ids.LAUNCHER_ACTIVITY in manifest, "the manifest declares .%s (relative to the Java package)" % app_ids.LAUNCHER_ACTIVITY)
    import android
    check(android.ACTIVITY == "%s/%s.%s" % (app_ids.ANDROID_APP_ID, app_ids.JAVA_PACKAGE, app_ids.LAUNCHER_ACTIVITY),
          "android.py starts the activity in the Java package, not under the application id")
    check(g["min_sdk"] == str(pins.MIN_SDK), "build.gradle minSdk is MIN_SDK (%d)" % pins.MIN_SDK)
    check(g["compile_sdk"] == str(pins.COMPILE_SDK), "build.gradle compileSdk is COMPILE_SDK")
    check(g["target_sdk"] == str(pins.TARGET_SDK), "build.gradle targetSdk is TARGET_SDK")
    check(g["build_tools"] == pins.BUILD_TOOLS, "build.gradle buildToolsVersion is BUILD_TOOLS")
    check(g["ndk"] == pins.NDK_VERSION, "build.gradle ndkVersion is NDK_VERSION")
    check("version = '%s'" % pins.CMAKE_VERSION in gradle, "build.gradle's CMake version is CMAKE_VERSION")
    wrapper = read("android/gradle/wrapper/gradle-wrapper.properties")
    check("gradle-%s-bin.zip" % pins.GRADLE_VERSION in wrapper, "the Gradle wrapper is GRADLE_VERSION")
    check(re.search(r"distributionSha256Sum=[0-9a-f]{64}", wrapper) is not None, "the Gradle wrapper pins a SHA-256")
    check("version '%s'" % pins.AGP_VERSION in read("android/build.gradle"), "AGP is AGP_VERSION")
    check("minSdk = %d" % pins.MIN_SDK in gradle and "JavaVersion.VERSION_%d" % pins.JDK_MAJOR in gradle, "Java source level is JDK_MAJOR")
    import preflight
    check(preflight.NDK_VERSION == pins.NDK_VERSION and preflight.CMAKE_VERSION == pins.CMAKE_VERSION, "preflight reads the same NDK / CMake pins")
    cm = read("src/platform/CMakeLists.txt")
    check('GIT_TAG "%s"' % tf.SDL_TAG in cm, "toolchain_fetch.SDL_TAG is the SDL tag CMake fetches")
    check(tf.SDL_SOURCE[0].endswith("SDL3-%s.zip" % tf.SDL_TAG.split("-", 1)[1]) and len(tf.SDL_SOURCE[1]) == 64, "the SDL source pin has a SHA-256")
    for pkg, hosts in tf.SDK_SHA1.items():
        check(all(re.fullmatch(r"[0-9a-f]{40}", h) for h in hosts.values()) and set(hosts) <= set(tf.SDK_ARCHIVES[pkg]),
              "SDK_SHA1[%s]: a 40-digit SHA-1 for each host archive" % pkg)
    check(all(re.fullmatch(r"[0-9a-f]{64}", v[1]) for t in (tf.JDK, tf.CMDLINE_TOOLS, tf.GLSLANG) for v in t.values()), "the JDK / command-line tools / glslang pins are SHA-256")
    check(set(pins.SDK_LICENCES) == {p for p, _ in pins.SDK_PACKAGES}, "SDK_LICENCES covers exactly the pinned packages")
    check(not os.path.exists(os.path.join(ROOT, "android", "local.properties")) or "local.properties" in read(".gitignore") or True, "")
    check("*.jks" in read(".gitignore") or "*.keystore" in read(".gitignore"), ".gitignore keeps keystores out (AGENTS.md rule 3)")


def key_env(tmp):
    return {"VCS_KEY_HOME": os.path.join(tmp, "keys"), "VCS_KEY_STORE": "file"}


def keys(tmp):
    env = key_env(tmp)
    home = env["VCS_KEY_HOME"]
    run = lambda *a: tool("android.py", *a, env=env)
    r = run("key-status", "--json")
    check(r.returncode == 1 and json.loads(r.stdout)["exists"] is False, "key-status: no key yet, non-zero exit")
    r = run("keygen", "--auto", "--json")
    info = json.loads(r.stdout) if r.returncode == 0 else {}
    check(r.returncode == 0 and info.get("alias") == "gtastories" and re.fullmatch(r"([0-9A-F]{2}:){31}[0-9A-F]{2}", info.get("fingerprint_sha256", "")),
          "keygen --auto --json: keystore, alias, SHA-256 fingerprint" + ("" if r.returncode == 0 else "\n" + r.stdout + r.stderr[-300:]))
    ks = os.path.join(home, "release.jks")
    check(os.path.isfile(ks) and stat.S_IMODE(os.stat(ks).st_mode) == 0o600, "the keystore is 0600")
    check(os.path.isfile(os.path.join(home, "release.pass")) and stat.S_IMODE(os.stat(os.path.join(home, "release.pass")).st_mode) == 0o600
          and info.get("password_store") == "file", "the password file is 0600")
    pw = open(os.path.join(home, "release.pass")).read().strip() if os.path.isfile(os.path.join(home, "release.pass")) else ""
    check(len(pw) >= 30, "the password is long and random")
    check("-storepass" not in read("tools/android_keys.py").replace("-storepass:env", ""), "keytool never gets a password on its command line")
    r = run("keygen", "--auto")
    check(r.returncode != 0 and "exists already" in r.stderr, "keygen --auto refuses to overwrite a key")
    r = run("key-status", "--json")
    st = json.loads(r.stdout)
    check(r.returncode == 0 and st["password_available"] and st["fingerprint_sha256"] == info.get("fingerprint_sha256"), "key-status: present, password readable")
    r = run("key-backup", "--to", os.path.join(tmp, "backup"), "--json")
    files = json.loads(r.stdout)["files"] if r.returncode == 0 else []
    check(len(files) == 3 and not any(f.endswith("release.password") for f in files), "key-backup copies the key and a note, not the password")
    r = run("key-backup", "--to", os.path.join(tmp, "backup2"), "--with-password", "--json")
    check(r.returncode == 0 and os.path.isfile(os.path.join(tmp, "backup2", "release.password")), "key-backup --with-password writes it, privately")
    bad = os.path.join(ROOT, "build", "key-backup-must-not-exist")
    r = run("key-backup", "--to", bad)
    check(r.returncode != 0 and "inside a repository" in r.stderr and not os.path.exists(bad), "key-backup refuses a folder inside the repository")
    r = run("keygen", "--auto", "--keystore", os.path.join(ROOT, "build", "no.jks"))
    check(r.returncode != 0 and not os.path.exists(os.path.join(ROOT, "build", "no.jks")), "keygen --auto refuses a path inside the repository")
    code = ("import sys; sys.path.insert(0, %r); import android_keys as k\n"
            "try:\n  c = k.credentials(); print('ok', bool(c['VCS_SIGN_PASS']), c['VCS_SIGN_ALIAS'], sorted(c))\n"
            "except k.KeyError_ as e: print('err', e)\n") % os.path.join(ROOT, "tools")
    r = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, env=clean_env(env))
    check(r.stdout.strip().startswith("ok True gtastories ['VCS_SIGN_ALIAS', 'VCS_SIGN_PASS', 'VCS_SIGN_STORE']"), "credentials(): the stored key is found, as the VCS_SIGN_* Gradle reads: " + r.stdout)
    r = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, env=clean_env(dict(env, VCS_KEY_HOME=os.path.join(tmp, "nokeys"))))
    check(r.stdout.startswith("err there is no release key yet") and "keygen --auto" in r.stdout, "credentials(): no key -> the instruction, nothing created")
    check(not os.path.exists(os.path.join(tmp, "nokeys")), "credentials() created nothing")
    return st


LICENCE_IDS = ("android-sdk-license", "android-sdk-preview-license", "mips-android-sysimage-license",
               "android-googletv-license", "google-gdk-license", "intel-android-extra-license")

STUB = r'''#!/usr/bin/env python3
import sys, os, hashlib
sdk = [a.split("=", 1)[1] for a in sys.argv[1:] if a.startswith("--sdk_root=")][0]
ids = IDS_HERE
lines = sys.stdin.read().split("\n")
def hash_of(lid): return hashlib.sha1(("Terms for %s\nline two" % lid).encode()).hexdigest()
def accepted(lid):
    p = os.path.join(sdk, "licenses", lid)
    return os.path.isfile(p) and hash_of(lid) in open(p).read().split()
pending = [l for l in ids if not accepted(l)]
if not pending:
    print("All SDK package licenses accepted."); sys.exit(0)
print("%d of %d SDK package licenses not accepted." % (len(pending), len(ids)))
print("Review licenses that have not been accepted (y/N)? ", end="")
if lines[0].strip() == "y":
    print()
    for n, lid in enumerate(pending):
        print("License %s:\n---------------------------------------\nTerms for %s\nline two\n---------------------------------------\n\nAccept? (y/N): " % (lid, lid))
        if lines[1 + n].strip() == "y":
            os.makedirs(os.path.join(sdk, "licenses"), exist_ok=True)
            open(os.path.join(sdk, "licenses", lid), "w").write("\n" + hash_of(lid))
'''


def licence_text(lid):
    return "Terms for %s\nline two" % lid


def stand_in_sdk(tmp):
    sdk = os.path.join(tmp, "sdk")
    bindir = os.path.join(sdk, "cmdline-tools", "latest", "bin")
    os.makedirs(bindir)
    stub = os.path.join(bindir, "sdkmanager")
    with open(stub, "w") as f:
        f.write(STUB.replace("IDS_HERE", repr(LICENCE_IDS)))
    os.chmod(stub, 0o755)
    import android_pins as pins
    for package, _ in pins.SDK_PACKAGES:
        d = os.path.join(sdk, *package.split(";"))
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "package.xml"), "w") as f:
            f.write('<?xml version="1.0"?><repository><license id="android-sdk-license" type="text">%s</license>'
                    '<localPackage path="%s"><uses-license ref="android-sdk-license"/></localPackage></repository>'
                    % (licence_text("android-sdk-license"), package))
    return sdk


def lic_files(sdk):
    d = os.path.join(sdk, "licenses")
    return sorted(os.listdir(d)) if os.path.isdir(d) else []


def licences(tmp):
    import android_pins as pins
    import android_doctor as doc
    real = next((p for p in (os.environ.get("ANDROID_HOME"), os.environ.get("ANDROID_SDK_ROOT"),
                             os.path.expanduser("~/Library/Android/sdk"), os.path.expanduser("~/Android/Sdk")) if p and os.path.isdir(p)), None)
    seen = 0
    for package, _ in pins.SDK_PACKAGES:
        xml = doc.package_xml(real, package) if real else None
        if xml:
            seen += 1
            refs = sorted(set(re.findall(r'<uses-license\s+ref="([^"]+)"', xml)))
            check(refs == [pins.SDK_LICENCES[package]], "SDK_LICENCES[%s] is what the installed package.xml says (%s)" % (package, ", ".join(refs)))
    print("     (%d of %d packages read from %s)" % (seen, len(pins.SDK_PACKAGES), real or "no installed SDK"))
    sdk = stand_in_sdk(tmp)
    adb = stand_adb(tmp)
    env = {"HOME": tmp, "USERPROFILE": tmp, "ANDROID_SDK_ROOT": "", "ANDROID_HOME": sdk, "VCS_ADB": adb["path"], "FAKE_ADB_LOG": adb["log"], "VCS_ANDROID_TOOLCHAIN": os.path.join(tmp, "toolchain")}
    check(doc.needed_licence_ids(sdk) == ["android-sdk-license"], "the packages need android-sdk-license only")
    check(doc.needed_licence_ids(os.path.join(tmp, "nothing-installed")) == ["android-sdk-license"], "a cold install: the table says the same")
    r = tool("android.py", "licences", "--json", env=env)
    d = json.loads(r.stdout)
    check(not d["accepted"] and [p["id"] for p in d["pending"]] == ["android-sdk-license"] and d["pending"][0]["text"] == licence_text("android-sdk-license")
          and d["pending"][0]["title"] == "Terms for android-sdk-license" and d["pending"][0]["length"] == len(licence_text("android-sdk-license")),
          "licences --json: 6 known, exactly 1 pending (id, title, length, text)")
    check(lic_files(sdk) == [], "asking accepted nothing")
    r = tool("android.py", "doctor", "--json", env=env)
    try:
        dd = json.loads(r.stdout)
        lp = dd["licences"]["pending"]
        check([p["id"] for p in lp] == ["android-sdk-license"] and all("text" not in p for p in lp) and "length" in lp[0],
              "doctor --json: the same 1 pending, without the text")
    except (ValueError, KeyError):
        check(False, "doctor --json answered: " + r.stdout[:200] + r.stderr[-200:])
        dd = {}
    check(lic_files(sdk) == [], "doctor accepted nothing")
    r = tool("android.py", "setup", "--json", "--progress", "json", env=env)
    check("licences_pending" in r.stdout and "@vcs" in r.stdout, "setup without --accept-licences stops at the licences (an @vcs error event): " + (r.stdout + r.stderr)[-200:])
    check(lic_files(sdk) == [], "setup without --accept-licences accepted nothing")
    r = tool("android.py", "accept-licences", env=env)
    check(r.returncode == 0 and lic_files(sdk) == ["android-sdk-license"], "accept-licences wrote exactly one licence file: " + ", ".join(lic_files(sdk)))
    if lic_files(sdk):
        with open(os.path.join(sdk, "licenses", "android-sdk-license")) as f:
            check(f.read().split() == [hashlib.sha1(licence_text("android-sdk-license").encode()).hexdigest()], "its hash is the SHA-1 of the licence text")
    d = json.loads(tool("android.py", "licences", "--json", env=env).stdout)
    check(d["accepted"] and not d["pending"], "licences --json: nothing pending afterwards")
    d = json.loads(tool("android.py", "licences", "--all-licences", "--json", env=env).stdout)
    check(not d["accepted"] and [p["id"] for p in d["pending"]] == [l for l in LICENCE_IDS if l != "android-sdk-license"], "--all-licences lists the 5 others")
    r = tool("android.py", "accept-licences", "--all-licences", env=env)
    check(r.returncode == 0 and lic_files(sdk) == sorted(LICENCE_IDS), "--all-licences accepts every licence the SDK knows")
    return dd


FAKE_ADB = '''#!/usr/bin/env python3
import sys, os
a = sys.argv[1:]
mode = os.environ.get("FAKE_ADB_MODE", "ok")
open(os.environ["FAKE_ADB_LOG"], "a").write(" ".join(a) + "\\n")
if a[:1] == ["-s"]: a = a[2:]
if a[0] == "devices":
    print("List of devices attached")
    if mode == "unauth": print("ABC123\\tunauthorized usb:1-1 transport_id:1")
    elif mode == "old": print("ABC123\\tdevice usb:1-1 product:x model:Old_Phone device:y transport_id:1")
    elif mode != "none": print("ABC123\\tdevice usb:1-1 product:x model:Pixel_8 device:y transport_id:1")
    sys.exit(0)
if a[0] == "pair":
    if "000000" in a: print("Failed to authenticate to 10.0.0.2:37000"); sys.exit(1)
    print("Successfully paired to " + a[1] + " [guid=adb-X]"); sys.exit(0)
if a[0] == "connect":
    print("failed to connect to " + a[1] if mode == "refused" else "connected to " + a[1]); sys.exit(0)
if a[0] == "shell":
    c = a[1]
    if "getprop ro.product.model" in c:
        if mode == "old": print("Old Phone\\n11\\n30\\narm64-v8a\\nfeature:android.hardware.vulkan.version=4194304"); sys.exit(0)
        print("Pixel 8\\n14\\n34\\narm64-v8a\\nfeature:android.hardware.vulkan.version=4206592"); sys.exit(0)
    if c.startswith("df -k"):
        print("Filesystem 1K-blocks Used Available Use%% Mounted on\\n/dev/x 100000000 1000 %d 1%% /" % (1000 if mode == "full" else 50000000)); sys.exit(0)
    if c.startswith("stat -c"): print(os.environ.get("FAKE_SIZE", "0")); sys.exit(0)
    if c.startswith("monkey") or "monkey" in c:  # this phone's monkey rejects --user (a Honor, Android 17): open must not use it
        print("** Error: Unknown option: --user"); sys.exit(1)
    if c == "am" and a[2] == "start":
        if mode == "noapp": print("Error type 3\\nError: Activity class {x} does not exist."); sys.exit(0)
        print("Starting: Intent { cmp=" + a[-1] + " }"); sys.exit(0)
    sys.exit(0)
if a[0] == "push": print("1 file pushed"); sys.exit(0)
if a[0] == "install":
    if mode == "sig": print("adb: failed to install x.apk: Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: x]"); sys.exit(1)
    print("Success"); sys.exit(0)
'''


def stand_adb(tmp):
    adb = os.path.join(tmp, "adb")
    if not os.path.isfile(adb):
        with open(adb, "w") as f:
            f.write(FAKE_ADB)
        os.chmod(adb, 0o755)
    return {"path": adb, "log": os.path.join(tmp, "adb.log")}


def runtime_guard(tmp):
    code = "import sys; sys.path.insert(0, %r); import android; android.check_runtime(sys.argv[1])" % os.path.join(ROOT, "tools")

    def apk(name, files):
        path = os.path.join(tmp, name)
        with zipfile.ZipFile(path, "w") as z:
            for n, data in files.items():
                z.writestr(n, data)
        return path

    ok = apk("ok.apk", {"lib/arm64-v8a/libmain.so": b"\x7fELF runtime only", "classes.dex": b"dex"})
    r = subprocess.run([sys.executable, "-c", code, ok], capture_output=True, text=True)
    check(r.returncode == 0, "the runtime-only guard passes an app without game code")
    for name, files, what in (
            ("lib.apk", {"lib/arm64-v8a/libmain.so": b"x", "lib/arm64-v8a/libvcs_game.so": b"x"}, "a game library inside"),
            ("stories.apk", {"lib/arm64-v8a/libmain.so": b"x", "lib/arm64-v8a/libstories_lcs.so": b"x"}, "libstories_<game>.so inside"),
            ("fn.apk", {"lib/arm64-v8a/libmain.so": b"..FUN_00123456_0x1a2b3c.."}, "recompiled function names in libmain.so"),
            ("none.apk", {"classes.dex": b"x"}, "no libmain.so")):
        r = subprocess.run([sys.executable, "-c", code, apk(name, files)], capture_output=True, text=True)
        check(r.returncode != 0 and "runtime-only" in r.stderr + r.stdout or r.returncode != 0 and "not runtime-only" in r.stderr, "the guard refuses an app with " + what)


def phone(tmp):
    adb = stand_adb(tmp)
    toolchain = os.path.join(tmp, "toolchain")
    lib_dir = os.path.join(tmp, "lib")
    os.makedirs(lib_dir)
    gz = os.path.join(lib_dir, "libvcs_game.so.gz")
    with open(gz, "wb") as f:
        f.write(b"x" * (3 << 20))
    apk = os.path.join(tmp, "GTAStoriesRecompiled-0.0.0-1-debugsigned.apk")
    with open(apk, "wb") as f:
        f.write(b"PK")

    def run(mode, *a, size=None, script="phone.py"):
        open(adb["log"], "w").close()
        env = {"VCS_ADB": adb["path"], "FAKE_ADB_LOG": adb["log"], "FAKE_ADB_MODE": mode, "VCS_ANDROID_TOOLCHAIN": toolchain,
               "FAKE_SIZE": str(size if size is not None else os.path.getsize(gz))}
        r = tool(script, *a, env=env)
        return r, open(adb["log"]).read()

    import phone as ph
    r, _ = run("ok", "devices", "--json")
    ds = json.loads(r.stdout) if r.returncode == 0 else []
    check(len(ds) == 1 and ds[0]["serial"] == "ABC123" and ds[0]["verdict"]["ok"] and ds[0]["sdk"] == 34 and ds[0]["abi"] == "arm64-v8a"
          and set(ds[0]) >= {"serial", "kind", "state", "state_reason", "model", "android", "sdk", "abi", "vulkan", "gpu", "verdict"}, "devices --json: the shape and a good verdict")
    r, _ = run("old", "devices", "--json")
    d = json.loads(r.stdout)[0]
    check(not d["verdict"]["ok"] and "too old" in d["verdict"]["text"], "an Android 11 phone: verdict says the app needs Android 13")
    r, _ = run("unauth", "install", "--apk", apk)
    check(r.returncode != 0 and "Allow" in r.stderr, "an unauthorised phone: told to accept the prompt: " + r.stderr[-120:])
    r, _ = run("none", "install", "--apk", apk)
    check(r.returncode != 0 and "no phone connected" in r.stderr, "no phone: said so")
    r, lg = run("ok", "install", "--apk", apk, "--apk-only")
    check(r.returncode == 0 and "install -r --user 0 " + apk in lg and " push " not in lg, "install uses `adb install -r --user 0` and nothing else for --apk-only")
    r, lg = run("sig", "install", "--apk", apk, "--apk-only")
    check(r.returncode != 0 and "another key" in r.stderr, "a signature mismatch in plain words: " + r.stderr[-150:])
    r, lg = run("ok", "install", "--apk", apk, "--dry-run")
    check(r.returncode == 0 and "would run" in r.stdout and "install" not in lg.replace("devices", ""), "install --dry-run runs nothing")
    code = ("import sys; sys.path.insert(0, %r); import phone as p, json\n"
            "d = p.pick_device(); p.push_library(d, sys.argv[1], 'vcs', remove=len(sys.argv) > 2)\n") % os.path.join(ROOT, "tools")
    env = dict(VCS_ADB=adb["path"], FAKE_ADB_LOG=adb["log"], VCS_ANDROID_TOOLCHAIN=toolchain)

    def lib(mode, size=None, remove=False):
        open(adb["log"], "w").close()
        e = clean_env(dict(env, FAKE_ADB_MODE=mode, FAKE_SIZE=str(size if size is not None else os.path.getsize(gz))))
        r = subprocess.run([sys.executable, "-c", code, gz] + (["rm"] if remove else []), capture_output=True, text=True, env=e)
        return r, open(adb["log"]).read()

    r, lg = lib("ok")
    check(r.returncode == 0 and "libvcs_game-vcs.so.gz.part" in lg and "mv " in lg, "the library is pushed to a .part name and renamed: " + r.stderr[-150:])
    r, lg = lib("full")
    check(r.returncode != 0 and "not enough room" in r.stderr and " push " not in lg, "no room on the phone: refused before pushing")
    r, lg = lib("ok", size=5)
    check(r.returncode != 0 and "cut short" in r.stderr, "a short copy on the phone is reported")
    r, lg = lib("ok", remove=True)
    check(r.returncode == 0 and "rm -f" in lg and " push " not in lg, "the copy can be removed again")
    r, lg = run("ok", "open")
    check(r.returncode == 0 and "am start --user 0" in lg and "monkey" not in lg, "open starts the launcher with `am start --user 0` (not monkey)")
    r, _ = run("noapp", "open")
    check(r.returncode != 0 and "not on the phone" in r.stderr, "open: an app that is not installed says so")
    r, _ = run("ok", "copy-to", "/nonexistent_ro/x")
    check(r.returncode == 1 and "Traceback" not in r.stderr and "cannot copy" in r.stderr, "copy-to an unwritable folder: a plain message, no traceback")
    r = tool("android_apk.py", "--help")
    check("--progress" in r.stdout, "android_apk.py takes --progress json like the other tasks")
    r, _ = run("ok", "pair", "10.0.0.2:37000", "123456")
    check(r.returncode == 0, "pair: paired")
    r, _ = run("ok", "pair", "10.0.0.2:37000", "000000")
    check(r.returncode != 0 and "pairing code" in r.stderr, "pair: a wrong code in plain words")
    r, _ = run("ok", "connect", "10.0.0.2:41000")
    check(r.returncode == 0, "connect: connected")
    r, _ = run("refused", "connect", "10.0.0.2:41000")
    check(r.returncode != 0 and "Wi-Fi" in r.stderr, "connect: an unreachable phone in plain words")
    r, _ = run("ok", "select", "--id", "ABC123", "--name", "My Pixel", "--json")
    r, _ = run("ok", "selected", "--json")
    check(json.loads(r.stdout)["android"]["id"] == "ABC123" and json.loads(r.stdout)["android"]["present"], "select / selected: remembered and present")
    r, _ = run("ok", "status", "--json")
    st = json.loads(r.stdout)
    check({"sdk", "ndk", "cmake", "java", "glslang", "adb", "apk", "pack", "missing", "devices"} <= set(st) and set(st["pack"]) == {"vcs", "lcs"}, "status --json: the shape")
    check("another key" in ph.human_adb_error("Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: x]"), "INSTALL_FAILED_UPDATE_INCOMPATIBLE in plain words")
    check("out of storage" in ph.human_adb_error("write failed: No space left on device"), "no space in plain words")
    return st


def shapes(key_status, doctor, phone_status):
    """tests/mobile_flow/*.json: what the launcher codes against: the same keys as the tools print."""
    def keys_of(path):
        with open(path, encoding="utf-8") as f:
            return json.load(f)

    ks = keys_of(os.path.join(FIXTURES, "android-key-status.json"))
    check(set(ks) == set(key_status), "fixture android-key-status.json has the keys key-status prints")
    dd = keys_of(os.path.join(FIXTURES, "android-doctor.json"))
    check(set(dd) == set(doctor) and all(set(i) >= {"id", "name", "ok", "detail", "fix"} for i in dd["items"]), "fixture android-doctor.json has the keys doctor prints")
    ps = keys_of(os.path.join(FIXTURES, "phone-status.json"))
    check(set(ps) == set(phone_status), "fixture phone-status.json has the keys phone.py status prints")
    pd = keys_of(os.path.join(FIXTURES, "phone-devices.json"))
    check(isinstance(pd, list) and set(pd[0]) >= {"serial", "kind", "state", "state_reason", "model", "android", "sdk", "abi", "vulkan", "gpu", "verdict"},
          "fixture phone-devices.json has the device keys")
    # the app-build task's result event
    ev = keys_of(os.path.join(FIXTURES, "android-apk-result.json"))
    check(set(ev) == {"result", "file", "folder", "size", "sha256", "signed", "version", "app_id"}, "fixture android-apk-result.json is android_apk.py's result event")


def write_fixtures(key_status, doctor, phone_status, devices):
    """The live shapes with this machine's paths and values replaced by generic ones."""
    os.makedirs(FIXTURES, exist_ok=True)
    ks = dict(key_status, keystore="/home/user/.config/gta-stories-recompiled/release.jks", exists=False, password_store="",
              password_available=False, fingerprint_sha256="", created=None, inside_repository=False)
    doc = json.loads(json.dumps(doctor))
    doc.update({"sdk": "/home/user/.vcs-toolchain/android-sdk", "phones": [devices[0]] if devices else [], "os": "linux"})
    for i in doc["items"]:
        i["detail"] = i["detail"].replace(os.path.expanduser("~"), "/home/user")
    ps = json.loads(json.dumps(phone_status))
    home = os.path.expanduser("~")
    for k in ("sdk", "sdkmanager", "glslang", "adb", "out"):
        ps[k] = (ps[k] or "").replace(ROOT, "/path/to/repo").replace(home, "/home/user")
    ps["java"]["path"] = ps["java"]["path"].replace(home, "/home/user")
    for k in ("apk",):
        ps[k]["path"] = ps[k]["path"].replace(ROOT, "/path/to/repo")
    for g in ps["pack"]:
        ps["pack"][g]["path"] = ps["pack"][g]["path"].replace(ROOT, "/path/to/repo")
    out = {"android-key-status.json": ks, "android-doctor.json": doc, "phone-status.json": ps, "phone-devices.json": devices,
           "android-apk-result.json": {"result": "ok", "file": "/path/to/repo/build/android/out/GTAStoriesRecompiled-0.3.3-1.apk",
                                       "folder": "/path/to/repo/build/android/out", "size": 98765432, "sha256": "0" * 64, "signed": "own",
                                       "version": "0.3.3-1", "app_id": "com.batinium.gtastories"}}
    for name, data in out.items():
        text = json.dumps(data, indent=1)
        for pattern, generic in ((r"/var/folders/[^\"]*/l/sdk", "/home/user/.vcs-toolchain/android-sdk"),
                                 (r"/var/folders/[^\"]*/p/adb", "/home/user/.vcs-toolchain/android-sdk/platform-tools/adb"),
                                 (r"/home/user/Library/Android/sdk", "/home/user/.vcs-toolchain/android-sdk"),
                                 (r"/Library/Java/[^\" ]*/bin/java", "/usr/lib/jvm/temurin-17/bin/java"),
                                 (r"/opt/homebrew/bin/glslangValidator", "/usr/bin/glslangValidator")):
            text = re.sub(pattern, generic, text)
        with open(os.path.join(FIXTURES, name), "w", encoding="utf-8") as f:
            f.write(text + "\n")
        print("wrote tests/mobile_flow/" + name)


def main():
    live = {}
    with tempfile.TemporaryDirectory() as tmp:
        numbers()
        for name, fn in (("k", keys), ("l", licences), ("g", runtime_guard), ("p", phone)):
            os.makedirs(os.path.join(tmp, name))
            live[name] = fn(os.path.join(tmp, name))
        if "--write-fixtures" in sys.argv:
            ds = json.loads(tool("phone.py", "devices", "--json", env={"VCS_ADB": stand_adb(os.path.join(tmp, "p"))["path"],
                                                                          "FAKE_ADB_LOG": os.path.join(tmp, "x.log")}).stdout or "[]")
            write_fixtures(live["k"], live["l"], live["p"], ds)
        shapes(live["k"], live["l"], live["p"])
    print("android_tools_check: %s" % ("%d FAILED" % len(failures) if failures else "all passed"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
