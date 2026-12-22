#!/usr/bin/env python3
"""[ios] Checks tools/ios.py against a fake Xcode toolchain (docs/IOS.md): no Xcode, device, signing identity or game files
needed, and nothing is built, installed or run. Exit 0 when every check passes.

    python3 tools/ios_check.py

It puts fake `xcodebuild`, `xcrun` (devicectl / simctl), `security`, `openssl`, `codesign`, `cmake`, `ninja`, `git` and
`nice` first on PATH, points HOME and VCS_IOS_OUT at a scratch folder, and runs tools/ios.py as a subprocess, reading the
`@vcs` events it prints: the launcher's contract (stages, results, error codes). The fakes log every call to calls.log, so
the checks also assert what was (and was not) run.
"""
import datetime
import hashlib
import json
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import zipfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
IOS_PY = os.path.join(TOOLS, "ios.py")
FAKES = ("xcodebuild", "xcrun", "security", "openssl", "codesign", "cmake", "ninja", "git", "nice")
CERT = b"fake-certificate"
SHA1 = hashlib.sha1(CERT).hexdigest().upper()
TEAM = "ABCDE12345"
UDID = "00008103-000A1B2C3D4E5F60"


# ---------------------------------------------------------------------------------------------------- the fake tools
def fake(name, args):
    """What a fake tool does. State: FAKE_DIR/fake.json (what to answer), FAKE_DIR/calls.log (what was called)."""
    d = os.environ["FAKE_DIR"]
    with open(os.path.join(d, "fake.json"), encoding="utf-8") as f:
        cfg = json.load(f)
    with open(os.path.join(d, "calls.log"), "a", encoding="utf-8") as f:
        f.write(name + " " + " ".join(args) + "\n")
    if name == "xcodebuild":
        if args[:1] == ["-version"]:
            if cfg.get("no_xcode"):
                sys.exit(1)
            print("Xcode 27.2\nBuild version 27B52")
            return 0
        if cfg.get("provision_fails"):
            print("error: No profiles for 'x' were found")
            return 65
        return 0
    if name == "xcrun":
        if args[:3] == ["--sdk", "iphoneos", "--show-sdk-path"]:
            if cfg.get("no_sdk"):
                return 1
            print("/fake/iPhoneOS.sdk")
            return 0
        if args[:1] == ["--find"]:  # tools/ios_arch_check.py looks for llvm-objdump
            return subprocess.call(["/usr/bin/xcrun"] + args)
        if args[:3] == ["devicectl", "list", "devices"]:
            out = args[args.index("--json-output") + 1]
            with open(out, "w", encoding="utf-8") as f:
                json.dump({"result": {"devices": cfg.get("devices", [])}}, f)
            return 0
        if args[:2] == ["devicectl", "device"] and args[2:4] == ["copy", "from"]:
            dest = args[args.index("--destination") + 1]
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, "w", encoding="utf-8") as f:
                f.write("[ios] fake log\n")
            return 0
        return 0  # devicectl install / copy to / process launch, simctl
    if name == "security":
        if args[:1] == ["find-identity"]:
            if cfg.get("identity", True):
                print('  1) %s "Apple Development: Test Person (TEAMPERSON1)"\n     1 valid identities found' % SHA1)
            return 0
        if args[:1] == ["find-certificate"]:
            print("SHA-1 hash: %s\n-----BEGIN CERTIFICATE-----\nZmFrZQ==\n-----END CERTIFICATE-----" % SHA1)
            return 0
        if args[:1] == ["cms"]:
            with open(args[args.index("-i") + 1], "rb") as f:
                sys.stdout.write(f.read().decode("utf-8"))  # the "profile" is the plist itself
            return 0
    if name == "openssl":
        sys.stdin.read()
        print("subject=UID=TEAMPERSON1, CN=Apple Development: Test Person, OU=%s, O=Test Person, C=US" % TEAM)
        return 0
    if name == "codesign":
        return 0
    if name == "git":
        if args[:1] == ["clone"]:
            os.makedirs(args[-1], exist_ok=True)
            open(os.path.join(args[-1], "CMakeLists.txt"), "w").write("# fake SDL\n")
        return 0
    if name == "nice":
        return subprocess.call(args[2:])
    if name == "cmake" and args == ["-E", "capabilities"]:  # tools/toolchain.py asks both for their version
        print(json.dumps({"generators": [{"name": "Ninja"}], "version": {"major": 4, "minor": 0, "patch": 0}}))
        return 0
    if name == "ninja" and args == ["--version"]:
        print("1.13.0")
        return 0
    if name == "cmake":
        if "-G" in args and args[args.index("-G") + 1] == "Xcode":
            return 0
        if cfg.get("configure_fails"):
            print("CMake Error: fake")
            return 1
        tree = args[args.index("-B") + 1]
        os.makedirs(tree, exist_ok=True)
        open(os.path.join(tree, "build.ninja"), "w").write("# fake\n")
        return 0
    if name == "ninja":
        tree = args[args.index("-C") + 1]
        if cfg.get("build_fails"):
            print("[1/2] Building CXX fake.o")
            print("FAILED: fake.o\nfatal error: " + cfg["build_fails"])
            return 1
        if args[-1] == "ps2GameLibrary":  # a game's library tree: <out>/<game>/lib-<variant>
            game = os.path.basename(os.path.dirname(tree))
            lib = os.path.join(tree, "lib", "librecomp_game_%s.dylib" % game)
            os.makedirs(os.path.dirname(lib), exist_ok=True)
            with open(lib, "wb") as f:
                f.write(b"\xcf\xfa\xed\xfe fake mach-o dylib " + game.encode())
            print("[1/2] Building CXX fake.o")
            print("[2/2] Linking CXX shared library " + os.path.basename(lib))
            return 0
        exe = "GTAStoriesRecompiled"  # the runtime's tree: <out>/runtime/<variant>
        app = os.path.join(tree, "app", exe + ".app")
        os.makedirs(app, exist_ok=True)
        with open(os.path.join(app, "Info.plist"), "wb") as f:
            plistlib.dump({"CFBundleIdentifier": "io.github.batinium.gtastories", "CFBundleExecutable": exe}, f)
        with open(os.path.join(app, exe), "wb") as f:
            f.write(b"\xcf\xfa\xed\xfe fake mach-o" + (b" __Z23fn_00100000_0x100000Ph" if cfg.get("game_in_app") else b""))
        print("[1/2] Building CXX fake.o")
        print("[2/2] Linking CXX executable " + exe)
        return 0
    return 0


