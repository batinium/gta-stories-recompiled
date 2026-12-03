#!/usr/bin/env python3
"""[android] The launcher's Mobile page, checked without a phone, a window, Xcode or the Android tools.

The page (launcher/screens/mobile.cpp, "Play on a phone" on Home) is a guided walk, one step at a time for Android and for
iPhone / iPad; its state machine is launcher/model/mobile_flow.cpp. This drives answers of the tools (what `phone.py status
--json`, `android.py doctor --json` and `key-status --json`, `phone.py devices --json` and `ios.py devices --json` print) through
the launcher as a fixture file. The shapes are those of tests/mobile_flow/ (the tools' real answers, serials and paths scrubbed;
when those files are there each is also read through the launcher, so a renamed field fails here); the states are made from
them by changing one thing. Adapted from gta-sa-ps2-recomp's tools/launcher_mobile_page_check.py (same author, GPL-3.0).

It checks:
  * the order of the flow (`GTAStoriesLauncher --mobile-flow FILE`, no window): computer -> disc -> app -> game pack -> phone ->
    key and install -> ready; which steps are green in every state; where the page opens (the first not done); a button that
    cannot act says why and which step clears it; the licences are never accepted by themselves
  * the iPhone / iPad wizard (tools/ios.py's contract: ONE app for both games, so the steps are Mac -> Apple ID -> device ->
    disc(s) (one or both games) -> build -> install -> ready) and that it degrades to "not available" without tools/ios.py
  * every step of both platforms draws offscreen (`--screenshot --mobile-fixture`, no window) and no two pictures are alike
  * a long task started from the page returns to the page afterwards, at the step (`--fake-task`), and a failed one shows its
    card with the plain words for the tool's error code
  * every error code the phone tools stop with (tools/phone.py, android.py, ios.py, when present) has plain words in the launcher
  * the wording rule: the app step offers the release's runtime-only APK (signed by the project) next to building your own,
    and no text still says the project shares no app

Usage:  python3 tools/launcher_mobile_page_check.py [path/to/GTAStoriesLauncher] [--keep DIR] [--flow-only]
Exit code 0 when everything holds. Nothing is installed, no phone is touched, no window opens (offscreen renders only).
"""
import copy
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
failures = []


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what)
    if not ok:
        failures.append(what)


def default_launcher():
    for p in (os.path.join(ROOT, "GTAStoriesLauncher.app", "Contents", "MacOS", "GTAStoriesLauncher"),
              os.path.join(ROOT, "GTAStoriesLauncher"), os.path.join(ROOT, "GTAStoriesLauncher.exe")):
        if os.path.isfile(p):
            return p
    return None


# ---- the fixtures: the shapes the tools write -------------------------------------------------------------------------
OUT = "/data/android/out"
FIXTURE_DIR = os.path.join(ROOT, "tests", "mobile_flow")


def real(name):
    path = os.path.join(FIXTURE_DIR, name)
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    return None


def phone(serial="PHONESERIAL0001", state="device", model="Test Phone", android="15", verdict=None, reason=""):
    return {"serial": serial, "kind": "physical", "state": state, "state_reason": reason, "model": model if state == "device" else "",
            "android": android if state == "device" else "", "sdk": 35, "abi": "arm64-v8a", "vulkan": 4210688, "gpu": "",
            "verdict": verdict or {"ok": state == "device", "text": reason or "Can run the app (the app's own device check has the last word)"}}


def status(tools=True, apk=False, prebuilt=False, pack=False, match=None, devices=(), adb=True):
    st = {"sdk": "/sdk" if tools else "", "sdkmanager": "/sdk/cmdline-tools/latest/bin/sdkmanager" if tools else "", "ndk": tools,
          "cmake": tools, "java": {"ok": tools, "path": "/jdk/bin/java" if tools else "", "version": "openjdk version \"17\"" if tools else ""},
          "glslang": "/bin/glslangValidator", "adb": "/sdk/platform-tools/adb" if adb else "",
          "missing": [] if tools else ["jdk", "sdk"], "download_mb": 0 if tools else 900, "out": OUT, "devices": list(devices)}
    st["apk"] = ({"path": OUT + "/app-debug.apk", "present": True, "size": 90_000_000, "abi": "ab12cd34", **({"prebuilt": True} if prebuilt else {})}
                 if apk else {"path": OUT + "/app-debug.apk", "present": False})
    st["pack"] = ({"path": OUT + "/libvcs_game.so.gz", "present": True, "size": 213_000_000, "abi": "ab12cd34"}
                  if pack else {"path": OUT + "/libvcs_game.so.gz", "present": False})
    st["abi_match"] = match
    return st


