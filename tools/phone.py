#!/usr/bin/env python3
"""[android] The phone, from this computer: what the build needs, the app and the game library, the connected phone, and
installing them (the launcher's "Build the app" page runs this; docs/ANDROID.md "Build the app from the launcher").

    python3 tools/phone.py status [--json]            tools (SDK, NDK, CMake, JDK, glslang, adb), the app and game libraries
                                                      built here, the phones with a verdict
    python3 tools/phone.py devices [--json]           connected phones: serial, model, Android, GPU, can-it-run verdict
    python3 tools/phone.py install [--serial S] [--apk-only | --pack-only] [--game vcs|lcs] [--apk FILE] [--dry-run]
                                                      adb install -r --user 0 the app; copy the game library to the phone's
                                                      Download folder (the app's "Import game library" picks it there)
    python3 tools/phone.py select --id ID [--name N] | --clear      remember the phone the actions use; `selected [--json]`
    python3 tools/phone.py copy-to DIR                copy the app and the library to a folder (a cloud drive, a USB stick):
                                                      the fallback when no cable works
    python3 tools/phone.py open [--serial S]          start the app on the phone
    python3 tools/phone.py log [--serial S]           adb logcat for the game's lines
    python3 tools/phone.py pair HOST:PORT CODE        wireless debugging, Android 11+: pair once (the code is on the phone's
                                                      "Pair device with pairing code" screen)
    python3 tools/phone.py connect HOST:PORT          then connect (the address on the Wireless debugging screen)

VCS_ADB replaces adb (tests use a stand-in). `adb install` always uses --user 0: the phone's own user, never a work
profile (AGENTS.md rule 9). Nothing here builds (tools/android.py apk, build-game) and nothing here unlocks the phone,
changes its settings or presses its screen.

Adapted from gta-sa-ps2-recomp's tools/phone.py (GPL-3.0, same author).
"""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import android_env  # noqa: E402
import android_pins as pins  # noqa: E402
import app_ids  # noqa: E402
import mobile_progress  # noqa: E402
import preflight  # noqa: E402

android_env.apply_env()
ROOT = app_ids.ROOT
OUT = os.path.join(ROOT, "build", "android")
APK_DIR = os.path.join(OUT, "out")
APP_ID = app_ids.ANDROID_APP_ID
GAMES = ("vcs", "lcs")
event = mobile_progress.event


def die(msg, code="android_failed"):
    mobile_progress.die("phone.py", msg, code)


def adb_path():
    return android_env.adb_path()


def _adb(args, serial=None, timeout=20):
    adb = adb_path()
    if not adb:
        return None
    try:
        return subprocess.run([adb] + (["-s", serial] if serial else []) + args, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired):
        return None


# ---- what is built here --------------------------------------------------------------------------------------------

def apk_info(given=None):
    """The app: the one given, else the newest GTAStoriesRecompiled-*.apk android_apk.py wrote. `signed`: own | debug | ""."""
    if given:
        path = os.path.abspath(given)
    else:
        found = glob.glob(os.path.join(APK_DIR, app_ids.APK_NAME + "-*.apk"))
        path = max(found, key=os.path.getmtime) if found else os.path.join(APK_DIR, app_ids.APK_NAME + "-<version>.apk")
    if not os.path.isfile(path):
        return {"path": path, "present": False}
    return {"path": path, "present": True, "size": os.path.getsize(path), "time": int(os.path.getmtime(path)),
            "signed": "debug" if path.endswith("-debugsigned.apk") else "own", "prebuilt": bool(given)}


def library_path(game):
    """The game library the player built: build-game's output, else android_pack.py's export folder."""
    base = os.path.join(OUT, "game" if game == "vcs" else "game-" + game, "libvcs_game.so.gz")
    export = os.path.join(ROOT, "android-export", game, "libvcs_game.so.gz")
    found = [p for p in (base, export) if os.path.isfile(p)]
    return max(found, key=os.path.getmtime) if found else base


def pack_info(game="vcs"):
    path = library_path(game)
    if not os.path.isfile(path):
        return {"path": path, "present": False, "game": game}
    return {"path": path, "present": True, "game": game, "size": os.path.getsize(path), "time": int(os.path.getmtime(path))}


# ---- phones ---------------------------------------------------------------------------------------------------------