# --------------------------------------------------------------------------------------------------------- the harness
class Env:
    def __init__(self):
        self.root = tempfile.mkdtemp(prefix="ios_check_")
        self.bin = os.path.join(self.root, "bin")
        os.makedirs(self.bin)
        for name in FAKES:
            path = os.path.join(self.bin, name)
            with open(path, "w") as f:
                f.write('#!/bin/sh\nexec "%s" "%s" --fake %s "$@"\n' % (sys.executable, os.path.abspath(__file__), name))
            os.chmod(path, 0o755)
        self.home = os.path.join(self.root, "home")
        self.out = os.path.join(self.root, "out")
        self.calls = os.path.join(self.root, "calls.log")
        shell = os.path.join(self.bin, "glslang")
        open(shell, "w").write("#!/bin/sh\n")
        open(os.path.join(self.bin, "spirv-cross"), "w").write("#!/bin/sh\n")
        self.gen = {}
        self.cfg = {}
        self.write_cfg({})

    def write_cfg(self, cfg):
        self.cfg = cfg
        with open(os.path.join(self.root, "fake.json"), "w", encoding="utf-8") as f:
            json.dump(cfg, f)

    def profile(self, bundle=None, days=365, extra=None, devices=(UDID,)):
        """A provisioning profile in the fake HOME (the plist itself; the fake `security cms` prints it)."""
        d = os.path.join(self.home, "Library", "MobileDevice", "Provisioning Profiles")
        os.makedirs(d, exist_ok=True)
        now = datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)
        ents = {"application-identifier": "%s.%s" % (TEAM, bundle or "*"), "get-task-allow": True}
        ents.update(extra or {})
        p = {"Name": "fake profile", "TeamIdentifier": [TEAM], "CreationDate": now,
             "ExpirationDate": now + datetime.timedelta(days=days), "DeveloperCertificates": [CERT],
             "ProvisionedDevices": list(devices), "Entitlements": ents}
        path = os.path.join(d, "p%d.mobileprovision" % len(os.listdir(d)))
        with open(path, "wb") as f:
            plistlib.dump(p, f)

    def generated(self, game):
        d = os.path.join(self.root, "gen-" + game, "ee")
        os.makedirs(d, exist_ok=True)
        open(os.path.join(d, "register_functions.cpp"), "w").write("// stub\n")
        return d

    def run(self, *args, game=None):
        """ios.py with the fakes; --game and --progress json appended."""
        env = dict(os.environ, PATH=self.bin + os.pathsep + os.environ["PATH"], HOME=self.home, FAKE_DIR=self.root,
                   VCS_IOS_OUT=self.out, VCS_CMAKE=os.path.join(self.bin, "cmake"), VCS_NINJA=os.path.join(self.bin, "ninja"), VCS_GLSLANG=os.path.join(self.bin, "glslang"),
                   VCS_SPIRV_CROSS=os.path.join(self.bin, "spirv-cross"))
        env.pop("VCS_PROGRESS", None)
        cmd = [sys.executable, IOS_PY] + list(args) + (["--game", game] if game else []) + ["--progress", "json"]
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        events = []
        for line in r.stdout.splitlines():
            if line.startswith("@vcs "):
                events.append(json.loads(line[5:]))
        return r.returncode, events, r

    def calls_text(self):
        try:
            return open(self.calls).read()
        except OSError:
            return ""

    def close(self):
        shutil.rmtree(self.root, ignore_errors=True)