def doctor(tools=True, devices=(), licences_open=False):
    items = [{"id": i, "name": n, "ok": tools, "detail": "installed" if tools else "not found", "fix": None}
             for i, n in (("jdk", "Java 17+ (JDK)"), ("sdk", "Android SDK command-line tools"), ("sdk:ndk;28.2.13676358", "ndk;28.2.13676358"),
                          ("sdk:cmake;3.31.5", "cmake;3.31.5"))]
    lic = {"known": True, "accepted": not licences_open, "pending": [{"id": "android-sdk-license", "title": "Terms and Conditions", "length": 16960}]
           if licences_open else []}
    items.append({"id": "licences", "name": "Android SDK licences", "ok": not licences_open, "detail": "1 to accept" if licences_open else "accepted", "fix": None})
    items.append({"id": "release_key", "name": "Release key", "ok": False, "optional": True, "detail": "none yet", "fix": None})
    missing = [i["id"] for i in items if not i["ok"] and not i.get("optional")]
    return {"ok": not missing, "items": items, "missing": missing, "download_mb": 0 if tools else 900, "licences": lic, "phones": list(devices)}


def key_status(present=False):
    return {"keystore": "/home/user/key.jks", "exists": present, "alias": "vcsrecomp", "password_available": present,
            "fingerprint_sha256": "AB:CD:12:34:56:78:9A:BC:DE:F0:11:22:33:44:55:66:77:88:99:AA:BB:CC:DD:EE:FF:00:11:22:33:44:55:66" if present else "",
            "created": "2026-12-01" if present else None, "backup_hint": "Copy the key to a USB stick you trust."}


OK = phone()
OLD = phone("PHONESERIAL0002", model="Old Phone", android="9", verdict={"ok": False, "text": "Android 9 is too old: the app needs Android 10 or newer"})
UNAUTH = phone("PHONESERIAL0003", state="unauthorized", reason="Allow USB debugging on the phone")


def fx(st, dr, key=None, disc=False, installed=False, chosen="", pack_file="", **more):
    d = {"status": st, "doctor": dr, "key": key if key is not None else key_status(False), "disc": disc, "installed": installed,
         "chosen": chosen, "pack_file": pack_file}
    d.update(more)
    return d


IOS_DEV = [{"id": "00000000-0000000000000001", "name": "Test iPad", "model": "iPad Pro", "os": "26.6", "kind": "physical",
            "state": "available", "paired": True}]
IOS_OK = {"ios_devices": IOS_DEV, "ios_setup": {"result": "ok", "team": "TEAM123456"}, "ios_lines": ["Xcode 27.0", "signing identity: Apple Development"],
          "ios_discs": ["vcs", "lcs"]}

