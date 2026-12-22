#!/usr/bin/env python3
"""What is at this guest address? (or: where is this guest function / global?)

    python3 tools/guestfn.py 0x264040          function start? name, generated file, callers / callees, host hooks
    python3 tools/guestfn.py 0x007095D0        a global: names + sources + status, relocated-table membership
    python3 tools/guestfn.py FindPlayerPed     by name (case-insensitive substring of any known name)
    python3 tools/guestfn.py CWorld::Add       the original names (status "name table ...", where the private table is present)
    python3 tools/guestfn.py 0x264040 --callers 50 --json
    python3 tools/guestfn.py 0x210300 --game bully   another game's database: sa, bully, vcs, lcs, stories (both cities), or a file of the
                                               game (--game games/bully/pacing.cpp). Default: the game whose folder you are in, else sa

The first line of an answer names the game. An address or name that only another game knows is reported as that, never as this game's.

Every line names its source (tools/guestdb.py lists them). What no source knows is printed as "unknown", never guessed.
Run it BEFORE writing a guest address into code: a known wrong value (guestdb KNOWN_WRONG), or the original base of a
table this build relocates, is flagged WRONG / STALE with the value to use instead.
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import guestdb as db  # noqa: E402


def parse_addr(s):
    s = s.strip().rstrip("uU")
    if re.fullmatch(r"0[xX][0-9A-Fa-f]+", s):
        return int(s, 16)
    if re.fullmatch(r"(fn_|func_)[0-9A-Fa-f]+", s):
        return int(s.split("_", 1)[1], 16)
    if re.fullmatch(r"[0-9A-Fa-f]{6,8}", s) and re.search(r"[0-9]", s):
        return int(s, 16)
    return None


def fn_label(addr, root, game="sa"):
    names = sorted({s["name"] for s in db.symbols_by_addr(root, game).get(addr, []) if not s.get("const")},
                   key=lambda n: ("::" not in n, n))
    return ("%s (%s)" % (db.hexa(addr), ", ".join(names[:2]))) if names else db.hexa(addr)


def describe(addr, root, ncallers=20, game="sa"):
    G = db.GAMES[game]
    r = {"addr": db.hexa(addr), "game": game, "lines": []}
    maps = " + ".join(G.maps)
    out = r["lines"]

    def say(s=""):
        out.append(s)

    w = db.wrong(addr, "addr", game=game)
    if w:
        say("!! WRONG for this game: " + w)
    fs = db.functions(root, game)
    lo = fs[0][0] if fs else None
    hi = fs[-1][1] if fs else None
    f = db.containing_function(addr, root, game)
    if f and f[0] == addr:
        say("function start: yes (%s .. %s, %d bytes; %s)" % (db.hexa(f[0]), db.hexa(f[1]), f[1] - f[0], maps))
        r["function"] = {"start": db.hexa(f[0]), "end": db.hexa(f[1])}
    elif f:
        say("function start: NO, inside %s at +0x%X (%s .. %s; %s)" % (f[2], addr - f[0], db.hexa(f[0]), db.hexa(f[1]), maps))
        r["function"] = {"start": db.hexa(f[0]), "end": db.hexa(f[1]), "inside": True}
    elif lo is not None and lo <= addr < hi:
        say("function start: no function of the map covers it (a gap in %s: data or padding)" % maps)
    else:
        where = "unknown region"
        if game != "sa":
            where = next((what for a, b, what in G.regions if a <= addr < b), "scratchpad RAM" if 0x70000000 <= addr < 0x70004000 else where)
        elif hi is not None and hi <= addr < db.ELF_END:
            where = "past the code: .data / .bss of the ELF (ends at 0x%08X)" % db.ELF_END
        elif db.ELF_END <= addr < db.GUEST_HI:
            where = "past the ELF's .bss: heap (newlib malloc) or an overlay (0x88xxxx overlays live here)"
        elif db.RELOC_BLOCK[0] <= addr < db.RELOC_BLOCK[1]:
            where = "the build's relocated-table block (sa_wideids.h)"
        elif 0x70000000 <= addr < 0x70004000:
            where = "scratchpad RAM"
        say("function start: not code (%s)" % where)

    # names
    syms = db.symbols_by_addr(root, game).get(addr, [])
    target = f[0] if f and f[0] != addr else None
    if syms:
        say("names:")
        seen = set()
        for s in sorted(syms, key=lambda s: (not s.get("table"), s.get("const", False), s["source"])):
            key = (s["name"], s["source"])
            if key in seen:
                continue
            seen.add(key)
            extra = (" = " + ", ".join(s["syms"])) if s.get("syms") else ""
            note = ("  -- " + s["note"]) if s.get("note") and not s.get("syms") else ""
            say("  %s%s  [%s] %s%s" % (s["name"], extra, s["status"], s["source"], note[:150]))
        r["names"] = [{k: v for k, v in s.items() if k in ("name", "status", "source", "note", "syms")} for s in syms]
    else:
        say("names: unknown (no source names %s)" % db.hexa(addr))
        there = db.elsewhere(addr, root, game)
        known = f and f[0] == addr
        for g, what in there if not known else [x for x in there if x[1] != "function start"]:
            say("!! %s: %s %s. Another game's address: it says nothing about %s" %
                ("the same number in another game" if known else "NOT KNOWN HERE, only in", db.GAMES[g].name, "is " + what if known else "(%s)" % what, G.name))
        r["other_games"] = dict(there)
    if target:
        tn = [s for s in db.symbols_by_addr(root, game).get(target, []) if not s.get("const")]
        say("containing function's name: %s" % (", ".join(sorted({s["name"] for s in tn})) if tn else "unknown"))

    # relocated tables
    sa = game == "sa"
    t = db.table_of(addr, root) if sa else None
    if t:
        name, tab, off, use = t
        say("!! STALE in the default build: inside the ORIGINAL range of relocated table '%s' (%s, +0x%X of %s..%s). The "
            "recompiled code reads the relocated copy: use %s (+0x%X), never this address" %
            (name, tab[4][:80], off, db.hexa(tab[0]), db.hexa(tab[0] + tab[1]), use, off))
        r["relocated_table"] = {"table": name, "offset": off, "use": use}
    nt = db.relocated_new(addr, root) if sa else None
    if nt:
        say("relocated block: the new base of table '%s' (generated-sa/relocate_tables.json)" % nt[0])
    pcs = [(k, v[addr]) for k, v in db.reloc(root)["pcs"].items() if addr in v] if sa else []
    for k, v in pcs:
        say("relocate_tables.py patches this PC: %s (%s)" % (k, v))
    w_ids = [k for k, v in db.wideids(root).items() if v == addr] if sa else []
    if w_ids:
        say("sa_wideids.h: " + ", ".join("wideids::" + k for k in w_ids))

    # generated code
    is_fn = f is not None and f[0] == addr
    gen = db.generated_home(root, game)
    if is_fn or (f is None and gen):
        p = db.generated_file(addr, root, game)
        if p:
            say("generated file: %s" % os.path.relpath(p, db.main_checkout(root)))
        elif gen is None:
            say("generated file: unknown (no %s/ here or in the main checkout%s)" % (G.generated, "" if sa else " or another worktree"))
        elif is_fn:
            say("generated file: none for 0x%08X (stubbed / replaced in %s?)" % (addr, G.tomls[0]))
    cg = db.callgraph(root, game=game) if (is_fn or f is None) else None
    if cg:
        key = "%X" % addr
        ovl = cg.get("overlay_fns", {}).get(key)
        if ovl:
            say("overlay function in: %s" % ", ".join(sorted(set(ovl))))
        callees = cg["callees"].get(key, [])
        callers = cg["callers"].get(key, [])
        if is_fn or ovl or callers:
            uniq = []
            for c in callees:
                if c[0] not in [u[0] for u in uniq]:
                    uniq.append(c)
            say("callees (%d): %s" % (len(uniq), ", ".join(fn_label(c[0], root, game) + (" [tail]" if c[2] == "j" else "")
                                                           for c in uniq[:ncallers]) + (" ..." if len(uniq) > ncallers else "")
                                       if uniq else "none (leaf, or only indirect jalr calls)"))
            cf = sorted({c[0] for c in callers})
            say("callers (%d sites in %d functions): %s" % (len(callers), len(cf), ", ".join(fn_label(c, root, game) for c in cf[:ncallers])
                                                             + (" ..." if len(cf) > ncallers else "") if cf else
                                                             "none direct (called through a pointer / vtable, or unused)"))
            r["callers"] = [db.hexa(c) for c in cf]
            r["callees"] = [db.hexa(c[0]) for c in uniq]
    elif is_fn:
        say("callers / callees: unknown (no %s/ to read)" % G.generated)

    # host hooks
    hk = [h for h in db.hooks(root, game) if h[0] == addr]
    if hk:
        say("host hooks:")
        for v, call, arg, where, line in hk:
            say("  %s(%s)  %s" % (call, arg, where))
        r["hooks"] = [h[3] for h in hk]
    elif is_fn:
        say("host hooks: none (no replaceFunction / lookupFunction / registerFunction names it in %s)" % ("src/" if sa else "the game's code"))
    m, total = db.mentions(addr, root, game=game)
    if m:
        say("written as a literal in %d place(s)%s:" % (total, "" if total <= len(m) else " (first %d)" % len(m)))
        for x in m:
            say("  " + x)
    return r


def symbols_named(q, root, game):
    ql = q.lower()
    return [s for s in db.symbols(root, game) if ql in s["name"].lower() or any(ql in x.lower() for x in s.get("syms", []))
            or ql in s.get("mangled", "").lower()]


def by_name(q, root, as_json, game="sa"):
    ql = q.lower()
    hits = symbols_named(q, root, game)
    if not hits:
        others = {g: sorted({s["addr"] for s in symbols_named(q, root, g)}) for g in db.GAMES if g != game}
        if as_json:
            print(json.dumps({"game": game, "unknown": q, "other_games": {g: [db.hexa(x) for x in v] for g, v in others.items() if v}}, indent=1))
            return 1
        print("[%s]" % db.title(game))
        for g, v in others.items():
            if v:
                print("!! NOT KNOWN HERE, only in %s: %s. Another game's address%s: find this game's own (--game %s shows them)" %
                      (db.GAMES[g].name, ", ".join(db.hexa(x) for x in v[:4]) + (" ..." if len(v) > 4 else ""), "" if len(v) == 1 else "es", g))
        print("unknown: no source names anything like %r (try a shorter part, or tools/find_helper.py %s)" % (q, q))
        return 1
    by = {}
    for s in hits:
        by.setdefault(s["addr"], []).append(s)
    if as_json:
        print(json.dumps({"game": game, "addresses": {db.hexa(a): [{k: v for k, v in s.items() if k in ("name", "status", "source", "syms")} for s in v]
                          for a, v in sorted(by.items())}}, indent=1))
        return 0
    print("[%s]" % db.title(game))
    for a, v in sorted(by.items()):
        f = db.containing_function(a, root, game)
        kind = "function" if f and f[0] == a else ("inside " + f[2] if f else "data")
        w = db.wrong(a, "addr", game=game)
        print("%s  %s%s" % (db.hexa(a), kind, ("  !! WRONG: " + w) if w else ""))
        for s in v[:6]:
            extra = (" = " + ", ".join(s["syms"])) if s.get("syms") else ""
            print("    %s%s  [%s] %s" % (s["name"], extra, s["status"], s["source"]))
        if len(v) > 6:
            print("    +%d more" % (len(v) - 6))
    vals, table = {}, {}
    for a, v in by.items():
        for s in v:
            for n in [s["name"]] + s.get("syms", []):
                if ql in n.lower():
                    (table if s.get("table") else vals).setdefault(n, set()).add(a)
    for n, a in sorted(vals.items()):
        t = table.get(n, set())  # several addresses in the name table are overloads, no clash
        if len(a | t) > 1 and not (t and a <= t):
            print("!! %s is given %d different addresses: %s" % (n, len(a | t), ", ".join(db.hexa(x) for x in sorted(a | t))))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", help="0xADDR, fn_XXXXXXXX, or a name")
    ap.add_argument("--callers", type=int, default=20, help="list at most N callers / callees")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--rebuild-callgraph", action="store_true")
    db.add_game_arg(ap)
    a = ap.parse_args()
    root = db.ROOT
    addr = parse_addr(a.what)
    rcs = []
    for game in db.pick_games(a.game):
        if a.rebuild_callgraph:
            db.callgraph(root, rebuild=True, game=game)
        if addr is None:
            rcs.append(by_name(a.what, root, a.json, game))
            continue
        r = describe(addr, root, a.callers, game)
        if a.json:
            r.pop("lines")
            print(json.dumps(r, indent=1))
        else:
            print("%s  [%s]" % (db.hexa(addr), db.title(game)))
            for line in r["lines"]:
                print("  " + line)
        rcs.append(0)
    return min(rcs)


if __name__ == "__main__":
    sys.exit(main())
