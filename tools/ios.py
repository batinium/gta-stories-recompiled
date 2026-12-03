#!/usr/bin/env python3
"""[ios] Builds the iOS / iPadOS app (docs/IOS.md) on a Mac, signs it with your own Apple ID, installs and runs it.

Adapted from gta-sa-ps2-recomp's tools/ios.py (same author, GPL-3.0): the same commands and the same event shapes, with
the prefix `@vcs`. ONE app (GTAStoriesRecompiled.app) hosts both games: the app is the runtime, and each game's code,
recompiled from your own disc, is a dylib embedded in the app's Frameworks/ and signed with it.

    python3 tools/ios.py setup                    checks Xcode, your signing identity, a provisioning profile and the
                                                  connected device, says how to fix what is missing, and writes the
                                                  local settings (build/ios/local.json: team, bundle id, device)
    python3 tools/ios.py setup --provision        also lets Xcode create the app's provisioning profile (it registers
                                                  the app id and the device with your team; asks for nothing else)
    python3 tools/ios.py provision                only that profile step
    python3 tools/ios.py build [DISC ...]         the app for a device, signed -> build/ios/out/GTAStoriesRecompiled.app.
                                                  Give the disc(s) you have (Vice City Stories, Liberty City Stories, or
                                                  both): each is recompiled (tools/recompile.py) when its generated code
                                                  is missing or old, and becomes a game library inside the app. Without
                                                  discs: every game whose generated code (generated/, generated-lcs/) is
                                                  already there. --game vcs|lcs|both says which games to build
    python3 tools/ios.py build --simulator        the same for the iOS Simulator (arm64), not signed for a device
    python3 tools/ios.py build --opt quick        the build without LTO, for trying changes (--opt lto is the default;
                                                  --no-lto is the same as --opt quick)
    python3 tools/ios.py install                  installs the signed app on the device (devicectl)
    python3 tools/ios.py run [--console]          starts it on the device (--console: its output here until it ends)
    python3 tools/ios.py run --simulator          installs and starts the simulator build in the booted simulator
    python3 tools/ios.py log [--follow]           copies Documents/logs/game.log off the device and prints it
    python3 tools/ios.py push-disc ISO            copies a disc image into the app's Documents (instead of choosing
                                                  it in the app; about a minute over USB-C for 4.5 GB). --game says which
                                                  game it is (default: read from the disc)
    python3 tools/ios.py icons [--out DIR]        writes the app icon at every size iOS asks for (needs no Xcode)
    python3 tools/ios.py devices                  the devices Xcode sees (paired, connected)

    --game vcs|lcs|both    the game(s) to build (default: the discs given, else the games whose generated code exists)
    --device <udid|name>   the device (default: the one in build/ios/local.json, else the only one connected)
    --generated DIR        the recompiled code (default generated/ee, or generated-lcs/ee); with --game vcs|lcs
    --progress json        progress and result events for the launcher, one '@vcs {...}' line each

The app contains code recompiled from YOUR disc(s): iOS only runs code signed together with the app, so each game's
library is built here, on your Mac, put in the app and signed with your certificate. Build it on your own Mac, install it
on your own device, never share the .app, and there is no .ipa export (this tool has none, on purpose): the games are
inside the app, so nobody else may have it. Needs Xcode (27 or newer tested) with an Apple ID signed in (Xcode >
Settings > Accounts), CMake 3.21+, Ninja and Python 3. Nothing here stores your team, certificate or device in the
repository: build/ios/local.json is this machine's only.
"""
import argparse
import glob
import hashlib
import json
import os
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
# VCS_IOS_OUT: another output folder (tools/ios_check.py runs against a fake toolchain in a scratch one)
OUT = os.environ.get("VCS_IOS_OUT") or os.path.join(ROOT, "build", "ios")
LOCAL = os.path.join(OUT, "local.json")
SDL_TAG = "release-3.4.18"  # src/platform/CMakeLists.txt
MIN_IOS = "16.0"
EVENT_PREFIX = "@vcs "
# an app id is unique across all teams: + "." + <your team id>
BUNDLE_PREFIX = "io.github.batinium.gtastories"
# the app, and the games it can hold: where the recompiled code is, the disc's boot executable (known_games.h), the name
# a disc gets in the app's Documents (push-disc; the launcher finds a disc by what is on it, the name is for people)
APP_EXE = "GTAStoriesRecompiled"
APP_DISPLAY = "GTA Stories Recomp"
GAMES = {
    "vcs": {"name": "Vice City Stories", "generated": "generated", "serial": "SLUS_215.90", "disc_name": "GTA Vice City Stories.iso"},
    "lcs": {"name": "Liberty City Stories", "generated": "generated-lcs", "serial": "SLUS_214.23", "disc_name": "GTA Liberty City Stories.iso"},
}
PROFILE_DIRS = ("~/Library/Developer/Xcode/UserData/Provisioning Profiles", "~/Library/MobileDevice/Provisioning Profiles")
# what the app asks for beyond the basics, when the profile allows it (docs/IOS.md "Memory")
WANTED_ENTITLEMENTS = ("com.apple.developer.kernel.increased-memory-limit",
                       "com.apple.developer.kernel.extended-virtual-addressing")
# The device build is ThinLTO; --opt quick / --no-lto / VCS_IOS_LTO=0 is the build without, in its own tree. The simulator
# never uses LTO.
LTO = True


# --- output -------------------------------------------------------------------------------------------------------

def json_progress():
    return os.environ.get("VCS_PROGRESS") == "json"


def event(**fields):
    """One `@vcs {...}` line (only with --progress json / VCS_PROGRESS=json)."""
    if json_progress():
        print(EVENT_PREFIX + json.dumps(fields), flush=True)


def stage(stage_id, title):
    print("[ios] " + title, flush=True)
    event(stage=stage_id, title=title)


def die(msg, code="ios_failed", log=None):
    """Exit 1: the error event (with a `log` relative to the repository), then `ios.py: msg` on stderr."""
    if json_progress():
        rel = os.path.relpath(log, ROOT).replace(os.sep, "/") if log else None
        print(EVENT_PREFIX + json.dumps({"error": code, "message": msg, "log": rel}), flush=True)
    print("ios.py: " + msg, file=sys.stderr)
    sys.exit(1)


