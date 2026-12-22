"""The shared toolchain (tools/toolchain.py of the repository) set up for GTA Stories: `import toolchain as tc` in this folder gives
that module, with the names below changed to Stories' own. Nothing is built or found here: only what differs from San Andreas is.

- the game: vcs, or lcs (VCS_TOOLS_GAME, set by build.py --game before this is imported)
- the folders: build/stories/ (LCS: build/stories/lcs/) or VCS_BUILD_DIR / .vcs-build-dir; tc.ROOT is the repository, tc.STORIES
  is games/stories/; the settings file is vcs.ini
- the environment: every VCS_X of Stories (VCS_CPU, VCS_TOOLCHAIN, VCS_PROGRESS, ...) is also given as the SA_X the shared tools read
- the events for the launcher keep their "@vcs " prefix
"""
import os
import shutil
import subprocess
import sys

STORIES = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(os.path.dirname(STORIES))
if os.path.join(REPO, "tools") not in sys.path:
    sys.path.append(os.path.join(REPO, "tools"))
import games  # noqa: E402  the shared descriptions (tools/games.py): the loader of the shared toolchain too

GAMES = ("vcs", "lcs")
GAME = (os.environ.get("VCS_TOOLS_GAME") or "vcs").strip().lower()
if GAME not in GAMES:
    sys.exit("[build] unknown game %r (VCS_TOOLS_GAME): %s" % (GAME, ", ".join(GAMES)))

# GTA Stories Recompiled is its own app: its releases are published here and its updater only ever asks here. tools/package_source.py writes
# it into RELEASE.json; tools/update.py checks it; the assets are named <ASSET_PREFIX><version>-...
RELEASE_REPOSITORY = "batinium/gta-stories-recompiled"
# its earlier names (GitHub redirects them): a RELEASE.json that still names one is ours
RELEASE_REPOSITORY_OLD = ("batinium/gta-vcs-recomp-android", "batinium/gta-lcs-recomp")
ASSET_PREFIX = "GTA-Stories-Recompiled-"
ASSET_PREFIX_OLD = "GTA-Stories-Recomp-"  # an install that knows only the old name finds updates

DEFAULT_BUILD = os.path.join(REPO, "build", "stories")
BUILD_POINTER = os.path.join(STORIES, ".vcs-build-dir")

for _name, _value in list(os.environ.items()):  # Stories' names for the shared tools' switches
    if _name.startswith("VCS_"):
        os.environ["SA_" + _name[4:]] = _value
os.environ.pop("SA_TOOLS_GAME", None)
os.environ["RECOMP_GAME"] = "stories"  # the shared tools this runs work for Stories too


def _adopt_old_install():
    """An install of 0.3.4 or older, updated in place, had its files elsewhere: the build folder was build/ (Liberty City in
    build/lcs/) and the chosen build folder's name stood at the top. What the player set there is copied once; nothing is moved."""
    old, new = os.path.join(REPO, "build"), DEFAULT_BUILD
    moves = [(os.path.join(REPO, ".vcs-build-dir"), BUILD_POINTER)]
    if any(os.path.isfile(os.path.join(old, city, "vcs.ini")) for city in ("", "lcs")):
        moves += [(os.path.join(old, city, name), os.path.join(new, city, name)) for city in ("", "lcs") for name in ("vcs.ini", "env.txt")]
        moves.append((os.path.join(old, "launcher.ini"), os.path.join(new, "launcher.ini")))
    for src, dst in moves:
        if os.path.isfile(src) and not os.path.exists(dst):
            try:
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copyfile(src, dst)
            except OSError as e:
                print("[tools] could not copy %s (%s): it is still there" % (src, e))


# LCS builds in a folder of its own inside the build folder (its CMake tree, the `lcs` binary, its vcs.ini), so the two games never
# rebuild over each other; VCS_BUILD_DIR chooses the folder outright for one run.
_adopt_old_install()
_BASE_BUILD = games.read_pointer(BUILD_POINTER) or DEFAULT_BUILD
tc = games.load_toolchain(os.path.join(STORIES, "tools"), os.environ.get("VCS_BUILD_DIR") or
                          (_BASE_BUILD if GAME == "vcs" else os.path.join(_BASE_BUILD, GAME)))
_shared_configure, _shared_test_window = tc.configure, tc.test_window
_progress = sys.modules["progress"]


def game_exe(build_dir):
    """The game of a build tree: the main one (release/) puts it at the top of the build folder, others in their own runtime folder."""
    if os.path.normcase(os.path.abspath(build_dir)) == os.path.normcase(tc.BUILD_DIR):
        return tc.exe(os.path.join(tc.BUILD, GAME))
    return tc.exe(os.path.join(build_dir, "third_party", "PS2Recomp", "ps2xRuntime", GAME))


def tool(name):
    """A script of games/stories/tools, else the shared one of that name."""
    own = os.path.join(STORIES, "tools", name)
    return own if os.path.exists(own) else os.path.join(REPO, "tools", name)