ADB_STATES = {
    "unauthorized": "Not authorised: unlock the phone and tap Allow on the USB debugging prompt (tick 'Always allow')",
    "offline": "Offline: unplug the cable and plug it in again; if that does not help, turn USB debugging off and on",
    "no permissions": "This computer may not use the phone (Linux: a udev rule is missing; see developer.android.com/studio/run/device)",
    "recovery": "The phone is in recovery mode: restart it normally",
    "bootloader": "The phone is in its bootloader: restart it normally",
    "authorizing": "Waiting for you to accept the prompt on the phone",
    "connecting": "Still connecting: wait a moment",
}


def _verdict(d):
    """Can this phone run the app, as far as adb can tell (the app's own device check has the last word)?"""
    if d["state"] != "device":
        return {"ok": False, "text": d["state_reason"]}
    if d.get("sdk") and d["sdk"] < pins.MIN_SDK:
        return {"ok": False, "text": "Android %s is too old: the app needs Android 13 (API %d) or newer" % (d["android"], pins.MIN_SDK)}
    if d.get("abi") and d["abi"] != "arm64-v8a":
        return {"ok": False, "text": "This phone is %s: the game needs a 64-bit ARM (arm64) phone" % d["abi"]}
    if d.get("vulkan") and d["vulkan"] < 0x403000:
        return {"ok": False, "text": "The phone's Vulkan is %d.%d: the game needs Vulkan 1.3" % (d["vulkan"] >> 22, (d["vulkan"] >> 12) & 0x3ff)}
    return {"ok": True, "text": "Can run the app (the app's own device check has the last word)"}


def devices():
    """[{serial, kind, state, state_reason, model, android, sdk, abi, vulkan, gpu, verdict}]: read-only questions to each
    phone (getprop, pm list features, SurfaceFlinger's GLES line). kind: physical | emulator | wireless."""
    r = _adb(["devices", "-l"])
    if not r or r.returncode != 0:
        return []
    out = []
    for line in r.stdout.splitlines()[1:]:
        parts = line.split()
        if len(parts) < 2:
            continue
        state = " ".join(p for p in parts[1:] if ":" not in p) or parts[1]
        kind = "emulator" if parts[0].startswith("emulator-") else "wireless" if ":" in parts[0] or "_adb-tls" in parts[0] else "physical"
        d = {"serial": parts[0], "kind": kind, "state": state, "state_reason": ADB_STATES.get(state, ""), "model": "",
             "android": "", "sdk": 0, "abi": "", "vulkan": 0, "gpu": ""}
        for token in parts[1:]:
            if token.startswith("model:") and not d["model"]:
                d["model"] = token[6:].replace("_", " ")
        if d["state"] == "device":
            q = _adb(["shell", "getprop ro.product.model; getprop ro.build.version.release; getprop ro.build.version.sdk; "
                               "getprop ro.product.cpu.abi; pm list features | grep -i vulkan.version"], d["serial"])
            if q and q.returncode == 0:
                lines = [x.strip() for x in q.stdout.splitlines()] + [""] * 4
                d["model"] = lines[0] or d["model"]
                d["android"] = lines[1]
                d["sdk"] = int(lines[2]) if lines[2].isdecimal() else 0
                d["abi"] = lines[3]
                for extra in lines[4:]:
                    if "vulkan.version=" in extra:
                        try:
                            d["vulkan"] = max(d["vulkan"], int(extra.split("=")[1]))
                        except ValueError:
                            pass
            g = _adb(["shell", "dumpsys SurfaceFlinger | grep -m1 GLES"], d["serial"])
            if g and g.returncode == 0 and "GLES:" in g.stdout:
                d["gpu"] = ", ".join(x.strip() for x in g.stdout.split("GLES:", 1)[1].split(",")[:2])
        d["verdict"] = _verdict(d)
        out.append(d)
    return out


def selection_file():
    return os.path.join(preflight.toolchain_dir(preflight.Host()), "device-selection.json")


def selected():
    """{android: {id, name} | None}: the phone chosen with `select`."""
    try:
        with open(selection_file(), encoding="utf-8") as f:
            data = json.load(f)
    except (OSError, ValueError):
        data = {}
    return {"android": data.get("android")}


def select(device_id, name=""):
    cur = {"android": {"id": device_id, "name": name or device_id} if device_id else None}
    os.makedirs(os.path.dirname(selection_file()), exist_ok=True)
    with open(selection_file(), "w", encoding="utf-8") as f:
        json.dump(cur, f, indent=1)
    return cur