def run(cmd, check=True, **kw):
    print("+ " + " ".join(cmd), flush=True)
    r = subprocess.run(cmd, **kw)
    if check and r.returncode != 0:
        die("failed (%d): %s" % (r.returncode, " ".join(cmd[:3])))
    return r


def run_device(cmd):
    """[ios] `run` for devicectl: a locked iPad gets a plain error (code device_locked), not a bare exit status."""
    print("+ " + " ".join(cmd), flush=True)
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    print(r.stdout, end="")
    if r.returncode != 0:
        if "locked" in r.stdout.lower():
            die("the iPad is locked: unlock it (and keep it awake), then run this again", "device_locked")
        die("failed (%d): %s" % (r.returncode, " ".join(cmd[:4])))
    return r


def capture(cmd, input=None):
    r = subprocess.run(cmd, capture_output=True, text=True, input=input)
    return r.returncode, r.stdout, r.stderr


def app_name():
    return APP_EXE + ".app"


# --- local settings (never in git) --------------------------------------------------------------------------------

def load_local():
    try:
        with open(LOCAL, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_local(cfg):
    os.makedirs(OUT, exist_ok=True)
    with open(LOCAL, "w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2)


def default_bundle(team):
    return "%s.%s" % (BUNDLE_PREFIX, team.lower()) if team else BUNDLE_PREFIX


def bundle_for(cfg, team=None):
    """The app's bundle id: the one kept in local.json, else the default for the team."""
    return cfg.get("bundle_id") or default_bundle(team or cfg.get("team"))


# --- Xcode, identities, profiles, devices --------------------------------------------------------------------------

def xcode_version():
    code, out, _ = capture(["xcodebuild", "-version"])
    if code != 0:
        return None
    m = re.search(r"Xcode (\d+(?:\.\d+)*)", out)
    return m.group(1) if m else None


def identities():
    """[(sha1, name, team)] for the Apple Development identities in the keychain (team: the certificate's OU)."""
    code, out, _ = capture(["security", "find-identity", "-v", "-p", "codesigning"])
    found = []
    for sha1, name in re.findall(r'\d+\) ([0-9A-F]{40}) "([^"]+)"', out):
        if not name.startswith(("Apple Development", "iPhone Developer")):
            continue
        team = None
        code, pem, _ = capture(["security", "find-certificate", "-c", name, "-Z", "-p"])
        for block in pem.split("SHA-1 hash: ")[1:]:
            if block.startswith(sha1):
                cert = block[block.index("-----BEGIN"):]
                _, subject, _ = capture(["openssl", "x509", "-noout", "-subject"], input=cert)
                m = re.search(r"OU\s*=\s*([A-Z0-9]{10})", subject)
                team = m.group(1) if m else None
                break
        found.append((sha1, name, team))
    return found


def read_profile(path):
    code, out, _ = capture(["security", "cms", "-D", "-i", path])
    if code != 0:
        return None
    try:
        p = plistlib.loads(out.encode("utf-8"))
    except Exception:
        return None
    p["_path"] = path
    return p


def profiles():
    found = []
    for d in PROFILE_DIRS:
        for path in glob.glob(os.path.join(os.path.expanduser(d), "*.mobileprovision")):
            p = read_profile(path)
            if p:
                found.append(p)
    return found


def cert_sha1s(profile):
    return {hashlib.sha1(c).hexdigest().upper() for c in profile.get("DeveloperCertificates", [])}


def pick_profile(team, bundle, identity_sha1, udid):
    """The best profile for the app: an explicit one for this bundle id first (it can carry the memory entitlements),
    else the team's wildcard; valid, holding the identity's certificate and (when known) the device."""
    now = time.time()
    best = None
    for p in profiles():
        if team not in p.get("TeamIdentifier", []) or p["ExpirationDate"].timestamp() < now:
            continue
        if identity_sha1 and identity_sha1 not in cert_sha1s(p):
            continue
        if udid and not p.get("ProvisionsAllDevices") and udid not in p.get("ProvisionedDevices", []):
            continue
        app_id = p.get("Entitlements", {}).get("application-identifier", "")
        if app_id == "%s.%s" % (team, bundle):
            rank = 2
        elif app_id == team + ".*":
            rank = 1
        else:
            continue
        if not best or rank > best[0] or (rank == best[0] and p["ExpirationDate"] > best[1]["ExpirationDate"]):
            best = (rank, p)
    return best[1] if best else None


def _state(conn, props, kind):
    """(state, why): what a person sees. States: ready, available, unpaired, offline."""
    if kind == "simulator":
        return ("ready" if props.get("bootState") == "booted" else "available",
                "Runs on this Mac; it starts when the app is launched" if props.get("bootState") != "booted" else "")
    if conn.get("pairingState") != "paired":
        return "unpaired", "Not paired: connect it with a cable, unlock it and tap Trust on the device"
    if props.get("developerModeStatus") not in (None, "enabled"):
        return "offline", "Developer Mode is off: Settings > Privacy & Security > Developer Mode, then restart the device"
    tunnel = conn.get("tunnelState") or ""
    if tunnel == "connected":
        return "ready", ""
    if tunnel == "unavailable":
        return "offline", "Not reachable: connect it with a cable (or put it on the same Wi-Fi) and unlock it"
    return "available", "Known to this Mac; connect it with a cable and unlock it if an action does not find it"


def devices(simulators=False):
    """[{id, udid, name, model, os, kind, state, why, paired}] from devicectl. kind: physical | simulator (this Mac's own;
    only with simulators=True). `udid` is `id`, kept for the callers that were written first."""
    with tempfile.NamedTemporaryFile(suffix=".json", delete=False) as f:
        path = f.name
    try:
        code, _, err = capture(["xcrun", "devicectl", "list", "devices", "--json-output", path, "--quiet"])
        if code != 0:
            return []
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
    finally:
        os.unlink(path)
    found = []
    for d in data.get("result", {}).get("devices", []):
        hw = d.get("hardwareProperties", {})
        props = d.get("deviceProperties", {})
        conn = d.get("connectionProperties", {})
        if hw.get("platform") not in ("iOS", "iPadOS"):
            continue
        kind = "simulator" if (conn.get("transportType") == "sameMachine" or "CoreSimulator" in (props.get("provider") or "")) else "physical"
        if kind == "simulator" and not simulators:
            continue
        state, why = _state(conn, props, kind)
        found.append({"id": hw.get("udid"), "udid": hw.get("udid"), "name": props.get("name"),
                      "model": hw.get("marketingName") or hw.get("productType"), "os": props.get("osVersionNumber"),
                      "kind": kind, "state": state, "why": why, "paired": kind == "simulator" or conn.get("pairingState") == "paired"})
    found.sort(key=lambda d: (d["kind"] != "physical", d["name"] or ""))
    return found


def remembered_device():
    """The iOS device chosen with `tools/phone.py select` (when this repository has it), else None."""
    try:
        import phone
        return (phone.selected().get("ios") or {}).get("id")
    except Exception:
        return None


def pick_device(arg, cfg, required=True):
    found = devices(simulators=True)
    want = arg or remembered_device() or cfg.get("device")
    if want:
        for d in found:
            if want in (d["id"], d["name"]):
                return d
        if arg or required:
            die("no device '%s' (python3 tools/ios.py devices lists them)" % want, "no_device")
    real = [d for d in found if d["kind"] == "physical"]
    if len(real) == 1:
        return real[0]
    if not required:
        return None
    if not real:
        die("no iPhone / iPad known to Xcode: connect it with a cable, unlock it, trust this Mac, and turn on Developer "
            "Mode (Settings > Privacy & Security > Developer Mode)", "no_device")
    die("more than one device: choose one (--device <id|name>, or the launcher's device list)", "many_devices")


# --- setup ---------------------------------------------------------------------------------------------------------

def setup(a):
    cfg = load_local()
    problems = []
    stage("setup", "Checking Xcode, signing and the device")
    v = xcode_version()
    if not v:
        die("Xcode not found: install it from the App Store, open it once, then: sudo xcode-select -s "
            "/Applications/Xcode.app", "no_xcode")
    print("  Xcode %s" % v)
    code, sdk, _ = capture(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"])
    if code != 0:
        die("Xcode has no iOS SDK: Xcode > Settings > Components, install iOS", "no_ios_sdk")
    for tool in ("cmake", "ninja"):
        if not shutil.which(tool):
            problems.append("%s not found: brew install %s" % (tool, tool))

    ids = identities()
    ident = None
    if cfg.get("identity"):
        ident = next((i for i in ids if i[0] == cfg["identity"]), None)
    if not ident and ids:
        ident = ids[0]
    if not ident:
        problems.append("no Apple Development signing identity in the keychain: open Xcode > Settings > Accounts, add "
                        "your Apple ID, select the team, Manage Certificates > + > Apple Development")
    else:
        print("  signing identity: %s (team %s)" % (ident[1], ident[2] or "?"))
        if len(ids) > 1:
            print("  (%d identities: the one used is \"identity\" in %s)" % (len(ids), os.path.relpath(LOCAL, ROOT)))
    team = a.team or cfg.get("team") or (ident[2] if ident else None)
    if ident and not team:
        problems.append("the team id could not be read from the certificate: --team <TEAMID> (Xcode > Settings > Accounts)")
    bundle = a.bundle_id or bundle_for(cfg, team) if team else None

    dev = pick_device(a.device, cfg, required=False)
    if dev:
        print("  device: %s, %s (%s), iOS %s, %s" % (dev["name"], dev["model"], dev["udid"], dev["os"],
                                                    "paired" if dev["paired"] else "NOT paired"))
        if not dev["paired"]:
            problems.append("the device is not paired: connect it, unlock it and tap Trust")
    else:
        print("  device: none connected (the simulator build needs none)")

    if a.provision and team and bundle:
        provision_profile(team, bundle, dev)

    profile = pick_profile(team, bundle, ident[0] if ident else None, dev["udid"] if dev else None) if team and bundle else None
    if profile:
        kind = "explicit" if profile["Entitlements"]["application-identifier"].endswith(bundle) else "wildcard"
        ents = profile.get("Entitlements", {})
        print("  provisioning profile: %s (%s, until %s)" % (profile.get("Name"), kind, profile["ExpirationDate"].date()))
        for e in WANTED_ENTITLEMENTS:
            print("    %s: %s" % (e.rsplit(".", 1)[1], "yes" if ents.get(e) else "no"))
        if kind == "wildcard":
            print("  (the wildcard profile has no increased memory limit: python3 tools/ios.py provision makes "
                  "an explicit one with it)")
        if (profile["ExpirationDate"] - profile["CreationDate"]).days <= 7:
            print("  NOTE: a free (Personal Team) profile: the app stops opening after 7 days; build and install again")
    elif team:
        problems.append("no provisioning profile for %s on team %s%s: python3 tools/ios.py provision (or build "
                        "any app for this device once in Xcode with automatic signing)" %
                        (bundle, team, " and this device" if dev else ""))

    cfg.pop("bundle_ids", None)  # (one app per game, before the one app hosted both)
    cfg.update({k: v for k, v in (("identity", ident[0] if ident else None), ("team", team),
                                  ("bundle_id", bundle), ("device", dev["udid"] if dev else cfg.get("device"))) if v})
    save_local(cfg)
    print("  local settings: %s (this machine only)" % os.path.relpath(LOCAL, ROOT))
    # the games' recompiled code: the app needs at least one (a disc given to `build` makes the missing one)
    have = {}
    for g in (a.game,) if a.game in GAMES else tuple(GAMES):
        gen = generated_dir(g, required=False)
        have[g] = bool(gen)
        print("  recompiled code, %s: %s" % (GAMES[g]["name"], gen or "none yet (build makes it from your disc)"))
    if not any(have.values()):
        print("  (no game has recompiled code yet: give `build` your disc(s), %s)" % recompile_hint())
    if problems:
        print("\nTo fix:")
        for p in problems:
            print("  - " + p)
        event(result="problems", problems=problems)
        sys.exit(1)
    print("\nReady: python3 tools/ios.py build \"<your disc>.iso\" [\"<the other disc>.iso\"] && python3 tools/ios.py install")
    event(result="ok", team=team, bundle_id=bundle, device=dev["udid"] if dev else None, generated=have)


def recompile_hint():
    return "python3 tools/ios.py build \"/path/to/your.iso\""


def provision_cmd(a):
    """`provision`: only the profile step of `setup --provision`."""
    cfg = load_local()
    team = a.team or cfg.get("team")
    if not team:
        ids = identities()
        team = next((i[2] for i in ids if i[2]), None)
    if not team:
        die("no team known: python3 tools/ios.py setup first (or --team <TEAMID>)", "not_set_up")
    bundle = a.bundle_id or bundle_for(cfg, team)
    dev = pick_device(a.device, cfg, required=False)
    provision_profile(team, bundle, dev)
    cfg.pop("bundle_ids", None)
    cfg.update({"team": team, "bundle_id": bundle})
    save_local(cfg)
    event(result="ok", team=team, bundle_id=bundle)


def provision_profile(team, bundle, dev):
    """Lets Xcode's automatic signing create (or renew) the explicit profile for `bundle`, with the memory
    entitlements: a one-file stub app generated with CMake's Xcode generator, built once with
    -allowProvisioningUpdates. Xcode registers the app id (and the device) with the team; nothing is installed."""
    stage("provision", "Creating the provisioning profile for %s (Xcode automatic signing)" % bundle)
    work = os.path.join(OUT, "provision")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    with open(os.path.join(work, "main.m"), "w") as f:
        f.write("int main(void) { return 0; }\n")
    ents = {"com.apple.developer.kernel.increased-memory-limit": True,
            "com.apple.developer.kernel.extended-virtual-addressing": True}
    with open(os.path.join(work, "app.entitlements"), "wb") as f:
        plistlib.dump(ents, f)
    with open(os.path.join(work, "CMakeLists.txt"), "w") as f:
        f.write("""cmake_minimum_required(VERSION 3.21)
project(VcsProvision LANGUAGES C)
add_executable(VcsProvision MACOSX_BUNDLE main.m)
set_target_properties(VcsProvision PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "%(bundle)s"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "%(bundle)s"
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "%(team)s"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development"
    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_SOURCE_DIR}/app.entitlements"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
""" % {"bundle": bundle, "team": team})
    run(["cmake", "-S", work, "-B", os.path.join(work, "xcode"), "-G", "Xcode", "-DCMAKE_SYSTEM_NAME=iOS",
         "-DCMAKE_OSX_DEPLOYMENT_TARGET=" + MIN_IOS], stdout=subprocess.DEVNULL)
    cmd = ["xcodebuild", "-project", os.path.join(work, "xcode", "VcsProvision.xcodeproj"), "-scheme", "VcsProvision",
           "-configuration", "Debug", "-allowProvisioningUpdates", "-allowProvisioningDeviceRegistration",
           "-destination", ("id=" + dev["udid"]) if dev else "generic/platform=iOS",
           "-derivedDataPath", os.path.join(work, "dd"), "build"]
    r = run(cmd, check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        tail = "\n".join(l for l in r.stdout.splitlines() if "error" in l.lower())[-1500:]
        print(tail)
        if dev and "needs to be unlocked" in r.stdout:
            # [ios] a locked iPad is not a destination: ask for a profile for every device the team knows instead
            print("[ios] the device is locked (unlock it for a profile that lists it for sure): retrying for any iOS device")
            cmd[cmd.index("-destination") + 1] = "generic/platform=iOS"
            r = run(cmd, check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            if r.returncode != 0:
                print("\n".join(l for l in r.stdout.splitlines() if "error" in l.lower())[-1500:])
        if r.returncode != 0 and ("increased-memory-limit" in r.stdout or "extended-virtual-addressing" in r.stdout):
            print("[ios] the team can't have the memory entitlements (a free Personal Team can't): retrying without")
            with open(os.path.join(work, "app.entitlements"), "wb") as f:
                plistlib.dump({}, f)
            r = run(cmd, check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode != 0:
            die("Xcode could not create the profile: is your Apple ID signed in (Xcode > Settings > Accounts) and the "
                "device registered? (output above)", "provision_failed")
    print("[ios] profile ready")


# --- build ---------------------------------------------------------------------------------------------------------

GENERATED_ARGS = {}  # game -> --generated folder ("vcs=DIR", or plain DIR for the one game of --game)


def generated_dir(game, arg=None, required=True):
    """The game's recompiled EE code: --generated (the folder or its ee/), else generated/ee (VCS) or generated-lcs/ee."""
    root = os.path.join(ROOT, GAMES[game]["generated"])
    arg = arg or GENERATED_ARGS.get(game)
    for d in ([arg] if arg else [os.path.join(root, "ee")]):
        if d and os.path.isfile(os.path.join(d, "ee", "register_functions.cpp")):
            d = os.path.join(d, "ee")
        if d and os.path.isfile(os.path.join(d, "register_functions.cpp")):
            return os.path.abspath(d)
    if required:
        die("no recompiled code for %s (%s/ee): give the build your disc: python3 tools/ios.py build \"%s.iso\"" %
            (GAMES[game]["name"], GAMES[game]["generated"], GAMES[game]["name"]), "no_generated_code")
    return None


def sdl_sources():
    """SDL at the pinned tag (the same as the desktop's and Android's), cloned once into build/ios/deps."""
    path = os.path.join(OUT, "deps", "SDL-" + SDL_TAG)
    if not os.path.isfile(os.path.join(path, "CMakeLists.txt")):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        run(["git", "clone", "--depth", "1", "--branch", SDL_TAG, "https://github.com/libsdl-org/SDL.git", path])
    return path


def shader_programs():
    import shader_tools
    import toolchain as tc
    return shader_tools.ensure(tc.build_env())


def variant(simulator):
    return "sim" if simulator else ("device" if LTO else "device-nolto")


def tree_dir(simulator, game=None):
    """The CMake tree: the runtime's (the app, once), or a game's library tree. They are separate because a tree is
    configured for one game's generated code."""
    return os.path.join(OUT, game, "lib-" + variant(simulator)) if game else os.path.join(OUT, "runtime", variant(simulator))


def out_dir(simulator):
    return os.path.join(OUT, "out-sim" if simulator else ("out" if LTO else "out-nolto"))


def configure(simulator, bundle, game=None, generated=None):
    """The runtime's tree (the app: no game code), or with `game` that game's library tree (VCS_IOS_GAME_LIBRARY: the
    generated code as libvcs_game_<game>.dylib)."""
    tree = tree_dir(simulator, game)
    shaders = shader_programs()
    defines = {
        "CMAKE_SYSTEM_NAME": "iOS",
        "CMAKE_OSX_SYSROOT": "iphonesimulator" if simulator else "iphoneos",
        "CMAKE_OSX_ARCHITECTURES": "arm64",
        "CMAKE_OSX_DEPLOYMENT_TARGET": MIN_IOS,
        "CMAKE_SYSTEM_PROCESSOR": "arm64",
        "CMAKE_BUILD_TYPE": "Release",  # the game is unplayable without optimisation
        "PS2X_LTO": "THIN" if LTO and not simulator else "OFF",
        "PS2X_CPU": "ARM64",
        "PS2X_ENABLE_AGRESSIVE_LOGS": "OFF",
        "VCS_GAME": game or "vcs",
        "VCS_GLSLANG": shaders["glslang"],
        "VCS_SPIRV_CROSS": shaders["spirv_cross"],
        "VCS_IOS_BUNDLE_ID": bundle,
        "FETCHCONTENT_SOURCE_DIR_SDL3": sdl_sources(),
        "Python3_EXECUTABLE": sys.executable,
    }
    if game:
        defines["VCS_GENERATED_DIR"] = generated
        defines["VCS_IOS_GAME_LIBRARY"] = "ON"
    if os.environ.get("VCS_JOBS"):
        defines["VCS_COMPILE_JOBS"] = os.environ["VCS_JOBS"]
    log = os.path.join(OUT, "%s-%s-configure.log" % (game or "runtime", variant(simulator)))
    cmd = ["cmake", "-S", ROOT, "-B", tree, "-G", "Ninja"] + ["-D%s=%s" % kv for kv in defines.items()]
    print("+ " + " ".join(cmd), flush=True)
    os.makedirs(OUT, exist_ok=True)
    with open(log, "w", encoding="utf-8") as f:
        if subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode != 0:
            die("setting up the iOS build failed (log: %s)" % os.path.relpath(log, ROOT), "configure_failed", log)
    return tree


class Bar:
    """The launcher's one progress bar for the whole build (0..100): each step owns a share (`base`, `span`) and maps its
    own count into it, as tools/android_pack.py does for its steps."""

    def __init__(self):
        self.last = 0.0

    def send(self, base, span, done, total, note=""):
        now = time.time()
        if total <= 0 or (now - self.last < 0.25 and done < total):
            return
        self.last = now
        event(progress=int(base + span * min(1.0, done / total)), total=100, eta=None, note=note)


BAR = Bar()


def ninja(tree, log, target, label, base=0, span=100):
    import toolchain as tc
    jobs = os.environ.get("VCS_JOBS")
    cmd = ["nice", "-n", "10", "ninja", "-C", tree] + (["-j", jobs] if jobs else []) + [target]
    print("+ " + " ".join(cmd), flush=True)
    with open(log, "w", encoding="utf-8") as f, tc.Progress(label) as progress:
        progress.events = False  # this tool sends the launcher's one bar (BAR)
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        for line in proc.stdout:
            f.write(line)
            step = tc._NINJA_STEP.match(line)
            if step:
                note = "linking" if step.group(3) == "Linking" else "compiling"
                progress.update(int(step.group(1)), int(step.group(2)), note)
                BAR.send(base, span, int(step.group(1)), int(step.group(2)), "%s: %s" % (label, note))
            if tc._INTERESTING.search(line) and "Wdeprecated" not in line:
                progress.message(line)
        ok = proc.wait() == 0
    if not ok:
        die("the iOS build failed (log: %s)" % os.path.relpath(log, ROOT), tc.build_failure(log), log)
    BAR.last = 0.0
    BAR.send(base, span, 1, 1)
    print(progress.summary() if progress.total else "%s: up to date" % label)


# (file name, pixels): iPhone @2x / @3x, iPad @2x, Spotlight, Settings and the 1024 marketing icon. The first five are
# what Info.plist names.
ICON_SIZES = (("AppIcon60x60@2x", 120), ("AppIcon60x60@3x", 180), ("AppIcon76x76@2x~ipad", 152),
              ("AppIcon83.5x83.5@2x~ipad", 167), ("AppIcon40x40@2x", 80), ("AppIcon40x40@3x", 120),
              ("AppIcon29x29@2x", 58), ("AppIcon29x29@3x", 87), ("AppIcon-marketing", 1024))


def png_rgb(size, rows):
    """An opaque 8-bit RGB PNG from `rows` (each a bytes of size*3)."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + r for r in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def flat_icon(size):
    """The launcher's Stories logo (launcher/make_icon.py draws it, our own art) as an opaque PNG: iOS rounds the corners
    itself and refuses transparency."""
    import make_icon
    px = make_icon.render(size, pixels_only=True, shapes=make_icon.stories_scene())
    o = (size // 10 * size + size // 2) * 4
    bg = px[o:o + 3] if px[o + 3] else b"\x10\x14\x20"
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            r, g, b, al = px[(y * size + x) * 4:(y * size + x) * 4 + 4]
            row += bytes(((r * al + bg[0] * (255 - al)) // 255, (g * al + bg[1] * (255 - al)) // 255,
                          (b * al + bg[2] * (255 - al)) // 255))
        rows.append(bytes(row))
    return png_rgb(size, rows)


def write_icons(folder):
    """Every size of ICON_SIZES into `folder`; the file bases (no @2x) Info.plist lists, iPhone first."""
    sys.path.insert(0, os.path.join(ROOT, "launcher"))
    os.makedirs(folder, exist_ok=True)
    cache, bases = {}, []
    for name, size in ICON_SIZES:
        if size not in cache:
            cache[size] = flat_icon(size)
        with open(os.path.join(folder, name + ".png"), "wb") as f:
            f.write(cache[size])
        base = name.split("@")[0]
        if base not in bases and base != "AppIcon-marketing":
            bases.append(base)
    return bases


def app_info(app, games):
    """The icon at the sizes iOS asks for, named in Info.plist; and VCSGames there: for each game whether its code is in
    the app and, when it is not, why (the launcher shows it: src/ios/ios_main.mm). `games`: {id: reason or None}."""
    info_path = os.path.join(app, "Info.plist")
    with open(info_path, "rb") as f:
        info = plistlib.load(f)
    info["VCSGames"] = {g: ({"built": True} if not why else {"built": False, "reason": why}) for g, why in games.items()}
    try:
        bases = write_icons(app)
    except ImportError:
        bases = None
    if bases:
        phone = [b for b in bases if b in ("AppIcon60x60", "AppIcon40x40", "AppIcon29x29")]
        info["CFBundleIcons"] = {"CFBundlePrimaryIcon": {"CFBundleIconFiles": phone}}
        info["CFBundleIcons~ipad"] = {"CFBundlePrimaryIcon": {"CFBundleIconFiles": bases}}
    with open(info_path, "wb") as f:
        plistlib.dump(info, f)


def icons(a):
    folder = a.out or os.path.join(OUT, "icons")
    bases = write_icons(folder)
    for name, size in ICON_SIZES:
        print("%-28s %4d px" % (name + ".png", size))
    print("written to %s (Info.plist names: %s)" % (folder, ", ".join(bases)))


def sign(app, cfg, udid):
    """codesign with the identity and the profile pick_profile finds: every game library in Frameworks/ first (a plain
    signature: libraries carry no entitlements), then the app, whose entitlements are the profile's own that it needs
    (its app id, team, debugging, the memory limits when the profile has them). A library signed by another identity than
    the app's would be refused when it is loaded."""
    team, ident = cfg.get("team"), cfg.get("identity")
    bundle = bundle_for(cfg)
    if not (team and bundle and ident):
        die("not set up for signing: python3 tools/ios.py setup", "not_set_up")
    profile = pick_profile(team, bundle, ident, udid)
    if not profile:
        die("no provisioning profile for %s on team %s (and this device): python3 tools/ios.py provision" %
            (bundle, team), "no_profile")
    allowed = profile.get("Entitlements", {})
    ents = {"application-identifier": "%s.%s" % (team, bundle), "com.apple.developer.team-identifier": team,
            "get-task-allow": bool(allowed.get("get-task-allow", True))}
    for e in WANTED_ENTITLEMENTS:
        if allowed.get(e):
            ents[e] = True
    shutil.copyfile(profile["_path"], os.path.join(app, "embedded.mobileprovision"))
    ent_path = os.path.join(OUT, "app.entitlements")
    with open(ent_path, "wb") as f:
        plistlib.dump(ents, f)
    for lib in sorted(glob.glob(os.path.join(app, "Frameworks", "*.dylib"))):
        run(["codesign", "--force", "--sign", ident, "--timestamp=none", lib])
    run(["codesign", "--force", "--sign", ident, "--entitlements", ent_path, "--timestamp=none",
         "--generate-entitlement-der", app])
    print("[ios] signed with %s (%s); entitlements: %s" % (profile.get("Name"), profile["ExpirationDate"].date(),
                                                         ", ".join(sorted(ents))))
    return profile


def plan_games(a):
    """Which games the app gets, from the discs given and --game: [{game, iso, why_not}] for every game (why_not: the
    reason a game is left out, shown in the app's launcher). A disc names its game; a game without a disc needs its
    generated code to be there already."""
    import preflight
    discs = {}
    for iso in a.iso or []:
        if not os.path.isfile(iso):
            die("the disc image was not found: " + iso, "disc_not_found")
        game, error = preflight.resolve_game(iso, a.game if a.game in GAMES else None)
        if error:
            die(error, "wrong_disc")
        if game not in GAMES:
            die("this disc is not Vice City Stories or Liberty City Stories (USA): " + iso, "wrong_disc")
        if game in discs:
            die("two discs for %s: give one disc per game" % GAMES[game]["name"], "wrong_disc")
        discs[game] = iso
    asked = list(GAMES) if a.game == "both" else ([a.game] if a.game in GAMES else [])
    chosen = [g for g in GAMES if g in discs or g in asked]
    if not chosen:  # nothing said: the games whose recompiled code is already there
        chosen = [g for g in GAMES if generated_dir(g, required=False)]
    if not chosen:
        die("no game to build: give your disc(s): python3 tools/ios.py build \"<Vice City Stories>.iso\" "
            "\"<Liberty City Stories>.iso\"", "no_generated_code")
    plan = []
    for g in GAMES:
        entry = {"game": g, "iso": discs.get(g), "why_not": None}
        if g not in chosen:
            entry["why_not"] = "this app was built without it: python3 tools/ios.py build --game %s \"<disc>.iso\"" % g
        elif not discs.get(g):
            generated_dir(g)
        plan.append(entry)
    return plan


def recompile_step(game, iso, base, span):
    """tools/recompile.py for a game whose generated code is missing or older than this source; its own progress events
    become this build's bar (as tools/android_pack.py does)."""
    script = os.path.join(ROOT, "tools", "recompile.py")
    check = subprocess.run([sys.executable, script, "--game", game, "--check"], capture_output=True, text=True)
    if check.returncode == 0:
        print("[ios] %s: the recompiled code is current" % GAMES[game]["name"], flush=True)
        return
    stage("recompile", "Recompiling %s from your disc" % GAMES[game]["name"])
    env = dict(os.environ, PYTHONUNBUFFERED="1", PYTHONUTF8="1")
    proc = subprocess.Popen([sys.executable, script, "--game", game, iso], cwd=ROOT, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    last_error = None
    for line in proc.stdout:
        line = line.rstrip("\r\n")
        if line.startswith(EVENT_PREFIX):
            try:
                ev = json.loads(line[len(EVENT_PREFIX):])
            except ValueError:
                continue
            if "progress" in ev and ev.get("total"):
                BAR.send(base, span, ev["progress"], ev["total"], ev.get("note") or "")
            elif ev.get("error"):
                last_error = ev.get("message")
            continue
        print(line, flush=True)
    if proc.wait() != 0:
        die("recompiling %s failed%s" % (GAMES[game]["name"], ": " + last_error if last_error else " (see the output above)"),
            "recompiler_failed")
    BAR.last = 0.0
    BAR.send(base, span, 1, 1)


def build(a):
    cfg = load_local()
    simulator = a.simulator
    bundle = a.bundle_id or bundle_for(cfg)
    started = time.time()
    plan = plan_games(a)
    todo = [p for p in plan if not p["why_not"]]
    # the bar's shares: a recompile ~12, the runtime ~30, each game's library ~35, packaging and signing ~5
    weights = [("recompile", p["game"], 12) for p in todo if p["iso"]] + [("runtime", None, 30)] + \
              [("library", p["game"], 35) for p in todo] + [("package", None, 5)]
    total_weight = sum(w for _, _, w in weights)
    shares, at = {}, 0.0
    for kind, game, w in weights:
        shares[(kind, game)] = (100.0 * at / total_weight, 100.0 * w / total_weight)
        at += w
    print("[ios] one app, games: %s" % (", ".join(GAMES[p["game"]]["name"] for p in todo)), flush=True)
    for p in todo:
        if p["iso"]:
            recompile_step(p["game"], p["iso"], *shares[("recompile", p["game"])])

    stage("configure", "Setting up the %s build of the app (the runtime)" % ("simulator" if simulator else "device"))
    rt_tree = configure(simulator, bundle)
    stage("build", "Compiling the runtime (the first build compiles SDL, FFmpeg and the renderer for arm64, so it takes longer than later ones)")
    ninja(rt_tree, os.path.join(OUT, "runtime-%s-build.log" % variant(simulator)), "ps2EntryRunner", "[ios] runtime",
          *shares[("runtime", None)])
    libs = {}
    for p in todo:
        g = p["game"]
        gen = generated_dir(g)
        stage("configure-game", "Setting up %s's game library" % GAMES[g]["name"])
        tree = configure(simulator, bundle, g, gen)
        stage("build-game", "Compiling %s's game code (the recompiled code from your disc)" % GAMES[g]["name"])
        ninja(tree, os.path.join(OUT, "%s-lib-%s-build.log" % (g, variant(simulator))), "ps2GameLibrary",
              "[ios] %s code" % g.upper(), *shares[("library", g)])
        lib = os.path.join(tree, "lib", "libvcs_game_%s.dylib" % g)
        if not os.path.isfile(lib):
            die("the build made no %s" % os.path.relpath(lib, ROOT), "build_failed")
        libs[g] = lib

    built = os.path.join(rt_tree, "app", app_name())
    app = os.path.join(out_dir(simulator), app_name())
    stage("package", "Packaging " + os.path.relpath(app, ROOT))
    shutil.rmtree(app, ignore_errors=True)
    os.makedirs(os.path.dirname(app), exist_ok=True)
    shutil.copytree(built, app, symlinks=True)
    os.makedirs(os.path.join(app, "Frameworks"), exist_ok=True)
    for g, lib in libs.items():
        shutil.copyfile(lib, os.path.join(app, "Frameworks", os.path.basename(lib)))
    app_info(app, {p["game"]: p["why_not"] for p in plan})
    if simulator:  # the simulator takes an ad-hoc signature
        for lib in glob.glob(os.path.join(app, "Frameworks", "*.dylib")):
            run(["codesign", "--force", "--sign", "-", "--timestamp=none", lib])
        run(["codesign", "--force", "--sign", "-", "--timestamp=none", app])
    elif not a.no_sign:
        stage("sign", "Signing")
        sign(app, cfg, cfg.get("device"))
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(app) for f in fs)
    BAR.last = 0.0
    BAR.send(0, 100, 1, 1)
    print("[ios] %s: %.0f MB, %d s" % (os.path.relpath(app, ROOT), size / 1e6, time.time() - started))
    print("It holds code recompiled from your own disc(s): for your own devices only, never share it.")
    event(result="ok", path=app.replace(os.sep, "/"), size=size, games=sorted(libs))


# --- device / simulator actions --------------------------------------------------------------------------------------

def bundle_id(cfg):
    b = cfg.get("bundle_id")
    if not b:
        die("not set up: python3 tools/ios.py setup", "not_set_up")
    return b


def install(a):
    cfg = load_local()
    app = os.path.join(out_dir(False), app_name())
    if not os.path.isdir(app):
        die("no app at %s: python3 tools/ios.py build \"<your disc>.iso\"" % os.path.relpath(app, ROOT), "no_app")
    dev = pick_device(a.device, cfg)
    stage("install", "Installing on %s" % dev["name"])
    run_device(["xcrun", "devicectl", "device", "install", "app", "--device", dev["udid"], app])
    print("Installed. First start: Settings > General > VPN & Device Management > trust your developer certificate "
          "(once per certificate); Developer Mode must be on.")
    event(result="ok", device=dev["udid"])


def simulator_run(cfg):
    app = os.path.join(out_dir(True), app_name())
    if not os.path.isdir(app):
        die("no simulator app: python3 tools/ios.py build --simulator", "no_app")
    with open(os.path.join(app, "Info.plist"), "rb") as f:
        bid = plistlib.load(f)["CFBundleIdentifier"]
    run(["xcrun", "simctl", "install", "booted", app])
    run(["xcrun", "simctl", "launch", "booted", bid])


def run_app(a):
    cfg = load_local()
    if a.simulator:
        simulator_run(cfg)
        return
    dev = pick_device(a.device, cfg)
    cmd = ["xcrun", "devicectl", "device", "process", "launch", "--device", dev["udid"], "--terminate-existing"]
    if a.console:
        cmd.append("--console")
    run_device(cmd + [bundle_id(cfg)])


def log(a):
    cfg = load_local()
    dev = pick_device(a.device, cfg)
    local = os.path.join(OUT, "logs")
    os.makedirs(local, exist_ok=True)
    seen = 0
    while True:
        dest = os.path.join(local, "game.log")
        r = run(["xcrun", "devicectl", "device", "copy", "from", "--device", dev["udid"], "--domain-type",
                 "appDataContainer", "--domain-identifier", bundle_id(cfg), "--source", "Documents/logs/game.log",
                 "--destination", dest, "--quiet"], check=False, stdout=subprocess.DEVNULL)
        if r.returncode == 0 and os.path.isfile(dest):
            with open(dest, encoding="utf-8", errors="replace") as f:
                text = f.read()
            sys.stdout.write(text[seen:] if len(text) >= seen else text)
            sys.stdout.flush()
            seen = len(text)
        elif not a.follow:
            die("no log on the device yet (start the app once)")
        if not a.follow:
            break
        time.sleep(3)


def push_disc(a):
    cfg = load_local()
    iso = a.iso[0] if a.iso else None
    if not iso or not os.path.isfile(iso):
        die("push-disc needs your disc image: python3 tools/ios.py push-disc [--game vcs|lcs] /path/to/your.iso")
    game = a.game if a.game in GAMES else None
    if not game:  # the disc says which game it is
        import preflight
        game, error = preflight.resolve_game(iso, None)
        if error or game not in GAMES:
            die(error or "this disc is not Vice City Stories or Liberty City Stories: say which with --game vcs|lcs")
    dev = pick_device(a.device, cfg)
    name = GAMES[game]["disc_name"]
    stage("push", "Copying %s (%s) to %s (%.1f GB)" % (os.path.basename(iso), GAMES[game]["name"], dev["name"],
                                                      os.path.getsize(iso) / 1e9))
    print("Do not interrupt the copy: a stopped copy leaves a short file (the app refuses it as incomplete).", flush=True)
    run(["xcrun", "devicectl", "device", "copy", "to", "--device", dev["udid"], "--domain-type", "appDataContainer",
         "--domain-identifier", bundle_id(cfg), "--source", iso, "--destination", "Documents/" + name])
    print("Copied as Documents/%s. The app's launcher finds it there (when no other disc was chosen for the game)." % name)


def list_devices(a):
    found = devices(simulators=a.simulators)
    if a.json:
        print(json.dumps(found))
        event(result="ok", devices=found)
        return
    if not found:
        print("No iPhone / iPad known to Xcode." + ("" if a.simulators else " (--simulators also lists this Mac's simulators)"))
    for d in found:
        print("%-38s %-24s %-22s %s %s  %s%s" % (d["id"], d["model"], d["name"], "iOS" if d["kind"] == "physical" else "Simulator", d["os"],
                                              d["state"], " - " + d["why"] if d["why"] else ""))
    event(result="ok", devices=found)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["setup", "provision", "build", "install", "run", "log", "push-disc", "devices", "icons"])
    ap.add_argument("--out", help="icons: the folder for the icon files")
    ap.add_argument("iso", nargs="*", help="build: your disc image(s), one per game; push-disc: the disc image")
    ap.add_argument("--game", choices=sorted(GAMES) + ["both"], help="build: the game(s) (default: the discs given, else the games with recompiled code); push-disc: the disc's game")
    ap.add_argument("--device", help="the device: its id (UDID) or name")
    ap.add_argument("--json", action="store_true", help="devices: a JSON list (the launcher)")
    ap.add_argument("--simulators", action="store_true", help="devices: also this Mac's simulators (hidden by default)")
    ap.add_argument("--simulator", action="store_true", help="build / run: the iOS Simulator (arm64)")
    ap.add_argument("--generated", action="append", metavar="[GAME=]DIR", help="the recompiled code's folder (generated, or its ee/): GAME=DIR (vcs=..., lcs=...), or DIR with --game vcs|lcs; repeatable")
    ap.add_argument("--no-lto", action="store_true", help="build / install: the build without LTO (own tree)")
    ap.add_argument("--opt", choices=("quick", "lto"), help="build / install: lto (default) = ThinLTO, quick = no LTO (same as --no-lto)")
    ap.add_argument("--no-sign", action="store_true", help="build: leave the device app unsigned")
    ap.add_argument("--provision", action="store_true", help="setup: let Xcode create the app's provisioning profile")
    ap.add_argument("--team", help="setup / provision: your team id (default: read from the signing certificate)")
    ap.add_argument("--bundle-id", help="setup / provision / build: the app's bundle id (default %s.<team id>)" % BUNDLE_PREFIX)
    ap.add_argument("--console", action="store_true", help="run: stay attached and show the app's output")
    ap.add_argument("--follow", action="store_true", help="log: keep copying the log every few seconds")
    ap.add_argument("--progress", choices=("text", "json"), default="text", help="json: progress events (the launcher)")
    a = ap.parse_args()
    if sys.platform != "darwin" and a.command != "icons":
        die("the iOS app is built on a Mac (Xcode)", "not_macos")
    global LTO
    for g in a.generated or []:
        name, eq, folder = g.partition("=")
        if eq and name in GAMES:
            GENERATED_ARGS[name] = folder
        elif a.game in GAMES:
            GENERATED_ARGS[a.game] = g
        else:
            die("--generated: say which game: --generated vcs=DIR (or lcs=DIR), or give --game vcs|lcs", "ios_failed")
    LTO = not (a.no_lto or a.opt == "quick" or os.environ.get("VCS_IOS_LTO") == "0")
    if a.opt == "lto":
        LTO = True
    if a.progress == "json":
        os.environ["VCS_PROGRESS"] = "json"
    {"setup": setup, "provision": provision_cmd, "build": build, "install": install, "run": run_app, "log": log,
     "push-disc": push_disc, "devices": list_devices, "icons": icons}[a.command](a)


if __name__ == "__main__":
    main()
