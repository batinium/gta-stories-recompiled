#!/usr/bin/env python3
"""Shared code gate: one copy of game-neutral code, used by every game (docs/SHARED_CODE.md).

    python3 tools/check_shared_code.py               report, exit 1 on a new problem (gate `shared_code`, commit set)
    python3 tools/check_shared_code.py --list [SECTION]   what is baselined today, with the reason: the migration worklist
    python3 tools/check_shared_code.py --update      rewrite the baseline (orchestrator only, after a merge; refuses to
                                                     grow it unless --allow-growth --reason '<sentence>')

The repository holds two games on one code base: San Andreas (src/game, src/main.cpp, src/android, src/ios) and the games
under games/<name>/ (Bully). Everything else is shared: src/ui, src/settings, src/render, src/rhi, src/util, src/platform,
src/debug, src/disc, src/net, src/sound, launcher/, tools/ and src/core/ (what moves out of src/game/ for both games).

Rules (each message points to docs/SHARED_CODE.md):
  shared-clone       duplicated code (the clone rule of tools/check_duplicates.py: >= 120 normalized tokens in 2 places or
                     >= 60 in 4) between a game folder games/<g>/ and any file outside it.
  shared-name        a file-local helper in games/<g>/ under a name a file outside it defines too (or the other way round).
  shared-body        a function in games/<g>/ with the same normalized body as one outside it (a renamed copy).
  game-uses-sa       a games/<g>/ file includes, or its game.cmake compiles, a file of San Andreas' folder src/game/. A file
                     both games use is shared: it moves to a shared folder (core/) first.
  shared-uses-game   a shared file includes a game's file (src/game/..., games/...): shared code knows no game.
  shared-game-check  a shared file asks which game it runs in (SA_LAUNCHER_BULLY, BULLY_*, "bully" / "sa" compared, isBully ...):
                     the game hands its differences in through its host interface instead.
  shared-address     a guest address literal on a guest-memory line (rdram, rd32, wr32, guest, replaceFunction ...) in a
                     shared file: addresses belong to the game's own folder.
  shared-reason      a baselined entry without a reason (a sentence of >= 3 words, or "to migrate: <step or home>").
  shared-ok-reason   a `shared-ok` marker without a reason.
Everything found when the rule came in is in tools/shared_code_baseline.json, with a reason each; it may only shrink. A
deliberate exception carries `shared-ok: <reason>` on its line or one of the 3 lines above it (a sentence: why it must stay).
"""
import argparse
import collections
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codeindex as ci  # noqa: E402
import check_duplicates as cd  # noqa: E402
import parked  # noqa: E402

ROOT = ci.ROOT
BASELINE = os.path.join(ROOT, "tools", "shared_code_baseline.json")
DOC = "docs/SHARED_CODE.md"
GAMES = ci.GAMES_DIR
SA_PLACES = ci.SA_PLACES
# shared places: no game's files, addresses or "which game" tests here
SHARED_PLACES = ("src/core/", "core/", "src/ui/", "src/settings/", "src/render/", "src/rhi/", "src/util/", "src/platform/", "src/debug/",
                 "src/disc/", "src/net/", "src/sound/", "launcher/")
C_EXT = (".cpp", ".cc", ".c", ".h", ".hpp", ".mm", ".m", ".inc")
MARK = "shared-ok"
MIGRATE = cd.MIGRATE
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)
CMAKE_SRC_RE = re.compile(r"src/game/[\w./+-]+")
GAME_CHECK_RE = re.compile(r'\b(?:SA_LAUNCHER_BULLY|SA_GAME_IS_\w+|isBully|isSanAndreas|BULLY_[A-Z0-9_]+)\b|'
                           r'\bkGame\s*\.\s*id\s*\)?\s*[!=]=|\bgame(?:Id|Name)?\s*\(\s*\)\s*[!=]=|[!=]=\s*"(?:bully|sa)"')
GUEST_HINT_RE = re.compile(r"\b(?:rdram|rd8|rd16|rd32|rdf|rdF|wr8|wr16|wr32|wrf|guest\w*|replaceFunction|lookupFunction|"
                           r"ps2GameFunction|ps2OriginalFunction|core::hook|PS2_RAM_\w+)\b|\bram\s*\[")