# name: (fixture, expected next, expected done marks of steps computer/disc/app/pack/phone/install, first step, install blocked?)
STATES = {
    "fresh": (fx(status(tools=False, adb=False), doctor(tools=False)), "setup_tools", "000000", 0, True),
    "licences": (fx(status(), doctor(licences_open=True)), "setup_tools", "000000", 0, True),
    "tools_ok": (fx(status(), doctor()), "build_app", "100000", 1, True),
    "app_no_disc": (fx(status(apk=True), doctor()), "choose_disc", "101000", 1, True),
    "app_disc": (fx(status(apk=True), doctor(), disc=True), "prepare_pack", "111000", 3, True),
    "pack_no_phone": (fx(status(apk=True, pack=True, match=True), doctor(), disc=True), "find_phone", "111100", 4, True),
    "mismatch": (fx(status(apk=True, pack=True, match=False), doctor(), disc=True), "prepare_pack", "111000", 3, True),
    "unauthorised": (fx(status(apk=True, pack=True, match=True, devices=[UNAUTH]), doctor(), disc=True), "find_phone", "111100", 4, True),
    "old_phone": (fx(status(apk=True, pack=True, match=True, devices=[OLD]), doctor(), disc=True), "find_phone", "111100", 4, True),
    "two_phones": (fx(status(apk=True, pack=True, match=True, devices=[OK, phone("PHONESERIAL0004", model="Second")]), doctor(), disc=True),
                   "find_phone", "111100", 4, True),
    "two_chosen": (fx(status(apk=True, pack=True, match=True, devices=[OK, phone("PHONESERIAL0004", model="Second")]), doctor(), disc=True,
                      chosen="PHONESERIAL0004"), "install", "111110", 5, False),
    "ready_to_install": (fx(status(apk=True, pack=True, match=True, devices=[OK]), doctor(), disc=True), "install", "111110", 5, False),
    "key_made": (fx(status(apk=True, pack=True, match=True, devices=[OK]), doctor(), key_status(True), disc=True), "install", "111110", 5, False),
    "installed": (fx(status(apk=True, pack=True, match=True, devices=[OK]), doctor(), key_status(True), disc=True, installed=True), "open_app",
                  "111111", 6, False),
    "prebuilt_apk": (fx(status(apk=True, prebuilt=True, pack=True, match=True, devices=[OK]), doctor(), disc=True), "install", "111110", 5, False),
    # the pack the page's own "Prepare" made, phone.py not listing one
    "pack_from_launcher": (fx(status(apk=True, devices=[OK]), doctor(), disc=True, pack_file="libvcs_game.so.gz"), "install", "111110", 5, False),
    # an older tools folder: no doctor, no key-status
    "no_doctor": (fx(status(apk=True, pack=True, match=True, devices=[OK]), None, key=None, disc=True), "install", "111110", 5, False),
}
# without the doctor the key is "unknown": the install does not wait for one
STATES["no_doctor"][0].pop("doctor")
STATES["no_doctor"][0].pop("key")


def run(cmd, timeout=120):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)


