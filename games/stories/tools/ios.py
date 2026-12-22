#!/usr/bin/env python3
"""[ios] The iPhone / iPad app of GTA Stories (games/stories/docs/IOS.md). The commands, the signing and the devices are the shared
tools/ios.py's (its help says what each does); here is what differs: one app (GTAStoriesRecompiled.app) for both games, built without
game code, and each game's code as a pack in its Frameworks/ (docs/IOS.md "The game pack").

    python3 games/stories/tools/ios.py setup [--provision]   Xcode, your signing identity, a profile, the device
    python3 games/stories/tools/ios.py provision             only the profile step
    python3 games/stories/tools/ios.py build [DISC ...]      the app with your games, signed. Give the disc(s) you have: a game whose
                                                             recompiled code is missing or old is recompiled first. Without discs:
                                                             every game whose code (generated-vcs/, generated-lcs/) is there
    python3 games/stories/tools/ios.py ipa [DISC ...]        the same without a signature, as an .ipa for your sideload tool
    python3 games/stories/tools/ios.py shell                 the app without any game code as an unsigned .ipa
    python3 games/stories/tools/ios.py pack --game vcs|lcs   your game's pack alone (.iospack), to put into the shell
    python3 games/stories/tools/ios.py insert --shell SHELL.ipa [DISC ...]
                                                             your game(s) put into that shell, as a new unsigned .ipa: on Windows, Linux or
                                                             a Mac, without Xcode. Games you made before go in too
    python3 games/stories/tools/ios.py install | run [--console] | log [--follow] | push-disc ISO | devices | icons

    --game vcs|lcs|both    the game(s) (default: the discs given, else the games whose recompiled code exists)
    --generated GAME=DIR   the recompiled code of a game in another folder; repeatable

Everything is written to build/stories/ios/. A pack, the app and the personal .ipa hold code recompiled from YOUR disc: for your own
devices only, never share them. Only the shell may be given to others. Nothing here uploads anything.
"""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402  the shared toolchain set up for Stories

base = tc.shared("ios")
die, stage = base.die, base.stage
# VCS_IOS_OUT: another output folder (ios_check.py runs against a fake Xcode in a scratch one)
base.OUT = os.environ.get("VCS_IOS_OUT") or os.path.join(tc._BASE_BUILD, "ios")
base.LOCAL = os.path.join(base.OUT, "local.json")
if os.environ.get("VCS_IOS_OUT"):  # SDL's source too: ios_check.py's fake one must not stay in the real build folder
    base.SDL_DIR = os.path.join(base.OUT, "deps", "SDL-" + base.SDL_TAG)
OUT = base.OUT
GAMES = {  # the name a disc gets in the app's Documents is for people: the launcher finds a disc by what is on it
    "vcs": {"name": "Vice City Stories", "disc_name": "GTA Vice City Stories.iso"},
    "lcs": {"name": "Liberty City Stories", "disc_name": "GTA Liberty City Stories.iso"},
}
GENERATED = {g: os.path.join(tc.REPO, "generated-" + g) for g in GAMES}


def icon_scene():
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "launcher"))
    import icon
    return icon.stories_scene()


base.ICON_SCENE = icon_scene


def generated_dir(game, required=True):
    for d in (os.path.join(GENERATED[game], "ee"), GENERATED[game]):
        if os.path.isfile(os.path.join(d, "register_functions.cpp")):
            return os.path.abspath(d)
    if required:
        die("no recompiled code for %s: give the build your disc: python3 games/stories/tools/ios.py build \"%s.iso\"" %
            (GAMES[game]["name"], GAMES[game]["name"]), "no_generated_code")
    return None


def setup_code(_a):
    found = {g: bool(generated_dir(g, required=False)) for g in GAMES}
    print("  recompiled code: %s" % (", ".join(GAMES[g]["name"] for g in GAMES if found[g]) or "none yet: give the build your disc"))
    return [], {"generated": found}


def game_defines(_tree, game, _tables=None):
    return {"SA_GAME": "stories", "VCS_GAME": game or "vcs", "VCS_IOS_GAME_LIBRARY": "ON" if game else "OFF",
            "SA_GENERATED_DIR": generated_dir(game) if game else os.path.join(OUT, "no-generated")}


def app_bundle(a):
    return a.bundle_id or base.load_local().get("bundle_id") or base.DEFAULT_BUNDLE


def disc_game(iso, asked):
    import preflight
    if not os.path.isfile(iso):
        die("the disc image was not found: " + iso, "disc_not_found")
    game, error = preflight.resolve_game(iso, asked if asked in GAMES else None)
    if error or game not in GAMES:
        die(error or "this disc is not Vice City Stories or Liberty City Stories (USA): " + iso, "wrong_disc")
    return game