# ---- where a file belongs --------------------------------------------------------------------------------------------
def game_of(rel):
    """'bully' for games/bully/..., 'sa' for San Andreas' places, '' for shared code."""
    if rel.startswith(GAMES + "/"):
        parts = rel.split("/")
        return parts[1] if len(parts) > 2 else ""
    if rel.startswith(SA_PLACES):
        return "sa"
    return ""


def is_shared(rel):
    return rel.startswith(SHARED_PLACES)


def games_files(root):
    """C / C++ / Python files under games/ (tracked + untracked, not ignored)."""
    # a parked folder (tools/parked_paths.txt: a game not yet ported onto the shared code) is left out until its stage
    return [f for f in ci.list_under(root, [GAMES]) if f.endswith(C_EXT + ci.PY_EXT) and "/__pycache__/" not in f
            and not parked.is_parked(f, "shared_code", root)]


def game_cmakes(root):
    gdir = os.path.join(root, GAMES)
    out = []
    if os.path.isdir(gdir):
        for g in sorted(os.listdir(gdir)):
            p = os.path.join(gdir, g, "game.cmake")
            if os.path.isfile(p) and not parked.is_parked("%s/%s/game.cmake" % (GAMES, g), "shared_code", root):
                out.append("%s/%s/game.cmake" % (GAMES, g))
    return out


def index_with_games(root, cache=True):
    index = ci.load(root, cache=cache)
    gcache = os.path.join(root, "build", "cache", "codeindex_games.pickle") if cache else False
    gidx = ci.load(root, cache=gcache, files=games_files(root))
    merged = dict(index)
    merged.update(gidx)
    return merged


_text = {}


def text_of(root, rel):
    if rel not in _text:
        _text[rel] = ci.text_or_empty(os.path.join(root, rel))
    return _text[rel]


def ok_marked(root, rel, a, b=None):
    lines = text_of(root, rel).split("\n")
    b = a + 1 if b is None else b
    return any(MARK in lines[i] for i in range(max(0, a - 4), min(len(lines), b)))


def code_without_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


# ---- the current state -----------------------------------------------------------------------------------------------
def cross(files):
    """files of one finding span a game folder and something outside it"""
    gs = {game_of(f) if f.startswith(GAMES + "/") else "*" + (game_of(f) or "shared") for f in files}
    return any(f.startswith(GAMES + "/") for f in files) and len(gs) >= 2


def clone_state(index, root):
    classes = cd.mark_shapes(cd.clone_classes(index), index, root)
    return [c for c in classes if cd.over_threshold(c) and cross(c["files"])]


# Each game defines the functions of a host interface once (ui/menu_host.h: ui::host::say ...): the same name in every game is
# the design, not a copy. Namespaces listed here are such interfaces.
HOST_NAMESPACES = ("ui::host::", "core::host::", "host::")
PLAIN_WORD = re.compile(r"[a-z]+")


def cross_names(index):
    """cross-game same-name helpers. Left out: the functions of a host interface (HOST_NAMESPACES), and names of one plain
    lowercase word (read, write, say, start ...), which name too many unrelated things to mean a copy."""
    out = {}
    for name, files in cd.same_name_state(index).items():
        simple = name.split("::")[-1]
        if ("::" not in name and PLAIN_WORD.fullmatch(simple)) or name.startswith(HOST_NAMESPACES):
            continue
        keep = {}
        for rel, v in files.items():
            quals = [f.get("qual", "") for f in index[rel]["funcs"] if f["name"] == simple]
            if quals and all(q.startswith(HOST_NAMESPACES) for q in quals):
                continue
            keep[rel] = v
        if len(keep) >= 2 and cross(keep):
            out[name] = keep
    return out


def same_body_state(index):
    return {k: v for k, v in cd.body_state(index).items() if cross(v)}