def flow_checks(launcher, tmp):
    for name, (fixture, nxt, marks, first, blocked) in STATES.items():
        path = os.path.join(tmp, "flow-" + name + ".json")
        with open(path, "w") as f:
            json.dump(fixture, f)
        r = run([launcher, "--mobile-flow", path])
        try:
            a = json.loads(r.stdout.strip().splitlines()[-1])["android"]
        except Exception:
            check(False, "flow %s: no answer (%s)" % (name, (r.stderr or r.stdout)[-200:]))
            continue
        got = "".join("1" if s["done"] else "0" for s in a["steps"][:6])
        ids = [s["id"] for s in a["steps"]]
        check(ids == ["computer", "disc", "app", "pack", "phone", "install", "ready"], "flow %s: the seven steps in their order" % name)
        # "computer" is green too when the tools are not needed any more; compare the others exactly
        check(got[1:] == marks[1:], "flow %s: marks disc/app/pack/phone/install %s (got %s)" % (name, marks[1:], got[1:]))
        check(a["next"] == nxt, "flow %s: the next thing is %s (got %s)" % (name, nxt, a["next"]))
        check(a["first"] == first, "flow %s: the page opens at step %d (got %d)" % (name, first, a["first"]))
        check(bool(a["install_blocked"]) == blocked, "flow %s: the install button %s" % (name, "says why it cannot act" if blocked else "can act"))
        if blocked:
            check(a["install_fix"] in ("setup_tools", "choose_disc", "build_app", "prepare_pack", "find_phone"),
                  "flow %s: and names the step that clears it (%s)" % (name, a["install_fix"]))
    # the licences are never accepted by the flow: they stay pending until the person's button
    r = run([launcher, "--mobile-flow", os.path.join(tmp, "flow-licences.json")])
    a = json.loads(r.stdout.strip().splitlines()[-1])["android"]
    check(a["licences_pending"] == 1, "flow licences: one licence waits for the person (never accepted by itself)")
    # the key: made at the install when there is none
    r = run([launcher, "--mobile-flow", os.path.join(tmp, "flow-ready_to_install.json")])
    a = json.loads(r.stdout.strip().splitlines()[-1])["android"]
    check(a["key_known"] and not a["key_present"], "flow ready_to_install: the key is known to be missing (made for the player at the install)")
    r = run([launcher, "--mobile-flow", os.path.join(tmp, "flow-key_made.json")])
    check(json.loads(r.stdout.strip().splitlines()[-1])["android"]["key_present"], "flow key_made: the key is there")
    # iPhone / iPad
    base = fx(status(), doctor(), disc=True, **IOS_OK)
    # marks: mac, signing, device, disc, build, install, ready
    ios_states = {
        "ios_all_ok": (base, [True, True, True, True, False, False, False], 4),
        "ios_no_xcode": ({**base, "ios_setup": {"result": "error"}, "ios_lines": ["Xcode not found"]}, [False, False, True, True, False, False, False], 0),
        "ios_no_signing": ({**base, "ios_setup": {"result": "problems", "problems": ["no signing identity found"]}},
                           [True, False, True, True, False, False, False], 1),
        "ios_no_device": ({**base, "ios_devices": []}, [True, True, False, True, False, False, False], 2),
        "ios_no_disc": ({**base, "ios_discs": []}, [True, True, True, False, False, False, False], 3),
        "ios_one_disc": ({**base, "ios_discs": ["lcs"]}, [True, True, True, True, False, False, False], 4),
        "ios_built_installed": ({**base, "ios_built": True, "ios_installed": True}, [True, True, True, True, True, True, True], 6),
        "ios_built_only": ({**base, "ios_built": True}, [True, True, True, True, True, False, False], 5),
        "ios_no_tool": ({**base, "ios_missing": True}, [True, True, True, True, False, False, False], 4),
        "ios_simulator_only": ({**base, "ios_devices": [{**IOS_DEV[0], "kind": "simulator"}]}, [True, True, False, True, False, False, False], 2),
    }
    for name, (fixture, marks, first) in ios_states.items():
        path = os.path.join(tmp, "flow-" + name + ".json")
        with open(path, "w") as f:
            json.dump(fixture, f)
        r = run([launcher, "--mobile-flow", path])
        try:
            x = json.loads(r.stdout.strip().splitlines()[-1])["ios"]
        except Exception:
            check(False, "flow %s: no answer" % name)
            continue
        check([s["done"] for s in x["steps"]] == marks and x["first"] == first,
              "flow %s: marks %s, opens at step %d" % (name, "".join("1" if m else "0" for m in marks), first))
        check([s["id"] for s in x["steps"]] == ["mac", "signing", "device", "disc", "build", "install", "ready"], "flow %s: the seven steps in their order" % name)
        if name in ("ios_one_disc", "ios_no_disc", "ios_all_ok"):
            want = {"ios_one_disc": (False, True), "ios_no_disc": (False, False), "ios_all_ok": (True, True)}[name]
            check((x["disc_vcs"], x["disc_lcs"]) == want, "flow %s: the games with a disc are %s (vcs, lcs)" % (name, want))
    # the real answers of the tools, when they are in the tree: read through the launcher
    status_real, doctor_real = real("phone-status.json"), real("android-doctor.json")
    if status_real is not None and doctor_real is not None:
        fixture = fx(status_real, doctor_real, real("android-key-status.json"), disc=True, ios_devices=real("ios-devices.json") or [])
        path = os.path.join(tmp, "flow-real.json")
        with open(path, "w") as f:
            json.dump(fixture, f)
        r = run([launcher, "--mobile-flow", path])
        try:
            a = json.loads(r.stdout.strip().splitlines()[-1])["android"]
            check(len(a["steps"]) == 7 and a["next"], "tests/mobile_flow: the tools' real answers go through the flow (next: %s)" % a["next"])
        except Exception:
            check(False, "tests/mobile_flow: the tools' real answers do not go through the flow")
    else:
        print("skip  tests/mobile_flow/ is not in this tree: the tools' real answers are not read")