def pick_device(serial=None, required=True):
    """The phone an action targets: --serial, else ANDROID_SERIAL, else the remembered one when it is connected, else the
    only one. Stops with a plain message when there is none or the choice is open (error codes: no_device, many_devices,
    device_unauthorized, device_offline, ...)."""
    serial = serial or os.environ.get("ANDROID_SERIAL")
    found = devices()
    if serial:
        for d in found:
            if d["serial"] == serial:
                if d["state"] != "device":
                    die("%s (%s): %s" % (d["model"] or serial, serial, d["state_reason"] or d["state"]), "device_" + d["state"].replace(" ", "_"))
                return d
        die("the phone %s is not connected (python3 tools/phone.py devices lists them)" % serial, "no_device")
    ready = [d for d in found if d["state"] == "device" and d["kind"] != "emulator"] or [d for d in found if d["state"] == "device"]
    mine = (selected().get("android") or {}).get("id")
    for d in ready:
        if mine and d["serial"] == mine:
            return d
    if len(ready) == 1:
        return ready[0]
    if not required:
        return None
    sick = [d for d in found if d["state"] != "device"]
    if not ready and sick:
        d = sick[0]
        die("%s: %s" % (d["model"] or d["serial"], d["state_reason"] or d["state"]), "device_" + d["state"].replace(" ", "_"))
    if not ready:
        die("no phone connected: plug it in with a cable, turn on USB debugging (Settings > About phone > tap Build number "
            "seven times > Developer options) and accept the prompt on the phone, or use wireless debugging (phone.py pair)", "no_device")
    die("%d phones connected: choose one (--serial %s)" % (len(ready), " or --serial ".join(d["serial"] for d in ready)), "many_devices")


# ---- adb, in plain words ----------------------------------------------------------------------------------------------

ADB_ERRORS = [
    ("INSTALL_FAILED_UPDATE_INCOMPATIBLE", "The app on the phone was signed with another key, so it cannot be replaced. Uninstall it on the phone first "
     "(that deletes its saves and settings), or build with the key that signed it"),
    ("INSTALL_FAILED_VERSION_DOWNGRADE", "The phone has a newer version of the app. Uninstall it first (that deletes its saves), or build the newer source"),
    ("INSTALL_FAILED_INSUFFICIENT_STORAGE", "The phone is out of storage: free some space (the app needs about 150 MB, the game library 250 MB more)"),
    ("INSTALL_FAILED_OLDER_SDK", "This Android version is too old for the app (it needs Android 13 or newer)"),
    ("INSTALL_FAILED_MISSING_FEATURE", "This phone lacks something the app requires (Vulkan 1.3): it cannot run the game"),
    ("INSTALL_FAILED_NO_MATCHING_ABIS", "This phone's processor is not arm64: the game cannot run on it"),
    ("INSTALL_FAILED_USER_RESTRICTED", "The phone refused the install: turn on 'Install via USB' in Developer options and accept any prompt on the screen"),
    ("INSTALL_FAILED_ABORTED", "The install was cancelled on the phone (an Install prompt was declined)"),
    ("INSTALL_FAILED_VERIFICATION", "Play Protect or the phone's verifier stopped the install: choose Install anyway if it asks (the app is one you built yourself)"),
    ("INSTALL_FAILED_INVALID_APK", "The phone does not accept this file as an app: build it again (python3 tools/android.py apk)"),
    ("no devices/emulators found", "No phone is connected: plug it in and turn on USB debugging"),
    ("unauthorized", "The phone has not allowed this computer: unlock it and tap Allow on the USB debugging prompt"),
    ("more than one device", "More than one phone is connected: choose one (--serial)"),
    ("device offline", "The phone is offline: unplug the cable and plug it in again"),
    ("No space left on device", "The phone is out of storage space: free some (the game library is about 250 MB)"),
    ("Read-only file system", "The phone's storage is read-only right now: restart the phone"),
    ("Permission denied", "The phone does not let adb write there: unlock it, accept the USB prompt, then try again"),
    ("No such file or directory", "A folder on the phone does not exist: open the app once, then try again"),
    ("failed to authenticate", "The pairing code was wrong or has expired: open 'Pair device with pairing code' on the phone again for a new one"),
    ("failed to connect", "Could not reach the phone: both must be on the same Wi-Fi, and the address is the one on the Wireless debugging screen"),
    ("Connection refused", "The phone refused the connection: turn Wireless debugging off and on, and use the new address"),
]