def game_uses_sa_state(root, index):
    """{game: {src/game file: [users]}}"""
    out = collections.defaultdict(lambda: collections.defaultdict(list))
    for rel in index:
        g = game_of(rel)
        if not rel.startswith(GAMES + "/") or not g or not rel.endswith(C_EXT):
            continue
        text = text_of(root, rel)
        for m in INCLUDE_RE.finditer(text):
            inc = m.group(1)
            if inc.startswith("game/"):
                line = text.count("\n", 0, m.start()) + 1
                if not ok_marked(root, rel, line):
                    out[g]["src/" + inc].append("%s:%d" % (rel, line))
    for rel in game_cmakes(root):
        g = rel.split("/")[1]
        text = text_of(root, rel)
        for m in CMAKE_SRC_RE.finditer(text):
            line = text.count("\n", 0, m.start()) + 1
            if not ok_marked(root, rel, line):
                out[g][m.group(0)].append("%s:%d" % (rel, line))
    return {g: {f: sorted(set(u)) for f, u in sorted(fs.items())} for g, fs in sorted(out.items())}


def shared_uses_game_state(root, index):
    """{shared file: [included game files]}"""
    out = {}
    for rel in index:
        if not is_shared(rel) or not rel.endswith(C_EXT):
            continue
        text = text_of(root, rel)
        hits = []
        for m in INCLUDE_RE.finditer(text):
            inc = m.group(1)
            norm = os.path.normpath(os.path.join(os.path.dirname(rel), inc)).replace(os.sep, "/")
            target = "src/" + inc if inc.startswith("game/") else norm if (GAMES + "/") in inc else ""
            if target and not ok_marked(root, rel, text.count("\n", 0, m.start()) + 1):
                hits.append(target)
        if hits:
            out[rel] = sorted(set(hits))
    return out


def line_hits(root, index, pattern, use_addrlits=False):
    """{shared file: [lines]} of game checks (pattern on the code without comments) or of guest addresses on guest lines"""
    out = {}
    for rel, d in index.items():
        if not is_shared(rel) or not rel.endswith(C_EXT):
            continue
        text = text_of(root, rel)
        lines = code_without_comments(text).split("\n")
        if use_addrlits:
            cand = sorted({ln for k, ln in d.get("addrlits", []) if k.startswith("0x")})
            hits = [ln for ln in cand if ln - 1 < len(lines) and pattern.search(lines[ln - 1])]
        else:
            if not pattern.search(code_without_comments(text)):
                continue
            hits = [i + 1 for i, s in enumerate(lines) if pattern.search(s)]
        hits = [ln for ln in hits if not ok_marked(root, rel, ln)]
        if hits:
            out[rel] = hits
    return out


def shared_state(index, root):
    return {
        "clones": clone_state(index, root),
        "same_name": cross_names(index),
        "same_body": same_body_state(index),
        "game_uses_sa": game_uses_sa_state(root, index),
        "shared_uses_game": shared_uses_game_state(root, index),
        "game_checks": line_hits(root, index, GAME_CHECK_RE),
        "addresses": line_hits(root, index, GUEST_HINT_RE, use_addrlits=True),
    }


# ---- baseline --------------------------------------------------------------------------------------------------------
reason_ok = cd.reason_ok  # a sentence: at least 3 words


def baseline_of(state, old, reason, note):
    """the state as a baseline; reasons kept from `old` for entries that stay, `reason` for new ones"""
    old = old or {}

    def keep(section, key, default):
        e = old.get(section, {})
        r = e.get(key, {}).get("reason") if isinstance(e, dict) else None
        return r if reason_ok(r) else default

    old_clone_reason = {}
    for c in old.get("clones", []):
        for k in c.get("keys", []):
            old_clone_reason[k] = c.get("reason", "")
    clones = []
    for c in state["clones"]:
        r = next((old_clone_reason[k] for k in c["keys"] if reason_ok(old_clone_reason.get(k))), reason)
        clones.append({"tokens": c["tokens"], "copies": c["copies"], "files": c["files"],
                       "where": ["%s:%d-%d" % (m[0], m[1], m[2]) for m in c["members"]][:6], "keys": c["keys"], "reason": r})
    base = {"version": 1, "note": note, "doc": DOC, "clones": clones}
    base["same_name"] = {k: {"files": sorted(v), "reason": keep("same_name", k, reason)} for k, v in sorted(state["same_name"].items())}
    base["same_body"] = {k: {"files": sorted(v), "reason": keep("same_body", k, reason)} for k, v in sorted(state["same_body"].items())}
    base["game_uses_sa"] = {}
    for g, fs in state["game_uses_sa"].items():
        og = old.get("game_uses_sa", {}).get(g, {})
        base["game_uses_sa"][g] = {f: {"users": u, "reason": og.get(f, {}).get("reason") if reason_ok(og.get(f, {}).get("reason")) else reason}
                                   for f, u in fs.items()}
    base["shared_uses_game"] = {k: {"includes": v, "reason": keep("shared_uses_game", k, reason)}
                                for k, v in sorted(state["shared_uses_game"].items())}
    base["game_checks"] = {k: {"count": len(v), "reason": keep("game_checks", k, reason)} for k, v in sorted(state["game_checks"].items())}
    base["addresses"] = {k: {"count": len(v), "reason": keep("addresses", k, reason)} for k, v in sorted(state["addresses"].items())}
    return base