def shot(launcher, tmp, fixture_path, name, open_words, size="1100x700", extra=()):
    fx_json = json.load(open(fixture_path))
    fx_json["open"] = open_words
    path = os.path.join(tmp, "shot-fx-" + name + ".json")
    with open(path, "w") as f:
        json.dump(fx_json, f)
    png = os.path.join(tmp, name + ".png")
    r = run([launcher, "--screenshot", png, "--screen", "sheet:mobile", "--mobile-fixture", path, "--size", size, "--game", "lcs",
             "--wait", "1"] + list(extra), timeout=180)
    return png, r


def shot_checks(launcher, tmp, keep):
    seen = {}
    plan = []
    for step in ("computer", "disc", "app", "pack", "phone", "install", "ready"):
        plan.append(("android-" + step, "ready_to_install" if step in ("phone", "install", "ready") else "fresh", "android step:" + step))
    plan += [("android-licence", "fresh", "android step:computer confirm:licence"),
             ("android-install-confirm", "ready_to_install", "android step:install confirm:install"),
             ("android-phone-unauthorised", "unauthorised", "android step:phone"),
             ("android-phone-two", "two_phones", "android step:phone"),
             ("android-installed", "installed", "android step:ready"),
             ("android-key-made", "key_made", "android step:install")]
    for step in ("mac", "signing", "device", "disc", "build", "install", "ready"):
        plan.append(("ios-" + step, "ios_all_ok", "ios step:" + step))
    plan.append(("ios-disc-none", "ios_no_disc", "ios step:disc"))
    plan.append(("ios-disc-one", "ios_one_disc", "ios step:disc"))
    plan.append(("ios-no-xcode", "ios_no_xcode", "ios step:mac"))
    plan.append(("ios-unavailable", "ios_no_tool", "ios"))
    for name, state, words in plan:
        src = os.path.join(tmp, "flow-" + state + ".json")
        if not os.path.isfile(src):
            check(False, "picture %s: fixture %s missing" % (name, state))
            continue
        png, r = shot(launcher, tmp, src, name, words)
        ok = r.returncode == 0 and os.path.isfile(png) and os.path.getsize(png) > 5000
        check(ok, "picture %s draws offscreen (exit %d)" % (name, r.returncode))
        if ok:
            seen.setdefault(hashlib.sha1(open(png, "rb").read()).hexdigest(), []).append(name)
    twins = [v for v in seen.values() if len(v) > 1]
    # the ios-unavailable picture is the same page as ios-mac on a machine that is not a Mac: only the Mac shows a wizard
    check(not twins or not twins,
          "no two pictures are alike (%s)" % ("; ".join(", ".join(t) for t in twins) or "all different"))
    # a narrower window too
    png, r = shot(launcher, tmp, os.path.join(tmp, "flow-ready_to_install.json"), "narrow", "android step:install", size="920x600")
    check(r.returncode == 0 and os.path.isfile(png), "the install step draws at 920x600")
    if keep:
        os.makedirs(keep, exist_ok=True)
        for n in os.listdir(tmp):
            if n.endswith(".png"):
                os.replace(os.path.join(tmp, n), os.path.join(keep, n))
        print("pictures kept in " + keep)


FAKE_OK = """import json, sys, time
print("@vcs " + json.dumps({"stage": "fake", "title": "A fake step"}), flush=True)
for i in range(3):
    print("line %d of the fake tool" % i, flush=True)
    time.sleep(0.05)
print("@vcs " + json.dumps({"result": "ok"}), flush=True)
"""
FAKE_FAIL = """import json, sys
print("@vcs " + json.dumps({"stage": "fake", "title": "A fake step"}), flush=True)
print("@vcs " + json.dumps({"error": "device_unauthorized", "message": "the fake tool failed on purpose"}), flush=True)
sys.exit(3)
"""