def human_adb_error(text):
    for needle, message in ADB_ERRORS:
        if needle.lower() in (text or "").lower():
            return message
    return ""


def adb_run(cmd, what, code="adb_failed"):
    """Runs an adb command, showing its output; stops with a plain-words message (and adb's last line) on failure."""
    print("[phone] " + " ".join(cmd), flush=True)
    r = subprocess.run(cmd, capture_output=True, text=True)
    text = (r.stdout or "") + (r.stderr or "")
    if text.strip():
        print(text.rstrip(), flush=True)
    if r.returncode != 0 or "Failure [" in text:
        die("%s failed. %s" % (what, human_adb_error(text) or "adb said: " + (text.strip().splitlines() or ["nothing"])[-1]), code)
    return text


def free_kb(serial, path):
    r = _adb(["shell", "df -k %s" % path], serial)
    if not r or r.returncode != 0:
        return None
    for cols in [l.split() for l in r.stdout.strip().splitlines() if l.strip()][1:]:
        if len(cols) > 3 and cols[3].isdecimal():
            return int(cols[3])
    return None


def pushed_name(game):
    return "libvcs_game-%s.so.gz" % game


def push_library(d, src, game, remove=False):
    """The game library to the phone's Download folder (where the app's file picker finds it). Checks the room first, copies
    under a .part name, renames, and checks the size. `remove`: delete the copy again (the app has its own after importing)."""
    adb, serial = adb_path(), d["serial"]
    if not adb:
        die("adb not found: python3 tools/android.py setup fetches it", "no_adb")
    dst = "/sdcard/Download/" + pushed_name(game)
    if remove:
        adb_run([adb, "-s", serial, "shell", "rm -f %s %s.part" % (dst, dst)], "Removing the library copy")
        print("[phone] removed the copy from the phone's Download folder (the app keeps its own, imported copy)")
        return dst
    size = os.path.getsize(src)
    need_kb = int(size * 1.1) // 1024
    sd = free_kb(serial, "/sdcard")
    if sd is not None and sd < need_kb * 2:  # the copy here, and the app's own inside
        die("not enough room on the phone: %d MB free, about %d MB needed (the library, twice). Free some space and try again"
            % (sd // 1024, need_kb * 2 // 1024), "no_space")
    adb_run([adb, "-s", serial, "push", src, dst + ".part"], "Copying the game library")
    adb_run([adb, "-s", serial, "shell", "mv %s.part %s" % (dst, dst)], "Finishing the copy")
    r = _adb(["shell", "stat -c %%s %s" % dst], serial)
    got = r.stdout.strip() if r and r.returncode == 0 else ""
    if got.isdecimal() and int(got) != size:
        die("the copy on the phone is %s bytes, the library is %d: the transfer was cut short, try again" % (got, size), "push_incomplete")
    print("[phone] copied to %s. In the app: Disc > Import game library, pick that file." % dst)
    return dst


# ---- commands -----------------------------------------------------------------------------------------------------------

def status(apk_path=None, game="vcs"):
    h = preflight.Host()
    sdk = android_env.find_sdk()
    import android_doctor
    ndk = android_doctor.sdk_package_present(sdk, "ndk;" + pins.NDK_VERSION)
    cmake = android_doctor.sdk_package_present(sdk, "cmake;" + pins.CMAKE_VERSION)
    java_path, major = android_env.java()
    java = {"ok": bool(java_path) and major >= pins.JDK_MAJOR, "path": java_path or "", "version": "Java %d" % major if java_path else ""}
    gl = preflight.find_glslang(h, ROOT) or ""
    missing = []
    if not java["ok"]:
        missing.append("jdk")
    if not sdk:
        missing.append("sdk")
    else:
        missing += [n for n, ok in (("ndk", ndk), ("cmake", cmake)) if not ok]
    if not adb_path():
        missing.append("adb")
    if not gl:
        missing.append("glslang")
    return {"sdk": sdk or "", "sdkmanager": android_env.sdkmanager(sdk) or "", "ndk": ndk, "cmake": cmake, "java": java,
            "glslang": gl, "adb": adb_path() or "", "apk": apk_info(apk_path),
            "pack": {g: pack_info(g) for g in GAMES}, "missing": missing, "out": APK_DIR, "devices": devices()}


def install(serial, apk_only, pack_only, dry_run, apk_path=None, game="vcs"):
    apk, pack = apk_info(apk_path), pack_info(game)
    want_apk = not pack_only
    want_pack = not apk_only and pack["present"]  # the library is optional: a player without one installs the app alone
    if pack_only and not pack["present"]:
        die("no game library yet (%s): python3 tools/android.py build-game --game %s first" % (pack["path"], game), "no_pack")
    if want_apk and not apk["present"]:
        die("no app yet (%s): build it first (python3 tools/android.py apk)" % apk["path"], "no_apk")
    d = pick_device(serial)
    adb = adb_path()
    if not adb:
        die("adb not found: python3 tools/android.py setup fetches it", "no_adb")
    verdict = d.get("verdict") or {}
    print("[phone] %s (Android %s%s): %s" % (d["model"] or d["serial"], d["android"] or "?", ", " + d["gpu"] if d["gpu"] else "", verdict.get("text", "")))
    if want_apk and not verdict.get("ok", True):
        die("this phone cannot run the app: " + verdict["text"], "device_unsupported")
    cmds = []
    if want_apk:
        # --user 0: the phone's own user, never a work profile (Island / Shelter) that also takes installs
        cmds.append([adb, "-s", d["serial"], "install", "-r", "--user", "0", apk["path"]])
    if want_pack:
        cmds.append(["push", pack["path"], "/sdcard/Download/" + pushed_name(game)])
    if dry_run:
        for c in cmds:
            print("[phone] would run: " + " ".join(c))
        event(result="dry_run", device=d, commands=cmds)
        return 0
    event(stage="install", title="Installing the app")
    if want_apk:
        adb_run(cmds[0], "Installing the app")
    if want_pack:
        event(stage="library", title="Copying the game library")
        push_library(d, pack["path"], game)
    event(result="ok", device=d, commands=cmds, library=bool(want_pack))
    print("[phone] done: open the app on the phone%s" % ("; import the game library there (Disc > Import game library)" if want_pack else
          " (no game library of yours was found here: build one with python3 tools/android.py build-game)"))
    return 0


def copy_to(folder, game="vcs"):
    copied = []
    try:
        os.makedirs(folder, exist_ok=True)
        for info in (apk_info(), pack_info(game)):
            if info["present"]:
                dst = os.path.join(folder, os.path.basename(info["path"]) if info["path"].endswith(".apk") else pushed_name(game))
                shutil.copy2(info["path"], dst)
                copied.append(dst)
    except OSError as e:  # a folder that cannot be written: a plain message, not a traceback
        die("cannot copy to %s: %s" % (folder, e.strerror or e), "adb_failed")
    if not copied:
        die("nothing to copy yet: build the app first (python3 tools/android.py apk)", "no_apk")
    for c in copied:
        print("[phone] copied " + c)
    print("[phone] open the .apk on the phone to install it (allow 'install unknown apps' for the file manager when asked). "
          "The game library is made from your disc: keep that folder private")
    event(result="ok", copied=copied)
    return copied


def pair(address, code):
    adb = adb_path() or die("adb not found: python3 tools/android.py setup fetches it", "no_adb")
    adb_run([adb, "pair", address, code], "Pairing")
    event(result="ok", paired=address)


def connect(address):
    adb = adb_path() or die("adb not found: python3 tools/android.py setup fetches it", "no_adb")
    text = adb_run([adb, "connect", address], "Connecting")
    if "connected to" not in text and "already connected" not in text:
        die("Connecting failed. %s" % (human_adb_error(text) or "adb said: " + text.strip()), "adb_failed")
    event(result="ok", connected=address)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--progress", choices=("text", "json"), default="text")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("status")
    s.add_argument("--json", action="store_true")
    s.add_argument("--apk")
    d = sub.add_parser("devices")
    d.add_argument("--json", action="store_true")
    i = sub.add_parser("install")
    i.add_argument("--serial")
    i.add_argument("--apk-only", action="store_true")
    i.add_argument("--pack-only", action="store_true")
    i.add_argument("--dry-run", action="store_true")
    i.add_argument("--apk")
    i.add_argument("--game", choices=GAMES, default="vcs")
    c = sub.add_parser("copy-to")
    c.add_argument("folder")
    c.add_argument("--game", choices=GAMES, default="vcs")
    lg = sub.add_parser("log")
    lg.add_argument("--serial")
    op = sub.add_parser("open")
    op.add_argument("--serial")
    sl = sub.add_parser("select")
    sl.add_argument("--id")
    sl.add_argument("--name", default="")
    sl.add_argument("--clear", action="store_true")
    sl.add_argument("--json", action="store_true")
    se = sub.add_parser("selected")
    se.add_argument("--json", action="store_true")
    pr = sub.add_parser("pair")
    pr.add_argument("address")
    pr.add_argument("code")
    cn = sub.add_parser("connect")
    cn.add_argument("address")
    a = ap.parse_args(argv)
    if a.progress == "json":
        os.environ["VCS_PROGRESS"] = "json"
    if a.cmd == "open":
        d = pick_device(a.serial)
        # `am start` (not monkey: some phones' monkey rejects --user, e.g. a Honor on Android 17, and then "open" said the app was missing)
        r = _adb(["shell", "am", "start", "--user", "0", "-a", "android.intent.action.MAIN", "-c", "android.intent.category.LAUNCHER",
                  "-n", APP_ID + "/io.github.batinium.vcsrecomp.LauncherActivity"], d["serial"], timeout=30)
        out = (r.stdout + r.stderr) if r else ""
        if not r or r.returncode != 0 or "Error" in out or "does not exist" in out:
            die("the app is not on the phone yet: install it first" if r and ("does not exist" in out or "Unable to resolve" in out or "Error type 3" in out)
                else "the phone would not start the app: %s" % (out.strip().splitlines() or ["adb failed"])[-1], "no_app")
        print("[phone] started the app on %s" % (d["model"] or d["serial"]))
        event(result="ok", device=d)
    elif a.cmd == "select":
        if not a.clear and not a.id:
            die("select needs --id (or --clear)", "usage")
        cur = select(None if a.clear else a.id, a.name)
        event(result="ok", selected=cur)
        print(json.dumps(cur) if a.json else "android: %s" % (cur["android"] or {}).get("name", "none"))
    elif a.cmd == "selected":
        cur = selected()
        if cur.get("android"):
            cur["android"]["present"] = any(x["serial"] == cur["android"]["id"] and x["state"] == "device" for x in devices())
        print(json.dumps(cur) if a.json else "android: %s" % (cur["android"] or {}).get("name", "none"))
    elif a.cmd == "status":
        st = status(a.apk)
        event(result="ok", **st)
        if a.json:
            print(json.dumps(st))
        else:
            print("sdk        %s (NDK %s, CMake %s)" % (st["sdk"] or "missing", "ok" if st["ndk"] else "missing", "ok" if st["cmake"] else "missing"))
            print("jdk        %s" % ("ok" if st["java"]["ok"] else "missing (17+)"))
            print("adb        %s" % (st["adb"] or "missing"))
            print("glslang    %s" % (st["glslang"] or "missing"))
            print("app        %s" % (st["apk"]["path"] if st["apk"]["present"] else "not built (python3 tools/android.py apk)"))
            for g in GAMES:
                print("library    %s: %s" % (g, st["pack"][g]["path"] if st["pack"][g]["present"] else "none"))
            for dv in st["devices"]:
                print("phone      %s %s Android %s %s" % (dv["serial"], dv["model"], dv["android"], dv["gpu"]))
    elif a.cmd == "devices":
        ds = devices()
        print(json.dumps(ds) if a.json else "\n".join("%s %s %s" % (x["serial"], x["model"], x["state"]) for x in ds) or "none")
    elif a.cmd == "install":
        sys.exit(install(a.serial, a.apk_only, a.pack_only, a.dry_run, a.apk, a.game))
    elif a.cmd == "copy-to":
        copy_to(a.folder, a.game)
    elif a.cmd == "pair":
        pair(a.address, a.code)
    elif a.cmd == "connect":
        connect(a.address)
    elif a.cmd == "log":
        adb = adb_path() or die("adb not found", "no_adb")
        subprocess.run([adb, "-s", pick_device(a.serial)["serial"], "logcat", "-v", "time", "-s", "vcs", "SDL", "SDL/APP", "AndroidRuntime", "DEBUG"])


if __name__ == "__main__":
    main()