def baseline_items(base):
    """(section, label, reason) of every baselined entry"""
    for c in base.get("clones", []):
        yield "clones", "%d tokens x%d: %s" % (c["tokens"], c["copies"], " | ".join(c["where"][:4])), c.get("reason", "")
    for s in ("same_name", "same_body"):
        for k, e in base.get(s, {}).items():
            yield s, "%s: %s" % (k, ", ".join(e["files"])), e.get("reason", "")
    for g, fs in base.get("game_uses_sa", {}).items():
        for f, e in fs.items():
            yield "game_uses_sa", "%s uses %s (%s)" % (g, f, ", ".join(e["users"][:3]) + (" ..." if len(e["users"]) > 3 else "")), e.get("reason", "")
    for k, e in base.get("shared_uses_game", {}).items():
        yield "shared_uses_game", "%s includes %s" % (k, ", ".join(e["includes"])), e.get("reason", "")
    for s in ("game_checks", "addresses"):
        for k, e in base.get(s, {}).items():
            yield s, "%s (%d)" % (k, e["count"]), e.get("reason", "")


load_baseline = cd.load_baseline
write_json = cd.write_json
# ---- the gate --------------------------------------------------------------------------------------------------------
def find_problems(state, base, index, root):
    problems, notes = [], []

    def add(rule, path, msg, section):
        problems.append({"rule": rule, "path": path, "message": "%s (%s, \"%s\")" % (msg, DOC, section)})

    # clones
    key_to = {}
    for i, b in enumerate(base.get("clones", [])):
        for k in b["keys"]:
            key_to[k] = i
    seen = set()
    for c in state["clones"]:
        hit = {key_to[k] for k in c["keys"] if k in key_to}
        if hit:
            seen |= hit
            bfiles = set().union(*(base["clones"][i]["files"] for i in hit))
            bcopies = sum(base["clones"][i]["copies"] for i in hit)
            new_members = [m for m in c["members"] if m[0] not in bfiles]
            if not new_members and c["copies"] <= bcopies:
                continue
            m = (new_members or c["members"][-1:])[0]
        else:
            m = next((x for x in c["members"] if x[0].startswith(GAMES + "/")), c["members"][-1])
        if any(ok_marked(root, x[0], x[1], x[2]) for x in c["members"]):
            continue
        others = [x for x in c["members"] if x is not m]
        add("shared-clone", "%s:%d" % (m[0], m[1]),
            "%d tokens copied between a game folder and %s. Use that code: if it sits in another game's folder, move the "
            "neutral part to a shared folder first and let both games call it" % (c["tokens"], cd.members_text(index, others)),
            "Before you commit")
    if len(base.get("clones", [])) > len(seen):
        notes.append("%d baselined cross-game clone(s) are gone: shrink the baseline (orchestrator: --update)" %
                     (len(base["clones"]) - len(seen)))

    # same name / same body
    for sec, rule, what in (("same_name", "shared-name", "a helper of this name"), ("same_body", "shared-body", "a function with this body")):
        old = base.get(sec, {})
        for key, files in sorted(state[sec].items()):
            bfiles = set(old.get(key, {}).get("files", []))
            for rel in sorted(files):
                if rel in bfiles:
                    continue
                line = files[rel][0] if isinstance(files, dict) else 1
                if isinstance(files, dict) and ok_marked(root, rel, line):
                    continue
                if not isinstance(files, dict):
                    fns = [f for f in index[rel]["funcs"] if f.get("body_hash") == key.split(":", 1)[1]]
                    line = fns[0]["line"] if fns else 1
                    if ok_marked(root, rel, fns[0].get("head_line", line) if fns else line, line + 1):
                        continue
                ex = [f for f in sorted(files) if f != rel][:4]
                add(rule, "%s:%d" % (rel, line),
                    "%s exists in %s too (`%s`). One game must not keep its own copy of what the other has: call the shared "
                    "one, or move it to a shared folder" % (what, ", ".join(ex), key.split("::")[-1] if sec == "same_name" else key[:18]),
                    "Before you commit")
        gone = [k for k, e in old.items() if len(set(e["files"]) & set(state[sec].get(k, {}))) < len(e["files"])]
        if gone:
            notes.append("%d baselined %s entr%s lost a copy (good): shrink the baseline" % (len(gone), sec.replace("_", "-"), "y" if len(gone) == 1 else "ies"))

    # game uses San Andreas' folder
    bg = base.get("game_uses_sa", {})
    shrink = 0
    for g, fs in state["game_uses_sa"].items():
        for f, users in fs.items():
            if f in bg.get(g, {}):
                continue
            add("game-uses-sa", users[0],
                "games/%s uses %s, a file of San Andreas' folder. Code both games use is shared: move it (or its neutral "
                "part) to core/ without the sa_ prefix and let San Andreas use it from there too" % (g, f), "Moving a file to core")
    for g, fs in bg.items():
        shrink += sum(1 for f in fs if f not in state["game_uses_sa"].get(g, {}))
    if shrink:
        notes.append("%d baselined game-uses-sa entr%s gone (moved to core: good): shrink the baseline" % (shrink, "y is" if shrink == 1 else "ies are"))

    # shared code includes a game's file
    bs = base.get("shared_uses_game", {})
    for rel, incs in sorted(state["shared_uses_game"].items()):
        extra = [i for i in incs if i not in bs.get(rel, {}).get("includes", [])]
        if extra:
            add("shared-uses-game", rel,
                "a shared file includes %s. Shared code knows no game: ask the game through its host interface "
                "(a function each game defines, like ui/menu_host.h) instead" % ", ".join(extra), "How a game plugs in")

    # game checks / addresses: counted per file
    for sec, rule, msg in (("game_checks", "shared-game-check",
                            "a shared file asks which game it runs in (%d here, baseline %d). Let the game hand the difference in "
                            "(a host function, a setting, a value in its descriptor) instead of testing its name"),
                           ("addresses", "shared-address",
                            "a guest address in a shared file (%d here, baseline %d). Addresses are the game's: the game passes "
                            "them in (its host interface), its own folder names them")):
        old = base.get(sec, {})
        for rel, lines in sorted(state[sec].items()):
            n0 = old.get(rel, {}).get("count", 0)
            if len(lines) > n0:
                add(rule, "%s:%d" % (rel, lines[-1]), msg % (len(lines), n0), "How a game plugs in")
    return problems, notes