def shared(name):
    """The shared tool `name` (tools/<name>.py) as a module, for this folder's tool of the same name."""
    return games.shared_module(name)


def phone_tool(module, name, commands):
    """This folder's android.py and phone.py: tools/<name>.py for the one app of both cities. `--game vcs|lcs` is the shared tool's
    --title, a disc given alone is its --recompile-if-needed, and `commands` maps the older names of commands and options (to lists)."""
    if module != "__main__":  # imported by a shared tool, which wants the shared one
        sys.modules[module] = games.shared_module(name)
        return
    args, given = [], sys.argv[1:]
    while given:
        word = given.pop(0)
        option, eq, value = word.partition("=")
        if option == "--game" and (value or given[:1]):
            args[:0] = ["--title", value or given.pop(0)]  # before the command: phone.py has its options there
        elif word in commands:
            args += commands[word]
        elif word.lower().endswith((".iso", ".chd", ".bin")) and args and args[-1] in commands.get("", ()):
            args += ["--recompile-if-needed", word]
        else:
            args.append(word)
    tool = os.path.join(REPO, "tools", name + ".py")
    sys.exit(subprocess.call([sys.executable, "-X", "utf8", tool, "--game", "stories"] + args))


def set_json_progress():
    os.environ["VCS_PROGRESS"] = os.environ["SA_PROGRESS"] = "json"


def configure(env, force=False, build_dir=tc.BUILD_DIR, defines=None, afresh=False):
    """The shared configure, for this game: SA_GAME, VCS_GAME and its generated code, whichever the tree does not have yet."""
    want = {"SA_GAME": "stories", "VCS_GAME": GAME}
    want = {k: v for k, v in want.items() if afresh or tc.cached_value(build_dir, k) != v}
    if afresh or not (tc.cached_value(build_dir, "SA_GENERATED_DIR") or "").strip():
        want["SA_GENERATED_DIR"] = os.path.join(REPO, "generated-" + GAME, "ee").replace(os.sep, "/")
    return _shared_configure(env, force, build_dir, dict(want, **(defines or {})), afresh)


def test_window(env, visible=False):
    """The shared test_window with Stories' names for the switches (VCS_FULLSCREEN, ...)."""
    names = ("FULLSCREEN", "KEEP_SETTINGS", "TIMING", "FPS")
    given = {k: env["VCS_" + k] for k in names if "VCS_" + k in env}
    for k, v in given.items():
        env["SA_" + k] = v
    env = _shared_test_window(env, visible)
    for k in names:
        if "SA_" + k in env:
            env["VCS_" + k] = env.pop("SA_" + k)
    return env


def source_version():
    """games/stories/VERSION and the git commit."""
    try:
        with open(os.path.join(STORIES, "VERSION"), encoding="utf-8") as f:
            version = f.read().strip()
    except OSError:
        version = ""
    return {"version": version, "commit": tc.git_commit()}


def game_inputs_hash():
    """The identity of the source both games are built from (tools/freshness.py STORIES_INPUTS)."""
    freshness = shared("freshness")
    return freshness.tree_hash(REPO, freshness.STORIES_INPUTS, freshness.STORIES_SKIP_EXT)


_progress.EVENT_PREFIX = tc.EVENT_PREFIX = "@vcs "
for _name in ("STORIES", "REPO", "GAMES", "GAME", "RELEASE_REPOSITORY", "RELEASE_REPOSITORY_OLD", "ASSET_PREFIX", "ASSET_PREFIX_OLD",
              "DEFAULT_BUILD", "BUILD_POINTER", "_BASE_BUILD", "game_exe", "tool", "shared", "phone_tool", "set_json_progress", "configure", "test_window",
              "source_version", "game_inputs_hash"):
    setattr(tc, _name, globals()[_name])
tc.read_build_pointer = lambda: games.read_pointer(BUILD_POINTER)
tc.ISO_GLOB = {"vcs": "*Vice City Stories*.iso", "lcs": "*Liberty City Stories*.iso"}[GAME]
tc.GAME_TITLE = {"vcs": "Vice City Stories", "lcs": "Liberty City Stories"}[GAME]
tc.ISO_ENV = "VCS_ISO" if GAME == "vcs" else "LCS_ISO"
tc.GAME_INI = os.path.join(tc.BUILD, "vcs.ini")
tc.ROOT_INI = os.path.join(STORIES, "vcs.ini") if GAME == "vcs" else tc.GAME_INI  # games/stories/vcs.ini names VCS's disc
tc.PATHS = dict(tc.PATHS, disc=os.path.join(tc.BUILD, "disc"))  # not San Andreas' disc folder
tc.sa_paths.PATHS["android"] = tc.PATHS["android"] = os.path.join(_BASE_BUILD, "android")  # one app for both cities
tc.TOOLS_DIR = os.path.join(tc.BUILD if os.environ.get("VCS_BUILD_DIR") else _BASE_BUILD, "build-tools")  # one set for both games
tc.VCS_EXE = tc.SA_EXE = os.environ.get("VCS_EXE") or game_exe(tc.BUILD_DIR)