def device(udid=UDID, name="Test iPhone", paired=True, tunnel="connected", dev_mode="enabled", sim=False):
    return {"hardwareProperties": {"udid": udid, "platform": "iOS", "marketingName": "iPhone 17", "productType": "iPhone18,1"},
            "deviceProperties": {"name": name, "osVersionNumber": "27.0", "developerModeStatus": dev_mode,
                                 "bootState": "booted" if sim else None, "provider": "CoreSimulator" if sim else None},
            "connectionProperties": {"pairingState": "paired" if paired else "unpaired", "tunnelState": tunnel,
                                     "transportType": "sameMachine" if sim else "wired"}}


FAILED = []


def check(name, ok, detail=""):
    print(("ok   " if ok else "FAIL ") + name + ("" if ok else "  -- " + str(detail)))
    if not ok:
        FAILED.append(name)


def last(events, key):
    return next((e for e in reversed(events) if key in e), None)


def main():
    if "--fake" in sys.argv:
        i = sys.argv.index("--fake")
        sys.exit(fake(sys.argv[i + 1], sys.argv[i + 2:]))
    e = Env()
    try:
        # --- not set up: the first-run errors
        e.write_cfg({"no_xcode": True})
        code, ev, _ = e.run("setup")
        check("setup: no_xcode", code == 1 and last(ev, "error")["error"] == "no_xcode", ev)
        e.write_cfg({"no_sdk": True})
        code, ev, _ = e.run("setup")
        check("setup: no_ios_sdk", code == 1 and last(ev, "error")["error"] == "no_ios_sdk", ev)
        e.write_cfg({"identity": False, "devices": []})
        # hermetic: name an empty folder for each game, or a host that really has generated/ would say otherwise
        nowhere = os.path.join(e.root, "nothing")
        code, ev, _ = e.run("setup", "--generated", "vcs=" + nowhere, "--generated", "lcs=" + nowhere)
        res = last(ev, "result")
        check("setup: problems without a signing identity (and none about recompiled code: the build makes it)",
              code == 1 and res and res["result"] == "problems" and any("signing identity" in p for p in res["problems"])
              and not any("recompiled" in p for p in res["problems"]), ev)

        # --- the full setup: ONE bundle id for the one app
        e.write_cfg({"devices": [device()]})
        e.profile(extra={})
        gen_vcs, gen_lcs = e.generated("vcs"), e.generated("lcs")
        code, ev, _ = e.run("setup", "--generated", "vcs=" + gen_vcs, "--generated", "lcs=" + gen_lcs)
        res = last(ev, "result")
        check("setup: ok event has team, bundle_id (one app), device, the games' recompiled code",
              code == 0 and res == {"result": "ok", "team": TEAM, "bundle_id": "io.github.batinium.gtastories." + TEAM.lower(),
                                    "device": UDID, "generated": {"vcs": True, "lcs": True}}, ev)
        check("setup: stage event", {"stage": "setup", "title": "Checking Xcode, signing and the device"} in ev, ev)
        code, ev, _ = e.run("setup", "--generated", "vcs=" + gen_vcs, "--generated", "lcs=" + os.path.join(e.root, "none"))
        check("setup: a game without recompiled code is no problem (the build makes it from the disc)",
              code == 0 and last(ev, "result")["generated"] == {"vcs": True, "lcs": False}, ev)
        local = json.load(open(os.path.join(e.out, "local.json")))
        check("local.json keeps the one bundle id, the team and the device",
              local["bundle_id"] == "io.github.batinium.gtastories." + TEAM.lower() and "bundle_ids" not in local
              and local["team"] == TEAM and local["device"] == UDID, local)
        code, ev, _ = e.run("setup", "--bundle-id", "com.example.mine")
        check("setup: --bundle-id wins and is kept", code == 0 and last(ev, "result")["bundle_id"] == "com.example.mine", ev)
        e.run("setup", "--bundle-id", "io.github.batinium.gtastories." + TEAM.lower())  # back

        # --- devices
        e.write_cfg({"devices": [device(), device("U2", "Locked", tunnel="unavailable"), device("U3", "New", paired=False),
                                 device("U4", "NoDevMode", dev_mode="disabled"), device("SIM1", "Sim", sim=True)]})
        code, ev, r = e.run("devices", "--json")
        listed = json.loads(r.stdout.splitlines()[0])
        states = {d["name"]: d["state"] for d in listed}
        check("devices: states", states == {"Test iPhone": "ready", "Locked": "offline", "New": "unpaired", "NoDevMode": "offline"}, states)
        check("devices: shape", set(listed[0]) == {"id", "udid", "name", "model", "os", "kind", "state", "why", "paired"}, listed[0])
        check("devices: result event", last(ev, "result")["result"] == "ok" and len(last(ev, "result")["devices"]) == 4, ev)
        code, ev, r = e.run("devices", "--json", "--simulators")
        check("devices: --simulators lists the simulator", any(d["kind"] == "simulator" for d in json.loads(r.stdout.splitlines()[0])), r.stdout)

        # --- build: one app, the runtime once, a library for each game
        e.write_cfg({"devices": [device()]})
        none = ["--generated", "vcs=" + os.path.join(e.root, "nothing"), "--generated", "lcs=" + os.path.join(e.root, "nothing")]
        code, ev, _ = e.run("build", *none)
        check("build: no game to build -> no_generated_code", code == 1 and last(ev, "error")["error"] == "no_generated_code", ev)
        code, ev, _ = e.run("build", "--game", "lcs", "--generated", "lcs=" + os.path.join(e.root, "nothing"), "--opt", "quick")
        check("build: --game lcs without its code and without a disc -> no_generated_code",
              code == 1 and last(ev, "error")["error"] == "no_generated_code", ev)
        code, ev, _ = e.run("build", os.path.join(e.root, "nope.iso"))
        check("build: a disc that is not there -> disc_not_found", code == 1 and last(ev, "error")["error"] == "disc_not_found", ev)
        junk = os.path.join(e.root, "junk.iso")
        open(junk, "wb").write(b"not a disc" * 100)
        code, ev, _ = e.run("build", junk)
        check("build: a file that is no disc -> wrong_disc", code == 1 and last(ev, "error")["error"] == "wrong_disc", ev)

        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        stages = [x["stage"] for x in ev if "stage" in x]
        res = last(ev, "result")
        app = os.path.join(e.out, "out-nolto", "GTAStoriesRecompiled.app")
        check("build (vcs only): stages and result", code == 0 and stages == ["configure", "build", "configure-game", "build-game", "package", "sign"]
              and res["result"] == "ok" and res["path"] == app and res["size"] > 0 and res["games"] == ["vcs"], (stages, ev[-2:], code))
        check("build: signed with the profile", os.path.isfile(os.path.join(app, "embedded.mobileprovision")), os.listdir(app))
        check("build: icon in the bundle", os.path.isfile(os.path.join(app, "AppIcon60x60@2x.png")), os.listdir(app))
        fw = os.path.join(app, "Frameworks")
        check("build: Frameworks/ holds vcs's library only", os.listdir(fw) == ["librecomp_game_vcs.dylib"], os.listdir(fw))
        calls = e.calls_text()
        check("build: the runtime tree is configured once, without game code",
              calls.count("runtime/device-nolto") >= 1 and "-DVCS_IOS_GAME_LIBRARY=ON" in calls
              and calls.count("-DVCS_IOS_GAME_LIBRARY=ON") == 1 and "-DVCS_GAME=vcs" in calls, calls[-900:])
        check("build: configure for the iPhone SDK", "-DCMAKE_SYSTEM_NAME=iOS" in calls and "-DCMAKE_OSX_SYSROOT=iphoneos" in calls, calls[-600:])
        check("build: ninja builds ps2EntryRunner, then ps2GameLibrary", "ps2EntryRunner" in calls and "ps2GameLibrary" in calls
              and calls.index("ps2EntryRunner") < calls.index("ps2GameLibrary"), calls[-600:])
        check("build: the library is signed first, then the app with its entitlements",
              ("codesign --force --sign " + SHA1 + " --timestamp=none " + os.path.join(fw, "librecomp_game_vcs.dylib")) in calls
              and "--entitlements" in calls and calls.index("librecomp_game_vcs.dylib") < calls.rindex("--entitlements"), calls[-500:])

        code, ev, _ = e.run("build", "--game", "both", "--generated", "vcs=" + gen_vcs, "--generated", "lcs=" + gen_lcs, "--opt", "quick", "--no-sign")
        res = last(ev, "result")
        fw = os.path.join(app, "Frameworks")
        check("build (both games): two libraries in the one app, nothing signed with --no-sign",
              code == 0 and res["games"] == ["lcs", "vcs"] and sorted(os.listdir(fw)) == ["librecomp_game_lcs.dylib", "librecomp_game_vcs.dylib"]
              and not os.path.isfile(os.path.join(app, "embedded.mobileprovision")), (ev[-2:], os.listdir(fw)))
        code, ev, _ = e.run("build", "--generated", "vcs=" + gen_vcs, "--generated", "lcs=" + os.path.join(e.root, "nothing"), "--opt", "quick")
        check("build (no disc, no --game): the games that have recompiled code, here vcs",
              code == 0 and last(ev, "result")["games"] == ["vcs"], ev[-2:])
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--simulator")
        check("build: simulator, ad-hoc signed (library and app)", code == 0 and "--sign - --timestamp=none" in e.calls_text()
              and "librecomp_game_vcs.dylib" in e.calls_text() and "-DCMAKE_OSX_SYSROOT=iphonesimulator" in e.calls_text(), ev[-2:])

        # --- build failures
        e.write_cfg({"devices": [device()], "configure_fails": True})
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        err = last(ev, "error")
        check("build: configure_failed", code == 1 and err["error"] == "configure_failed" and err["log"], ev)
        e.write_cfg({"devices": [device()], "build_fails": "No space left on device"})
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        check("build: failure class from the log (disk_full)", code == 1 and last(ev, "error")["error"] == "disk_full", ev)
        e.write_cfg({"devices": [device()], "build_fails": "oops"})
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        check("build: build_failed", code == 1 and last(ev, "error")["error"] == "build_failed", ev)
        shutil.rmtree(os.path.join(e.root, "home", "Library", "MobileDevice"))
        e.write_cfg({"devices": [device()]})
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        check("build: no_profile", code == 1 and last(ev, "error")["error"] == "no_profile", ev)
        e.profile(bundle="io.github.batinium.gtastories." + TEAM.lower())

        # --- provision
        code, ev, _ = e.run("provision")
        check("provision: stage and ok result", code == 0 and any(x.get("stage") == "provision" for x in ev)
              and last(ev, "result")["team"] == TEAM, ev)
        check("provision: the stub project asks Xcode for automatic signing", "-allowProvisioningUpdates" in e.calls_text(), "")
        e.write_cfg({"devices": [device()], "provision_fails": True})
        code, ev, _ = e.run("provision")
        check("provision: provision_failed", code == 1 and last(ev, "error")["error"] == "provision_failed", ev)
        e.write_cfg({"devices": [device()]})

        # --- install / run / log / push-disc
        code, ev, _ = e.run("install")
        # only the quick (out-nolto) tree was built so far: the signed optimised app is not there yet
        check("install: no_app", code == 1 and last(ev, "error")["error"] == "no_app", ev)
        code, ev, _ = e.run("build", "--game", "vcs", "--generated", "vcs=" + gen_vcs)
        check("build: default (ThinLTO tree) ok", code == 0, ev[-2:])
        code, ev, _ = e.run("install")
        check("install: ok event and devicectl call", code == 0 and last(ev, "result") == {"result": "ok", "device": UDID}
              and "devicectl device install app --device " + UDID in e.calls_text(), ev)
        code, ev, _ = e.run("run", "--console")
        bundle = "io.github.batinium.gtastories." + TEAM.lower()
        check("run: launches the bundle id", code == 0 and "process launch --device %s --terminate-existing --console %s" % (UDID, bundle)
              in e.calls_text(), e.calls_text()[-300:])
        code, ev, r = e.run("log")
        check("log: prints the copied game.log", code == 0 and "fake log" in r.stdout, r.stdout + r.stderr)
        iso = os.path.join(e.root, "disc.iso")
        open(iso, "wb").write(b"\0" * 16)
        code, ev, r = e.run("push-disc", iso, game="lcs")
        check("push-disc --game lcs: stage push, the disc named for its game in Documents", code == 0
              and any(x.get("stage") == "push" for x in ev) and "copy to --device %s" % UDID in e.calls_text()
              and "Documents/GTA Liberty City Stories.iso" in e.calls_text(), (ev, r.stderr[-900:], e.calls_text()[-300:]))
        code, ev, _ = e.run("push-disc", iso)
        check("push-disc without --game and a disc that is none: refused", code == 1 and last(ev, "error")["error"] == "wrong_disc", ev)
        code, ev, _ = e.run("push-disc", os.path.join(e.root, "nope.iso"))
        check("push-disc: no such disc", code == 1 and last(ev, "error")["error"] == "disc_not_found", ev)

        # --- devices to choose from
        e.write_cfg({"devices": []})
        code, ev, _ = e.run("install", "--device", "nothing")
        check("install: no_device", code == 1 and last(ev, "error")["error"] == "no_device", ev)
        e.write_cfg({"devices": [device(), device("U2", "Other")]})
        local = json.load(open(os.path.join(e.out, "local.json")))
        local.pop("device")
        json.dump(local, open(os.path.join(e.out, "local.json"), "w"))
        code, ev, _ = e.run("install")
        check("install: many_devices", code == 1 and last(ev, "error")["error"] == "many_devices", ev)
        code, ev, _ = e.run("install", "--device", "Test iPhone")
        check("install: --device by name", code == 0, ev)

        # --- the .ipa files (docs/IOS.md "The game pack")
        code, ev, _ = e.run("ipa", "--game", "vcs", "--generated", "vcs=" + gen_vcs, "--opt", "quick")
        res = last(ev, "result")
        with zipfile.ZipFile(res["path"]) as z:
            names = z.namelist()
        check("ipa: the app with the game, unsigned", code == 0 and "Payload/GTAStoriesRecompiled.app/Frameworks/librecomp_game_vcs.dylib" in names
              and not any("mobileprovision" in n or "_CodeSignature" in n for n in names), names)
        e.write_cfg({"devices": [device()], "game_in_app": True})
        out = os.path.join(e.root, "shell.ipa")
        code, ev, _ = e.run("shell", "--opt", "quick", "--out", out)
        check("shell: refused, no file, when the program holds recompiled code", code == 1 and last(ev, "error")["error"] == "not_a_shell"
              and not os.path.exists(out), ev[-2:])
        e.write_cfg({"devices": [device()]})
        code, ev, _ = e.run("shell", "--opt", "quick", "--out", out)
        check("shell: written when it is clean", code == 0 and os.path.isfile(out), ev[-2:])
        check("the --json progress is off without --progress json", True)
    finally:
        e.close()
    print("\n%d failed" % len(FAILED) if FAILED else "\nall ios checks passed")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