def chosen_games(a):
    """{game: its disc or None} the app gets: the discs given, --game, else every game whose recompiled code is there."""
    discs = {}
    for iso in a.iso or []:
        game = disc_game(iso, a.game)
        if game in discs:
            die("two discs for %s: give one disc a game" % GAMES[game]["name"], "wrong_disc")
        discs[game] = iso
    asked = list(GAMES) if a.game == "both" else [a.game] if a.game else []
    chosen = [g for g in GAMES if g in discs or g in asked] or [g for g in GAMES if generated_dir(g, required=False)]
    if not chosen:
        die("no game to build: give your disc(s): python3 games/stories/tools/ios.py build \"<your disc>.iso\"", "no_generated_code")
    for g in chosen:
        if g not in discs:
            generated_dir(g)
    return {g: discs.get(g) for g in chosen}


def recompile(game, iso):
    script = os.path.join(tc.STORIES, "tools", "recompile.py")
    if subprocess.run([sys.executable, script, "--game", game, "--check"], capture_output=True).returncode == 0:
        print("[ios] %s: the recompiled code is current" % GAMES[game]["name"], flush=True)
        return
    stage("recompile", "Recompiling %s from your disc" % GAMES[game]["name"])
    if subprocess.run([sys.executable, script, "--game", game, iso], cwd=tc.REPO).returncode != 0:
        die("recompiling %s failed (see the output above)" % GAMES[game]["name"], "recompiler_failed")


def build(a):
    games, bundle = chosen_games(a), app_bundle(a)
    for g, iso in games.items():
        if iso:
            recompile(g, iso)
    base.make_app(a, list(games), bundle)


def pack(a):
    for g, iso in chosen_games(a).items():
        if iso:
            recompile(g, iso)
        base.write_game_pack(a, g)


def insert(a):
    """The shell with the player's own packs, without Xcode: what the launcher's "Make my iPhone app" runs."""
    def choose(takes):
        games = chosen_games(a)
        for g, iso in games.items():
            base.check_app_takes(takes, g)
            if iso:
                recompile(g, iso)
        script = os.path.join(tc.STORIES, "tools", "recompile.py")
        # the other game: only when its code was made before and is current
        return list(games) + [g for g in ([] if a.game else takes["games"]) if g in GAMES and g not in games and generated_dir(g, required=False)
                              and subprocess.run([sys.executable, script, "--game", g, "--check"], capture_output=True).returncode == 0]

    base.insert_games(a, choose)


def provision(a):
    """Only the profile step of `setup --provision`."""
    cfg = base.load_local()
    team = a.team or cfg.get("team") or next((i[2] for i in base.identities() if i[2]), None)
    if not team:
        die("no team known: python3 games/stories/tools/ios.py setup first (or --team <TEAMID>)", "not_set_up")
    bundle = a.bundle_id or cfg.get("bundle_id") or base.DEFAULT_BUNDLE + "." + team.lower()
    base.provision(team, bundle, base.pick_device(a.device, cfg, required=False))
    base.save_local(dict(cfg, team=team, bundle_id=bundle))
    base.event(result="ok", team=team, bundle_id=bundle)


def push_disc(a):
    if not a.iso or not os.path.isfile(a.iso[0]):
        die("push-disc needs your disc image: python3 games/stories/tools/ios.py push-disc /path/to/your.iso", "disc_not_found")
    cfg, iso = base.load_local(), a.iso[0]
    game = a.game if a.game in GAMES else disc_game(iso, None)
    dev, name = base.pick_device(a.device, cfg), GAMES[game]["disc_name"]
    stage("push", "Copying %s (%s) to %s (%.1f GB)" % (os.path.basename(iso), GAMES[game]["name"], dev["name"], os.path.getsize(iso) / 1e9))
    print("Do not interrupt the copy: a stopped copy leaves a short file (the app refuses it as incomplete).", flush=True)
    base.run(["xcrun", "devicectl", "device", "copy", "to", "--device", dev["udid"], "--domain-type", "appDataContainer",
              "--domain-identifier", base.bundle_id(cfg), "--source", iso, "--destination", "Documents/" + name])
    print("Copied as Documents/%s. The app's launcher finds it there (when no other disc was chosen for the game)." % name)


def main():
    ap = base.ios_parser(__doc__, more=("provision",), discs="*")
    ap.add_argument("--game", choices=sorted(GAMES) + ["both"], help="the game(s)")
    ap.add_argument("--generated", action="append", metavar="[GAME=]DIR", help="a game's recompiled code in another folder; repeatable")
    a = ap.parse_args()
    if a.progress == "json":
        tc.set_json_progress()
    for given in a.generated or []:
        game, eq, folder = given.partition("=")
        if eq and game in GAMES:
            GENERATED[game] = folder
        elif a.game in GAMES:
            GENERATED[a.game] = given
        else:
            die("--generated: say which game: --generated vcs=DIR (or lcs=DIR)")
    base.GAMES, base.DISC_PICTURE = GAMES, False
    base.setup_code, base.generated_dir, base.game_defines, base.check_app_tree = setup_code, generated_dir, game_defines, lambda *_: None
    base.run_command(a, {"build": build, "ipa": lambda a: base.ipa(a, build), "insert": insert, "pack": pack, "provision": provision,
                   "push-disc": push_disc})


if __name__ == "__main__":
    main()