def missing_reasons(base):
    out = []
    for sec, label, r in baseline_items(base):
        if not reason_ok(r):
            out.append({"rule": "shared-reason", "path": "tools/shared_code_baseline.json",
                        "message": "[%s] %s has no reason (a sentence, or '%s: <step or home>')" % (sec, label, MIGRATE)})
    return out


def ok_marker_problems(index, root):
    out = []
    files = list(index) + game_cmakes(root)
    for rel in files:
        text = text_of(root, rel)
        if MARK not in text:
            continue
        for i, line in enumerate(text.split("\n")):
            m = re.search(r"%s\s*:?\s*(.*)" % MARK, line)
            if m and rel != "tools/check_shared_code.py" and not reason_ok(m.group(1).strip().rstrip("*/").strip()):
                out.append({"rule": "shared-ok-reason", "path": "%s:%d" % (rel, i + 1),
                            "message": "a `%s` marker needs a reason: `%s: <why this must stay>` (%s)" % (MARK, MARK, DOC)})
    return out


def check(root=ROOT, baseline=None, cache=True):
    t0 = time.time()
    bpath = baseline or os.path.join(root, "tools", "shared_code_baseline.json")
    base = load_baseline(bpath)
    if base is None:
        return [{"rule": "shared-baseline", "path": os.path.relpath(bpath, root),
                 "message": "missing or unreadable: python3 tools/check_shared_code.py --update --reason '...'"}], [], {}
    index = index_with_games(root, cache)
    state = shared_state(index, root)
    problems, notes = find_problems(state, base, index, root)
    problems += missing_reasons(base)
    problems += ok_marker_problems(index, root)
    n = sum(1 for _ in baseline_items(base))
    mig = sum(1 for _, _, r in baseline_items(base) if r.lower().startswith(MIGRATE))
    stats = {"files": len(index), "games_files": sum(1 for r in index if r.startswith(GAMES + "/")), "baselined": n,
             "to_migrate": mig, "seconds": round(time.time() - t0, 1)}
    return problems, notes, stats


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for flag, what in (("--json", "the result as JSON"), ("--update", "rewrite the baseline from the tree"),
                       ("--allow-growth", "with --update: accept new entries (needs --reason)")):
        ap.add_argument(flag, action="store_true", help=what)
    ap.add_argument("--list", nargs="?", const="all", metavar="SECTION",
                    help="the baselined entries and their reasons (clones, same_name, same_body, game_uses_sa, shared_uses_game, "
                         "game_checks, addresses)")
    ap.add_argument("--reason", default="", help="with --update: the reason recorded for new entries")
    ap.add_argument("--baseline", help="another baseline file (tests)")
    ap.add_argument("--root", default=ROOT, help="another tree (tests)")
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    bpath = a.baseline or os.path.join(root, "tools", "shared_code_baseline.json")
    t0 = time.time()
    if a.list:
        base = load_baseline(bpath) or {}
        n = 0
        for sec, label, r in baseline_items(base):
            if a.list in ("all", sec):
                print("[%s] %s\n    %s" % (sec, label, r or "(NO REASON)"))
                n += 1
        print("%d listed" % n)
        return 0
    if a.update:
        index = index_with_games(root)
        state = shared_state(index, root)
        old = load_baseline(bpath)
        new = baseline_of(state, old, a.reason, "generated %s" % time.strftime("%Y-%m-%d"))
        if old is not None:
            oldlabels = {(s, l) for s, l, _ in baseline_items(old)}
            grown = [l for s, l, _ in baseline_items(new) if (s, l) not in oldlabels and s not in ("game_checks", "addresses", "clones")]
            grown += ["%s %s" % (s, k) for s in ("game_checks", "addresses") for k, e in new[s].items()
                      if e["count"] > old.get(s, {}).get(k, {}).get("count", 0)]
            oldkeys = {k for c in old.get("clones", []) for k in c["keys"]}
            grown += ["clone " + ", ".join(c["where"][:2]) for c in new["clones"] if not set(c["keys"]) & oldkeys]
            if grown and not (a.allow_growth and reason_ok(a.reason)):
                print("refusing to grow the baseline (%d new entr%s; fix them, or --allow-growth --reason '<sentence>' after review):"
                      % (len(grown), "y" if len(grown) == 1 else "ies"))
                for g in grown[:40]:
                    print("  " + g)
                return 1
        elif not reason_ok(a.reason):
            print("the first --update needs --reason '<sentence>' for every entry it records")
            return 1
        write_json(bpath, new)
        print("wrote %s: %d entries (%.1f s)" % (os.path.relpath(bpath, root), sum(1 for _ in baseline_items(new)), time.time() - t0))
        return 0
    problems, notes, stats = check(root, bpath, cache=True)
    if a.json:
        print(json.dumps({"ok": not problems, "problems": problems, "notes": notes, "stats": stats}, indent=1))
    else:
        for p in problems:
            print("[%s] %s: %s" % (p["rule"], p["path"], p["message"]))
        for n in notes:
            print("note: " + n)
        print("shared_code: %s (%d files, %d in games/; %d baselined, %d '%s'; %.1f s)" %
              ("ok" if not problems else "%d problem(s)" % len(problems), stats.get("files", 0), stats.get("games_files", 0),
               stats.get("baselined", 0), stats.get("to_migrate", 0), MIGRATE, time.time() - t0))
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
