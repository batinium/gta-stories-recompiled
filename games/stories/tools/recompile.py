#!/usr/bin/env python3
"""Recompile the game: your ISO -> generated C++ (generated-vcs/ or generated-lcs/: ee/, vu1/), with the shared recompiler
(third_party/PS2Recomp) and the shared tools/ (vu1_recomp.py, sync_generated.py, make_config.py).

    python tools/recompile.py ["path/to/Grand Theft Auto - Vice City Stories (USA).iso"]

Without an argument the disc is taken from VCS_ISO (LCS_ISO), iso=... in the build folder's vcs.ini, or a '*Vice City
Stories*.iso' ('*Liberty City Stories*.iso') in the repository root. `--check` says whether the generated code is current
(recompile_stamp.json: a hash of the recompiler, its config and the function map). Uses the committed function map
(vcs/data, lcs/data); Ghidra is only needed to redo the analysis (tools/ghidra_analyze.py). To recompile and build in one go:
python tools/build.py --recompile

--game lcs (Liberty City Stories) [--out <folder>] recompiles into <folder>/ee and <folder>/vu1 (default generated-lcs/).
"""
import argparse
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def _game_from_argv():
    """[lcs] --game before toolchain is imported: it picks the game's build folder (toolchain.GAME)."""
    for i, arg in enumerate(sys.argv[1:], 1):
        if arg == "--game" and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
        if arg.startswith("--game="):
            return arg.partition("=")[2]
    return None


if __name__ == "__main__":
    # [android] No --game: the disc's own boot file (SYSTEM.CNF) names the game; --game against the disc is an error
    import preflight
    _game, _error = preflight.game_from_args(sys.argv[1:])
    if _error:
        sys.exit("[recompile] " + _error)
    if _game:
        os.environ["VCS_TOOLS_GAME"] = _game
import toolchain as tc  # noqa: E402

_spec = importlib.util.spec_from_file_location("shared_recompile", os.path.join(tc.ROOT, "tools", "recompile.py"))
shared = importlib.util.module_from_spec(_spec)  # for_recompiler, toml_paths, run_logged (this file has its name)
_spec.loader.exec_module(shared)

GENERATED = os.path.join(tc.REPO, "generated-vcs")  # next to the other games' generated code
ELF_NAMES = {"vcs": "SLUS_215.90", "lcs": "SLUS_214.23"}  # the executable on the disc (<game>/data/<game>.toml is made for that build)

# What the generated code depends on besides the disc: the recompiler (and the runtime headers it compiles in: the
# stub list), the config and function map, and the scripts that translate and sync. A change to any of them means a
# recompile; nothing else does (the runtime and src/ are compiled, not generated).
STAMP_INPUTS = [
    "games/stories/vcs/data",  # stamp_inputs: the game's own
    "third_party/PS2Recomp/ps2xRecomp",
    "third_party/PS2Recomp/ps2xRuntime/include/ps2_call_list.h",
    "third_party/PS2Recomp/ps2xRuntime/include/ps2_runtime_calls.h",
    "third_party/PS2Recomp/ps2xRuntime/include/runtime/ps2_address.h",
    "third_party/PS2Recomp/ps2xRuntime/include/runtime/ps2_memory.h",
    "games/stories/tools/recompile.py",
    "tools/vu1_recomp.py",
    "tools/make_config.py",
]


def step(title, stage_id=None):
    print(f"[recompile] {title}")
    if stage_id:
        tc.stage(stage_id, title[0].upper() + title[1:])


def generated_root(game="vcs", override=None):
    """[lcs] The folder of a game's generated code (ee/, vu1/, recompile_stamp.json): `override` - the folder or its
    ee/ - else generated-<game>/."""
    if override:
        path = os.path.abspath(os.path.expanduser(override)).rstrip(os.sep)
        return os.path.dirname(path) if os.path.basename(path) == "ee" else path
    return GENERATED if game == "vcs" else os.path.join(tc.REPO, "generated-" + game)


def cmake_game_defines(build_dir, root):
    """The CMake value a build tree needs for the generated code in `root`, only when its cache has another folder (tc.configure
    re-runs CMake whenever it is given any; a new tree gets the default folder from it)."""
    have, want = tc.cached_value(build_dir, "SA_GENERATED_DIR"), os.path.join(root, "ee")
    if have is not None and os.path.realpath(have) == os.path.realpath(want):
        return {}
    return {"SA_GENERATED_DIR": want.replace(os.sep, "/")}