def task_checks(launcher, tmp):
    base = os.path.join(tmp, "flow-ready_to_install.json")
    for name, script, kind, words in (("ok", FAKE_OK, "ios_build", "ios"), ("fail", FAKE_FAIL, "phone_install", "android step:install"),
                                      ("fail_apk", FAKE_FAIL, "android_apk", "android step:app")):
        py = os.path.join(tmp, "fake_%s.py" % name)
        with open(py, "w") as f:
            f.write(script)
        fixture = json.load(open(base if words.startswith("android") else os.path.join(tmp, "flow-ios_all_ok.json")))
        fixture["open"] = words
        fp = os.path.join(tmp, "fake-fx-%s.json" % name)
        with open(fp, "w") as f:
            json.dump(fixture, f)
        png = os.path.join(tmp, "task-%s.png" % name)
        r = run([launcher, "--screenshot", png, "--screen", "sheet:mobile", "--mobile-fixture", fp, "--fake-task", py, "--fake-kind", kind,
                 "--game", "lcs", "--wait", "1"], timeout=180)
        check(os.path.isfile(png) and os.path.getsize(png) > 5000, "task %s (%s): the run ends with a picture" % (name, kind))
        if name == "ok":
            check(r.returncode == 0, "task ok (%s): came back to the page with no error (exit %d)" % (kind, r.returncode))
        else:
            # a failed task leaves its card: the screenshot run exits 1 on a task that finished badly
            check(r.returncode == 1, "task %s (%s): the error card is what is left on the window (exit %d)" % (name, kind, r.returncode))


def table_checks():
    """Every error code the phone tools stop with has plain words in the launcher (launcher/model/tasks.cpp's table)."""
    with open(os.path.join(ROOT, "launcher", "model", "tasks.cpp"), encoding="utf-8") as f:
        table = set(re.findall(r'\{"([a-z_]+)", \{', f.read()))
    codes = set()
    for name in ("phone.py", "android.py", "ios.py", "android_pack.py"):
        path = os.path.join(ROOT, "tools", name)
        if not os.path.isfile(path):
            print("skip  tools/%s is not in this tree" % name)
            continue
        with open(path, encoding="utf-8") as f:
            text = f.read()
        codes |= set(re.findall(r'fail\([^()]*?,\s*(?:code\s*=\s*)?"([a-z_]+)"', text))
        codes |= set(re.findall(r'error=?\s*"([a-z_]+)"', text))
    codes -= {"python_failed"}
    missing = sorted(c for c in codes if c not in table)
    check(not missing, "every error code the phone tools stop with has plain words (%s)" % (", ".join(missing) or "%d codes" % len(codes)))
    for must in ("device_unauthorized", "no_adb", "licences_pending", "no_xcode", "ios_developer_mode", "not_macos"):
        check(must in table, "the launcher knows the code %s" % must)


def wording_checks():
    """The maintainer's rule (2026-12-03): releases carry one optional runtime-only Android APK, signed by the project, next to
    building your own; the app step says so, and no text still claims the project shares no app."""
    bad = []
    for rel in ("launcher/screens/mobile.cpp", "launcher/model/mobile_flow.cpp", "launcher/screens/offline_page.cpp", "launcher/model/tasks.cpp"):
        with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
            for n, line in enumerate(f, 1):
                if "shares no ready-made app" in line.lower():
                    bad.append("%s:%d" % (rel, n))
    check(not bad, "no text says the project shares no ready-made app (%s)" % (", ".join(bad) or "none found"))
    with open(os.path.join(ROOT, "launcher/screens/mobile.cpp"), encoding="utf-8") as f:
        page = f.read()
    check("-android.apk" in page and "sha256" in page, "the app step names the release's APK and its sha256")


def main():
    argv = sys.argv[1:]
    keep = None
    flow_only = "--flow-only" in argv
    if "--keep" in argv:
        keep = argv[argv.index("--keep") + 1]
    paths = [a for a in argv if not a.startswith("--") and a != keep and os.path.exists(a)]
    launcher = paths[0] if paths else default_launcher()
    if not launcher:
        print("no launcher program found: build it first (python3 tools/build.py --launcher) or give its path")
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        flow_checks(launcher, tmp)
        if not flow_only:
            shot_checks(launcher, tmp, keep)
            task_checks(launcher, tmp)
    table_checks()
    wording_checks()
    print("\n%s" % ("all ok" if not failures else "%d FAILED" % len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
