#!/usr/bin/env python3
"""[android] "Build the app": the Android app, made and signed on your own PC. Nothing built is shared: you build yours.

    python tools/android_apk.py [--auto-key] [--no-setup]

What the PC launcher's "Build the app" button runs (the same steps as `python3 tools/android.py apk`):
  1. preflight : the tools the build needs (tools/preflight.py: all that is missing, with how to get each) and the Windows
                 path length. Something missing: in a terminal it offers the fetch (tools/toolchain_fetch.py, asks y/N); for
                 the launcher (VCS_PROGRESS=json) it never downloads on its own: error code android_tools, whose message
                 starts with the setup command
  2. key       : YOUR signing key (tools/android_keys.py): found, or with --auto-key made for you (a random password in the
                 system's credential store, outside every repository). Without a key and without --auto-key the app is
                 signed with this machine's debug key and the file name says so (-debugsigned)
  3. build     : tools/android.py apk (Gradle + the NDK), then the runtime-only check: the app holds no game code
Prints `@vcs` events for the launcher (tools/toolchain.py): stages, progress, an error code + message, and the result:
  {"result": "ok", "file", "folder", "size", "sha256", "signed": "own" | "debug", "version", "app_id"}
The game library is separate (tools/android_pack.py: your disc -> libvcs_game.so.gz) and for your phone only.

Modelled on tools/android_pack.py; the stage/key design is adapted from gta-sa-ps2-recomp (GPL-3.0, same author).
"""
import argparse
import hashlib
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import android_keys  # noqa: E402
import android_pack as task  # noqa: E402  (event / stage / fail / run: the same progress protocol)
import app_ids  # noqa: E402
import preflight  # noqa: E402
import toolchain_fetch  # noqa: E402

ROOT = task.ROOT
TOOLS = task.TOOLS


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--auto-key", action="store_true", help="no key yet: make yours now (random password in the credential store)")
    ap.add_argument("--no-setup", action="store_true", help="only report missing tools, never offer to fetch them")
    ap.add_argument("--progress", choices=("text", "json"), default="text", help="json = the same as VCS_PROGRESS=json (@vcs events)")
    a = ap.parse_args(argv)
    if a.progress == "json":
        os.environ["VCS_PROGRESS"] = "json"
    toolchain_fetch.apply_env()

    task.stage("preflight", "Checking this PC")
    host = preflight.Host()
    problems = preflight.missing_tools(host, apk=True, root=ROOT)
    if problems and not a.no_setup and toolchain_fetch.is_interactive():
        print(preflight.format_problems(problems, host), flush=True)
        task.stage("setup", "Fetching the missing tools")
        toolchain_fetch.setup(host, apk=True, root=ROOT, adb=True)
        toolchain_fetch.apply_env()
        host = preflight.Host()
        problems = preflight.missing_tools(host, apk=True, root=ROOT)
    if problems:
        task.fail(preflight.format_problems(problems, host), "android_tools")
    problem = preflight.path_problem(ROOT, "apk")
    if problem:
        task.fail(problem, "path_too_long")

    task.stage("key", "Your signing key")
    signed_args = []
    status = android_keys.status()
    if os.environ.get("VCS_SIGN_STORE") or (status["exists"] and status["password_available"]):
        print("[apk] signing with your key (%s)" % (os.environ.get("VCS_SIGN_STORE") or status["keystore"]), flush=True)
    elif a.auto_key:
        try:
            made = android_keys.keygen_auto()
        except android_keys.KeyError_ as e:
            task.fail(str(e), "key_error")
        print("[apk] your key was made: %s (certificate %s). Back it up: python3 tools/android.py key-backup --to DIR"
              % (made["keystore"], made["fingerprint_sha256"][:23] + "..."), flush=True)
        task.event(key="created", keystore=made["keystore"], fingerprint_sha256=made["fingerprint_sha256"])
    else:
        print("[apk] no key of yours yet: the app will be signed with this machine's debug key (named -debugsigned). "
              "python3 tools/android.py keygen --auto makes your key.", flush=True)
        signed_args = ["--debug-key"]

    task.stage("build", "Building the app with Gradle and the Android NDK")
    task.run([os.path.join(TOOLS, "android.py"), "apk"] + signed_args, "The build step", "build_failed", 0, 95)

    task.stage("done", "Checking the file")
    folder = os.path.join(ROOT, "build", "android", "out")
    name = None
    for signed in ("own", "debug"):
        cand = os.path.join(folder, app_ids.apk_file(app_ids.app_version(), signed))
        if os.path.isfile(cand) and (name is None or os.path.getmtime(cand) > os.path.getmtime(name)):
            name = cand
    if not name:
        task.fail("the build made no app in " + folder, "build_failed")
    h = hashlib.sha256()
    with open(name, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    signed = "debug" if name.endswith("-debugsigned.apk") else "own"
    print("[apk] %s (%d MB), signed with %s" % (name, os.path.getsize(name) >> 20, "your key" if signed == "own" else "this machine's debug key"), flush=True)
    task.event(result="ok", file=name.replace(os.sep, "/"), folder=folder.replace(os.sep, "/"), size=os.path.getsize(name),
               sha256=h.hexdigest(), signed=signed, version=app_ids.app_version(), app_id=app_ids.ANDROID_APP_ID)


if __name__ == "__main__":
    main()