def stamp_inputs(game="vcs"):
    """STAMP_INPUTS for `game`: its own data folder instead of vcs/data."""
    return ["games/stories/%s/data" % game] + STAMP_INPUTS[1:]


def inputs_hash(game="vcs"):
    """SHA-1 over the contents of STAMP_INPUTS (line endings normalised: a checkout with CRLF is the same source)."""
    h = hashlib.sha1()
    for rel in stamp_inputs(game):
        path = os.path.join(tc.ROOT, rel)
        files = [path] if os.path.isfile(path) else sorted(
            os.path.join(d, f) for d, _, names in os.walk(path) for f in names if "__pycache__" not in d)
        for f in files:
            h.update(os.path.relpath(f, tc.ROOT).replace(os.sep, "/").encode())
            with open(f, "rb") as fh:
                h.update(fh.read().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def read_stamp(root=GENERATED):
    try:
        with open(os.path.join(root, "recompile_stamp.json"), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def why_recompile(game="vcs", root=None):
    """None when generated/ came from this source's recompiler and config, else the reason (for people and the
    launcher). The disc doesn't count: only one build of it is supported, and recompile checks that.
    [lcs] Another game: its folder (generated_root), its game/<game> in the hash."""
    root = root or generated_root(game)
    if not os.path.isfile(os.path.join(root, "ee", "register_functions.cpp")):
        return "no generated code yet"
    needs_vu1 = game == "vcs" or os.path.isfile(os.path.join(tc.STORIES, game, "data", "vu1_uploads.txt"))
    if needs_vu1 and not os.path.isfile(os.path.join(root, "vu1", "vu1_compiled.cpp")):
        return "no compiled VU1 microcode yet"
    stamp = read_stamp(root)
    if not stamp:
        return "the generated code has no stamp (made before stamps existed)"
    if stamp.get("game", "vcs") != game:
        return "the generated code is %s's, not %s's" % (stamp.get("game", "vcs"), game)
    if stamp.get("inputs") != inputs_hash(game):
        return "the recompiler, its config or the function map changed" + ("" if game == "vcs" else " (games/stories/%s/data)" % game)
    return None


def write_stamp(game="vcs", root=GENERATED):
    os.makedirs(root, exist_ok=True)
    info = {"inputs": inputs_hash(game), "source": tc.source_version(), "time": int(time.time())}
    if game != "vcs":
        info["game"] = game  # [lcs]
    with open(os.path.join(root, "recompile_stamp.json"), "w", encoding="utf-8") as f:
        json.dump(info, f, indent=1)


def merge_analysis(game, elf_name, export, analyzer):
    """<game>/data/<game>.toml and functions.csv from Ghidra's export and the analyzer's output, with overrides.toml."""
    import make_config
    data = "games/stories/%s/data/" % game
    make_config.GAME, make_config.ELF_NAME = game, elf_name
    make_config.ROOT_OUT, make_config.CSV_OUT = data + game + ".toml", data + "functions.csv"
    make_config.EXTRA_CSV, make_config.OVERRIDES = data + "extra_functions.csv", data + "overrides.toml"
    os.chdir(tc.ROOT)  # its paths, and those of the runtime's sources it reads, are the repository's
    make_config.main(export, analyzer)


def recompile(iso, env=None, verbose=False, game="vcs", out_dir=None):
    """`game`'s executable from `iso`, <game>/data/<game>.toml -> out_dir/ee, out_dir/vu1 (default generated-<game>/) and the stamp."""
    env = env or tc.build_env()
    if game not in ELF_NAMES:
        tc.fail("unknown game %s (known: %s)" % (game, ", ".join(ELF_NAMES)))
    if not iso and tc.GAME != game:
        tc.fail("--game %s needs the disc image" % game)
    iso = tc.find_iso(iso)
    out_dir = generated_root(game, out_dir)
    if game != "vcs" and os.path.normcase(out_dir) == os.path.normcase(GENERATED):
        tc.fail("--out must not be generated-vcs/ (VCS's code)")
    elf_name = ELF_NAMES[game]
    elf = os.path.join(tc.BUILD, "elf", elf_name)
    os.makedirs(os.path.dirname(elf), exist_ok=True)

    step("extracting %s from %s" % (elf_name, os.path.basename(iso)), "disc")
    extract = ["elf", iso, elf] if game == "vcs" else ["extract", iso, elf_name, elf]
    if subprocess.run(tc.PY + [tc.tool("vcs_disc.py")] + extract, cwd=tc.STORIES).returncode != 0:
        tc.fail("could not extract %s from %s" % (elf_name, iso), "wrong_disc")

    # Always (re)build the recompiler: it compiles in the runtime's stub list (ps2_call_list.h), so a stale
    # binary silently ignores new stubs.
    tc.configure(env, defines=cmake_game_defines(tc.BUILD_DIR, out_dir) if tc.GAME == game else None)
    step("building the recompiler", "recompiler")
    if not tc.cmake_build(env, "ps2_recomp", "build_recomp.log", verbose):
        tc.fail("recompiler build failed", "recompiler_failed", os.path.join(tc.BUILD, "build_recomp.log"))

    export = os.path.join(tc.STORIES, "ghidra", "export", "ghidra_export.toml")
    analyzer = os.path.join(tc.BUILD, "analyzer", "analyzer.toml")
    if game == "vcs" and os.path.isfile(export) and os.path.isfile(analyzer):
        step("merging the analysis exports into vcs/data/vcs.toml")
        merge_analysis(game, elf_name, export, analyzer)

    # Generate into a scratch dir, then copy only changed files so rebuilds stay incremental.
    step("translating MIPS to C++", "translate")
    fresh = {part: os.path.join(tc.BUILD, "fresh_" + part) for part in ("ee", "vu1")}
    for folder in fresh.values():
        shutil.rmtree(folder, ignore_errors=True)
    with open(os.path.join(tc.STORIES, game, "data", game + ".toml"), encoding="utf-8") as f:
        config = shared.toml_paths(f.read(), elf, fresh["ee"])
    fresh_toml = os.path.join(tc.BUILD, game + "_fresh.toml")
    with open(fresh_toml, "w", encoding="utf-8") as f:
        f.write(config)
    log = os.path.join(tc.BUILD, "recomp.log")
    shared.run_logged([tc.RECOMP_EXE, shared.for_recompiler(fresh_toml)], log, "recompiler", cwd=tc.BUILD)
    with open(log, encoding="utf-8", errors="replace") as f:
        for line in f:
            if "Warnings:" in line:
                print("  " + line.strip())

    # VU1 microcode -> C++ (runs instead of the VU1 interpreter while VU1 memory holds exactly that code)
    uploads = os.path.join(tc.STORIES, game, "data", "vu1_uploads.txt")
    if os.path.isfile(uploads):
        step("compiling VU1 microcode", "vu1")
        os.makedirs(fresh["vu1"])
        done = subprocess.run(tc.PY + [tc.tool("vu1_recomp.py"), elf, os.path.join(fresh["vu1"], "vu1_compiled.cpp"), uploads],
                              cwd=tc.ROOT, capture_output=True, text=True)
        if done.returncode != 0:
            print(done.stdout[-2000:] + done.stderr[-2000:])
            tc.fail("vu1_recomp failed", "recompiler_failed")
        print("  " + (done.stdout.strip().splitlines() or [""])[-1])
    for part, folder in fresh.items():
        if os.path.isdir(folder):
            subprocess.run(tc.PY + [tc.tool("sync_generated.py"), folder, os.path.join(out_dir, part)], cwd=tc.ROOT, check=True)
    write_stamp(game, out_dir)
    step("done: " + tc.show(out_dir))
    return out_dir


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iso", nargs="?", help="your Vice City Stories (USA) disc image (--game lcs: Liberty City Stories)")
    ap.add_argument("-v", "--verbose", action="store_true", help="show all build output")
    ap.add_argument("--game", choices=tuple(ELF_NAMES),
                    help="vcs or lcs (default: the game the disc is, read from its SYSTEM.CNF; else vcs)")
    ap.add_argument("--out", help="with --game lcs: the folder for its generated code (default generated-lcs/)")
    ap.add_argument("--check", action="store_true", help="only say whether the generated code is current (exit 0) or not (1)")
    a = ap.parse_args()
    a.game = a.game or tc.GAME  # [android] tc.GAME: the game picked from the disc above (else vcs)
    if a.out and a.game == "vcs":
        ap.error("--out is for --game lcs (VCS's generated code is generated-vcs/)")
    if a.check:
        why = why_recompile(a.game, generated_root(a.game, a.out))
        print("[recompile] " + ("needed: " + why if why else "generated code is current"))
        sys.exit(1 if why else 0)
    import preflight  # [android] Windows: the build tree's longest path against the 260-character limit
    preflight.require_short_path(tc.ROOT, "recompile", build_dir=tc.BUILD)
    tc.fix_future_files()  # as build.py: else Ninja re-runs CMake until it gives up
    recompile(a.iso, verbose=a.verbose, game=a.game, out_dir=a.out)


if __name__ == "__main__":
    main()
