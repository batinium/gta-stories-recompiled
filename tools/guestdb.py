#!/usr/bin/env python3
"""Facts about the PS2 guests gathered from the project's own data, for tools/guestfn.py and tools/guestfield.py. Nothing here
guesses: every fact carries its source, and a missing fact is reported as unknown.

One database per game (GAMES: sa, bully, vcs, lcs). Every function takes `game`, San Andreas when it is left out; an address of one
game means nothing in another. Bully and the two Stories cities have their function map, the library names of their .toml files, the
constants of their code, their hooks and, where it was made, their generated code. San Andreas has more:

Sources of San Andreas (each used when present; the gitignored ones are also looked up in the main checkout of a worktree):
  game/sa/functions.csv            function starts / ends (the recompiler's function map, committed)
  game/sa/sa.toml, overrides.toml  library names (`name@0xADDR` stubs)
  generated-sa/ee, overlays        generated files, call graph (jal / j func_X), cached in build/cache/
  tools/relocate_tables.py         relocated tables (TABLES) and the exact PCs it patches (+ the names in its comments)
  src/game/sa_wideids.h            where this build keeps the relocated tables (wideids::k*)
  src/**                           constants (kFn* / k* = 0x00......, with their comments), hook registrations
                                   (tools/guesthooks.py), literal mentions
  src/game/sa_cleo_memshim.cpp     the verified PC <-> console tables (globals, CEntity, CPed, CVehicle)
  internal/research/*.md           address / field tables with a status column (gitignored, private)
  internal/research/names/*.csv    the original names of the US executable's functions and globals (gitignored, private): a lead with
                                   its status "name table (...)", see name_table()
  KNOWN_WRONG below                values that are WRONG for this game (or PC offsets), with the right one
"""
import csv
import functools
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codeindex as ci  # noqa: E402
import guesthooks  # noqa: E402
import sa_paths  # noqa: E402  main_checkout

ROOT = ci.ROOT


class Game:
    """Where one game's facts are. maps: function maps, the first one wins; regions: (from, to, what) of the memory past the code."""
    def __init__(self, name, disc, maps, tomls, generated, regions, docs=()):
        self.name, self.disc, self.maps, self.tomls, self.generated = name, disc, maps, tomls, generated
        self.regions, self.docs = regions, docs


def _stories(city, name, disc, bss_end):
    d = "games/stories/%s/data/" % city
    return Game(name, disc, (d + "functions.csv", d + "extra_functions.csv"), (d + "%s.toml" % city, d + "overrides.toml"),
                "generated-" + city, ((0, bss_end, ".data / .bss of the ELF (ends at 0x%08X)" % bss_end), (bss_end, 0x02000000, "past the ELF's .bss: heap")),
                ("games/stories/" + city, "games/stories/common", "games/stories/src", "games/stories/host", "games/stories/docs", "internal/stories"))


GAMES = {
    "sa": Game("San Andreas", "SLUS_209.46 v1.03", ("game/sa/functions.csv",), ("game/sa/sa.toml", "game/sa/overrides.toml"), "generated-sa",
               (), ("src", "docs", "tools", "launcher")),
    "bully": Game("Bully", "SLUS_212.69 v1.02", ("games/bully/functions.csv",), ("games/bully/bully.toml", "games/bully/overrides.toml"),
                  "generated-bully", ((0, 0x00756880, "data / .bss of the ELF (games/bully/AUDIT.md)"),
                                      (0x00756880, 0x00769400, "a code overlay: 17 of them load here, one at a time (games/bully/AUDIT.md)"),
                                      (0x00769400, 0x02000000, "heap / main stack")), ("games/bully",)),
    "vcs": _stories("vcs", "Vice City Stories", "SLUS_215.90 v1.00", 0x0074DF54),
    "lcs": _stories("lcs", "Liberty City Stories", "SLUS_214.23 v1.01", 0x00673168),
}


def title(game):
    return "%s, %s" % (GAMES[game].name, GAMES[game].disc)


def add_game_arg(ap):
    ap.add_argument("--game", metavar="GAME", help="sa, bully, vcs, lcs, stories (both cities), or a file or folder of the game "
                                                   "(default: the game whose folder you are in, else sa)")


def pick_games(arg):
    """The databases a --game value (or, without one, the current folder) means: ["vcs", "lcs"] for stories."""
    own = arg
    if arg is None or "/" in arg:
        rel = os.path.relpath(os.path.abspath(arg or os.getcwd()), ROOT).replace(os.sep, "/")
        own = ci.owner_of(rel) or ci.owner_of(rel + "/x")
        if arg and not own:
            raise SystemExit("--game %s: shared code, no game's file" % arg)
    if own and own != "stories" and own not in GAMES:
        raise SystemExit("--game %s: not one of %s, stories" % (own, ", ".join(GAMES)))
    return ["vcs", "lcs"] if own == "stories" else [own or "sa"]


GUEST_LO, GUEST_HI = 0x00100000, 0x02000000  # code + data + heap the game uses below the relocated block
RELOC_BLOCK = (0x09000000, 0x0A000000)        # the build's relocated tables (sa_wideids.h kBlockBase ...)
ELF_END = 0x008A5100                          # _end (game/sa/overrides.toml): .bss ends here, the heap starts

# Values that look plausible and are WRONG in this game. (value, kind, struct) -> why + the right one.
# kind 'addr' = a guest address, 'off' = a struct offset in `struct`.
KNOWN_WRONG = {
    # (The VCS fork's rig.cpp addresses and ped + 0x480 / veh + 0x140 offsets were listed here; the code that held them
    # was removed 2026-11-29, VCSREMOVE: nothing in the tree can copy them any more.)
    (0x00501610, "addr", ""): "NOT CVehicle::Teleport (research SA_TRAINER_ADDRESSES.md: crashes the game thread). Move a vehicle as the trainer does: CWorld::Remove 0x0027DF60, matrix +0x30, CWorld::Add 0x0027DEA0",
    (0x02000000, "addr", ""): "32 MB is NOT the guest RAM size here: use PS2_RAM_SIZE (256 MB of address space; the heap and the relocated tables live above 32 MB)",
}
# tools/relocate_tables.py's trailing comments name these wrongly, and cannot be changed: they are part of the converter id (a
# change makes every player convert the disc again). {the function's or table's address: the right name}
RELOC_NAMES = {
    0x0039F330: "CColStore::LoadCol", 0x0039FBF0: "CColStore::EnsureCollisionIsInMemory", 0x0039FE40: "CColStore::RequestCollision",
    0x003A0000: "CColStore::HasCollisionLoaded", 0x003A0220: "CColStore::RemoveAllCollision", 0x003A0320: "CColStore::LoadAllCollision",
    0x003A03B0: "CColStore::BoundingBoxesPostProcess", 0x002CB390: "CStreaming::StreamZoneModels_Gangs",
    0x007FE6B0: "CStreaming::ms_pedsLoaded[8]",
}
STRUCT_ALIASES = {
    "ped": "CPed", "cped": "CPed", "player": "CPed", "cj": "CPed",
    "veh": "CVehicle", "vehicle": "CVehicle", "car": "CVehicle", "cvehicle": "CVehicle", "cautomobile": "CVehicle",
    "ent": "CEntity", "entity": "CEntity", "centity": "CEntity", "placeable": "CEntity", "cplaceable": "CEntity",
    "phys": "CPhysical", "physical": "CPhysical", "cphysical": "CPhysical",
    "obj": "CObject", "object": "CObject", "cobject": "CObject",
    "weapon": "CWeapon", "cweapon": "CWeapon", "wanted": "CWanted", "cwanted": "CWanted",
    "cam": "CCamera", "camera": "CCamera", "ccamera": "CCamera",
    "pool": "CPool", "cpool": "CPool", "script": "CRunningScript", "crunningscript": "CRunningScript",
    "playerinfo": "CPlayerInfo", "cplayerinfo": "CPlayerInfo", "matrix": "CMatrix", "cmatrix": "CMatrix",
    "modelinfo": "CBaseModelInfo", "cbasemodelinfo": "CBaseModelInfo", "cvehiclemodelinfo": "CVehicleModelInfo",
    "colmodel": "CColModel", "ccolmodel": "CColModel",
}
# constant-name prefix -> struct (kPedHealth -> CPed "Health")
CONST_PREFIX = [("kPed", "CPed"), ("kVeh", "CVehicle"), ("kCar", "CVehicle"), ("kEnt", "CEntity"), ("kPhys", "CPhysical"),
                ("kObj", "CObject"), ("kWeapon", "CWeapon"), ("kWanted", "CWanted"), ("kCam", "CCamera"),
                ("kScript", "CRunningScript"), ("kPInfo", "CPlayerInfo"), ("kPlayerInfo", "CPlayerInfo"),
                ("kModelInfo", "CBaseModelInfo"), ("kMi", "CBaseModelInfo")]
# which struct's fields a struct also has (an offset in CEntity is valid in CPed)
STRUCT_BASES = {"CPed": ["CPhysical", "CEntity"], "CVehicle": ["CPhysical", "CEntity"], "CObject": ["CPhysical", "CEntity"],
                "CPhysical": ["CEntity"]}


main_checkout = sa_paths.main_checkout  # a worktree's main checkout (internal/, generated-sa/), or root


@functools.lru_cache(None)
def game_index(root=ROOT, game="sa"):
    """{file: scan} of the code that holds the game's addresses: its own files (San Andreas: src/, as ever)."""
    if game == "sa":
        return ci.load(root)
    return {r: d for r, d in ci.load_with_games(root, game=game).items() if ci.owner_of(r)}


def city_of(name, rel):
    """Which Stories city a constant belongs to: its name says it (kLcsCamera), else its folder; code both share was Vice City's."""
    m = re.search(r"(?:^k?|_)(lcs|vcs)(?![a-z])|(Lcs|Vcs)$", name, re.I if re.match(r"k?(lcs|vcs)", name, re.I) else 0)
    if m:
        return (m.group(1) or m.group(2)).lower()
    own = ci.owner_of(rel)
    return "vcs" if own == "stories" else own


def game_consts(root=ROOT, game="sa"):
    """(file, constant) of every constant in the game's code."""
    index = game_index(root, game)
    if game in ("vcs", "lcs"):  # one city's file may name the other's address
        index = {r: d for r, d in ci.load_with_games(root, game="stories").items() if ci.owner_of(r)}
    for rel, d in index.items():
        if d["lang"] != "c" and game != "sa":
            continue
        for c in d["consts"]:
            if game not in ("vcs", "lcs") or city_of(c["name"], rel) == game:
                yield rel, c


def find_dir(rel, root=ROOT):
    for base in (root, main_checkout(root)):
        p = os.path.join(base, rel)
        if os.path.isdir(p):
            return p
    return None


_read = ci.text_or_empty  # a source file's text, "" when unreadable


def hexa(v):
    return "0x%08X" % v


# ---- the function map -----------------------------------------------------------------------------------------------
@functools.lru_cache(None)
def functions(root=ROOT, game="sa"):
    """Sorted [(start, end, name)] from the game's function map(s)."""
    out = {}
    for rel in GAMES[game].maps:
        for row in csv.DictReader(_read(os.path.join(root, rel)).splitlines()):
            try:
                out.setdefault(int(row["Start"], 16), (int(row["Start"], 16), int(row["End"], 16), row["Name"]))
            except (KeyError, ValueError):
                continue
    return sorted(out.values())


def containing_function(addr, root=ROOT, game="sa"):
    import bisect
    fs = functions(root, game)
    i = bisect.bisect_right(fs, (addr, 0xFFFFFFFF, "")) - 1
    if i >= 0 and fs[i][0] <= addr < fs[i][1]:
        return fs[i]
    return None


# ---- names ----------------------------------------------------------------------------------------------------------
SYM_RX = re.compile(r"\b((?:C[A-Z]\w*|[A-Z]\w*)::~?\w+(?:\[\d+\])?(?:\.\w+)?(?:::\w+)?)")


OPERATORS = {"as": "=", "eq": "==", "ne": "!=", "lt": "<", "gt": ">", "le": "<=", "ge": ">=", "pl": "+", "mi": "-", "ml": "*",
             "dv": "/", "md": "%", "apl": "+=", "ami": "-=", "amu": "*=", "adv": "/=", "vc": "[]", "cl": "()", "rf": "->",
             "nt": "!", "co": "~", "pp": "++", "mm": "--", "er": "^", "ad": "&", "or": "|", "aa": "&&", "oo": "||",
             "ls": "<<", "rs": ">>", "als": "<<=", "ars": ">>=", "aad": "&=", "aor": "|=", "aer": "^=",
             "nw": " new", "dl": " delete", "nwa": " new[]", "dla": " delete[]"}


def _class_name(text):
    """(class name, rest) of a length-prefixed name at the start of `text` (6CWorldFP.. -> CWorld, FP..), else None."""
    m = re.match(r"Q(\d)_?(?=\d)", text)
    if m:
        parts, rest = [], text[m.end():]
        for _ in range(int(m.group(1))):
            one = _class_name(rest)
            if not one:
                return None
            parts.append(one[0])
            rest = one[1]
        return "::".join(parts), rest
    m = re.match(r"\d+", text)
    if not m or m.group(0)[0] == "0":
        return None
    end = m.end() + int(m.group(0))
    name = text[m.end():end]
    if end > len(text) or not re.match(r"[A-Za-z_]", name):
        return None
    if "<" in name:  # template arguments are mangled too: CPool<4CPed,7CCopPed>, CLink<P9CColModel>
        name = re.sub(r"([<,])(P?)\d+([A-Za-z_]\w*)", lambda a: a.group(1) + a.group(3) + ("*" if a.group(2) else ""), name)
    return name, text[end:]


def demangle(name):
    """The readable name of a Metrowerks symbol, without its arguments: Add__6CWorldFP7CEntity -> CWorld::Add. A C name stays."""
    raw = name  # the lengths count `<`, `,` and `>`, which a symbol list spells out
    name = name.replace("_LT_", "<").replace("_GT_", ">").replace("_CM_", ",")
    for m in re.finditer(r"(?=__)", name[1:]):
        cut = m.start() + 1
        base, rest = name[:cut], name[cut + 2:]
        owner = _class_name(rest)
        if owner and not re.match(r"(C?F.|$)", owner[1]):
            continue
        if not owner and not re.match(r"F(?:v$|[PRCUS]*(?:[bcsilxfdvwe]|Q?\d))", rest):
            continue
        cls = owner[0] if owner else ""
        short = re.sub(r"<.*", "", cls).split("::")[-1]
        if base == "__ct":
            base = short
        elif base == "__dt":
            base = "~" + short
        elif base == "__vt":
            base = "vtable"
        elif base.startswith("__") and base[2:] in OPERATORS:
            base = "operator" + OPERATORS[base[2:]]
        return cls + "::" + base if cls else base
    return raw


def name_table(root=ROOT):
    """symbols() entries of internal/research/names/*.csv; [] when the files are absent (they are private)."""
    out = []
    d = find_dir(os.path.join("internal", "research", "names"), root)
    for fname in ("functions_us.csv", "globals_us.csv") if d else ():
        for n, row in enumerate(csv.DictReader(_read(os.path.join(d, fname)).splitlines()), 2):
            try:
                addr, name = int(row["us_addr"], 16), row["name"]
            except (KeyError, TypeError, ValueError):
                continue
            if "votes" in row:
                how = "%s votes" % row["votes"]
            else:
                how = "code match" if row.get("match") == "exact" else "similarity %s" % (row.get("match") or "?").replace("near ", "")
            e = {"addr": addr, "name": demangle(name), "source": "internal/research/names/%s:%d" % (fname, n),
                 "status": "name table (%s)" % how, "note": "", "table": True}
            if e["name"] != name:
                e["note"] = e["mangled"] = name
            out.append(e)
    return out


@functools.lru_cache(None)
def symbols_by_addr(root=ROOT, game="sa"):
    """{addr: [symbols() entries]}"""
    out = {}
    for s in symbols(root, game):
        out.setdefault(s["addr"], []).append(s)
    return out


@functools.lru_cache(None)
def symbols(root=ROOT, game="sa"):
    """[{addr, name, source, status, note}] from every source that names an address. Several entries per address are fine."""
    out = []
    # 1. toml stubs
    for rel in GAMES[game].tomls:
        for n, line in enumerate(_read(os.path.join(root, rel)).split("\n"), 1):
            for m in re.finditer(r'"(\w+)@0x([0-9A-Fa-f]+)"', line):
                c = line.split("#", 1)[1].strip() if "#" in line else ""
                out.append({"addr": int(m.group(2), 16), "name": m.group(1), "source": "%s:%d" % (rel, n),
                            "status": "library symbol", "note": c})
    # 2. constants in src (and the symbols their comments name)
    for rel, c in game_consts(root, game):
        if game == "sa" and not rel.startswith("src/"):
            continue
        v = c.get("value")
        if v is None or not (GUEST_LO <= v < GUEST_HI or 0x70000000 <= v < 0x70004000):
            continue
        note = c.get("comment") or ""
        names = SYM_RX.findall(note)
        if rel == "src/game/sa_wideids.h" and (c["scope"] == "#define" or c["value_text"].startswith("SA_")):
            note = "build-time value; this number is only the fallback (the ORIGINAL address) for a build without the relocation"
            names = []
        out.append({"addr": v, "name": c["name"], "source": "%s:%d" % (rel, c["line"]), "status": const_status(rel, c["name"], game),
                    "note": note[:160], "syms": names, "const": True})
    if game != "sa":  # what follows is San Andreas' own
        for start, _, name in functions(root, game):
            if not re.match(r"(?:thunk_)?(?:FUN|fn|func|entry)(?:_|$)", name):
                out.append({"addr": start, "name": name, "source": GAMES[game].maps[0], "status": "name in the function map", "note": ""})
        if game in ("vcs", "lcs"):
            out += [s for s in stories_table(root, game) if s["group"] != "off"] + stories_notes(root, game)
        return out
    # 3. the memshim's verified PC -> console globals
    out += [dict(s, source=s["source"]) for s in memshim_globals(root)]
    # 4. relocate_tables.py: patched PCs with a name in the comment -> the containing function's name
    rt = os.path.join(root, "tools", "relocate_tables.py")
    for n, line in enumerate(_read(rt).split("\n"), 1):
        m = re.match(r"\s*0x([0-9A-Fa-f]{5,8})\s*[:,].*?#\s*(.+)$", line)
        if m:
            names = SYM_RX.findall(m.group(2))
            if names and not re.search(r"\bcaller\b", m.group(2)):  # "X caller": the patched function calls X
                pc = int(m.group(1), 16)
                f = containing_function(pc, root)
                if f:
                    out.append({"addr": f[0], "name": RELOC_NAMES.get(f[0], names[0]), "source": "tools/relocate_tables.py:%d" % n,
                                "status": "inferred (a patched PC 0x%X in it is commented with this name)" % pc,
                                "note": "" if f[0] in RELOC_NAMES else m.group(2).strip()[:160]})
    # 5. research docs (private)
    out += research_symbols(root)
    # 6. the original names (private)
    out += name_table(root)
    return out


@functools.lru_cache(None)
def research_files(root=ROOT):
    d = find_dir(os.path.join("internal", "research"), root)
    if not d:
        return []
    return [os.path.join(d, f) for f in sorted(os.listdir(d)) if f.endswith(".md")]


STATUS_RX = re.compile(r"\*\*([A-Z]{3,}[A-Z \-/()]*?)(?:\*\*|:)|\b(CONFIRMED|VERIFIED|UNVERIFIED|PLAUSIBLE|MISMATCH|WRONG|LIKELY|INFERRED)\b")


def _status_of(cells):
    for c in cells:
        m = STATUS_RX.search(c)
        if m:
            return (m.group(1) or m.group(2)).strip()
    return "status not stated"


@functools.lru_cache(None)
def research_symbols(root=ROOT):
    out = []
    for path in research_files(root):
        rel = "internal/research/" + os.path.basename(path)
        for n, line in enumerate(_read(path).split("\n"), 1):
            if not line.startswith("|") or "---" in line[:6]:
                continue
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) < 2:
                continue
            name_cell = cells[0]
            names = re.findall(r"`([^`]+)`", name_cell) or [name_cell]
            name = names[0].strip()
            if not name or name.lower() in ("symbol / target", "field", "item", "variable / function"):
                continue
            # the address: the first 0x00XXXXXX / 0xXXXXXX value of 6+ digits in the row's first three cells
            for cell in cells[1:3] + [cells[0]]:
                m = re.search(r"\b0x(00[0-9A-Fa-f]{6}|[0-9A-Fa-f]{6})\b", cell)
                if m and "+" not in cell.split(m.group(0))[0][-4:]:
                    v = int(m.group(1), 16)
                    if GUEST_LO <= v < GUEST_HI:
                        out.append({"addr": v, "name": name, "source": "%s:%d" % (rel, n), "status": _status_of(cells),
                                    "note": re.sub(r"\s+", " ", " | ".join(cells[1:]))[:200]})
                    break
    return out


@functools.lru_cache(None)
def memshim(root=ROOT):
    """{group: [{pc, size, ps2, verified, write, float, name, line}]} from src/game/sa_cleo_memshim.cpp."""
    rel = "src/game/sa_cleo_memshim.cpp"
    text = _read(os.path.join(root, rel))
    groups = {}
    cur = None
    idx = ci.load(root)
    consts = {c["name"]: c.get("value") for c in idx.get(rel, {}).get("consts", [])}
    for n, line in enumerate(text.split("\n"), 1):
        m = re.search(r"const Field (k\w+)\[\]", line)
        if m:
            cur = m.group(1)
            groups[cur] = []
            continue
        if cur and line.strip().startswith("};"):
            cur = None
            continue
        if cur:
            m = re.match(r'\s*\{\s*(0x[0-9A-Fa-f]+)u?\s*,\s*(\d+)\s*,\s*(\w+)\s*,\s*([^,]+?)\s*,\s*"([^"]+)"', line)
            if m:
                ps2 = m.group(3)
                ps2v = int(ps2.rstrip("uU"), 16) if ps2.lower().startswith("0x") else consts.get(ps2)
                fl = m.group(4)
                groups[cur].append({"pc": int(m.group(1), 16), "size": int(m.group(2)), "ps2": ps2v, "name": m.group(5),
                                    "verified": "kVerified" in fl, "write": "kWrite" in fl, "float": "kFloat" in fl,
                                    "source": "%s:%d" % (rel, n)})
    return groups


def memshim_globals(root=ROOT):
    out = []
    for f in memshim(root).get("kGlobals", []):
        if f["ps2"] is None:
            continue
        out.append({"addr": f["ps2"], "name": f["name"], "source": f["source"],
                    "status": "VERIFIED in this project" if f["verified"] else "inferred",
                    "note": "PC address 0x%X; %d bytes" % (f["pc"], f["size"]), "pc": f["pc"]})
    return out


def const_status(rel, name, game):
    if game == "vcs" and ci.owner_of(rel) == "stories" and not re.match(r"k?vcs", name, re.I):
        return "constant in code of both cities, city not in the name"
    return "constant in src" if game == "sa" else "constant in the game's code"


@functools.lru_cache(None)
def stories_table(root=ROOT, game="vcs"):
    """symbols() entries of one city's table of what several features share (games/stories/<city>/<city>_addrs.cpp); its struct offsets
    have group "off"."""
    meaning, group = {}, ""
    for line in _read(os.path.join(root, "games/stories/common/game_addrs.h")).split("\n"):
        m = re.search(r"\bstruct (\w+)$", line)
        group = m.group(1).lower() if m else group
        m = re.search(r"uint32_t (\w+) = 0;\s*//\s*(.*)", line)
        if m:
            meaning[m.group(1)] = m.group(2)
    out, rel = [], "games/stories/%s/%s_addrs.cpp" % (game, game)
    for n, line in enumerate(_read(os.path.join(root, rel)).split("\n"), 1):
        m = re.search(r"\ba\.(\w+)\.(\w+) = 0x([0-9A-Fa-f]+)u?;\s*(?://\s*(.*))?", line)
        if m:
            note = meaning.get(m.group(2), "")
            out.append({"addr": int(m.group(3), 16), "group": m.group(1), "name": "%s.%s" % (m.group(1), m.group(2)), "source": "%s:%d" % (rel, n),
                        "status": "the city's address table", "note": note + (" (found: %s)" % m.group(4) if m.group(4) else ""),
                        "syms": SYM_RX.findall(note)})
    return out


def stories_notes(root=ROOT, game="vcs"):
    """symbols() entries of the functions a city's notes name: `CPed::Attack (0x1D26C8)`, `FUN_001d26c8 = CPed::Attack`. A lead, no proof."""
    num, name = r"(?:FUN_|0x)([0-9A-Fa-f]{6,8})\b", r"(C[A-Z]\w*::~?\w+)"
    rx = re.compile(r"%s[\s(`*]{1,4}%s|%s[\s)`*]{0,3}(?:\(|=|is)[\s`*]{0,3}%s" % (name, num, num, name))
    starts, out = {f[0] for f in functions(root, game)}, []
    for rel in ("games/stories/docs/%s" % f for f in (("game-internals.md", "TRAINER.md") if game == "vcs" else ("LCS.md",))):
        for n, line in enumerate(_read(os.path.join(root, rel)).split("\n"), 1):
            for m in rx.finditer(line):
                addr = int(m.group(2) or m.group(3), 16)
                if addr in starts and (game == "vcs" or not re.search(r"VCS\W*$", line[:m.start()])):
                    out.append({"addr": addr, "name": m.group(1) or m.group(4), "source": "%s:%d" % (rel, n),
                                "status": "named in the notes: a lead, check it", "note": ""})
    return out


# ---- relocated tables -----------------------------------------------------------------------------------------------
@functools.lru_cache(None)
def reloc(root=ROOT):
    """{'tables': {name: (old, size, new_default, align, comment)}, 'pcs': {set name: {pc: comment}}, 'json': {...}}"""
    rt_path = os.path.join(root, "tools", "relocate_tables.py")
    out = {"tables": {}, "pcs": {}, "json": None}
    try:
        import importlib.util
        spec = importlib.util.spec_from_file_location("_relocate_tables_db", rt_path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
    except Exception:
        mod = None
    src = _read(rt_path)
    comments = {}
    for line in src.split("\n"):
        m = re.match(r'\s*"(\w+)":\s*\(0x[0-9A-Fa-f]+.*?#\s*(.+)$', line)
        if m:
            comments[m.group(1)] = m.group(2).strip()
    if mod is not None:
        for name, t in getattr(mod, "TABLES", {}).items():
            out["tables"][name] = (t[0], t[1], t[2], t[3], RELOC_NAMES.get(t[0]) or comments.get(name, ""))
        for attr in dir(mod):
            if attr.endswith(("_PCS", "_ADDRS")):
                v = getattr(mod, attr)
                if isinstance(v, dict):
                    out["pcs"][attr] = {k: "" for k in v}
                elif isinstance(v, (set, frozenset, list, tuple)):
                    out["pcs"][attr] = {k: "" for k in v if isinstance(k, int)}
    for n, line in enumerate(src.split("\n"), 1):
        m = re.match(r"\s*0x([0-9A-Fa-f]{5,8})\s*[:,].*?(?:#\s*(.+))?$", line)
        if m:
            pc = int(m.group(1), 16)
            for s in out["pcs"].values():
                if pc in s:
                    s[pc] = ("tools/relocate_tables.py:%d " % n) + (m.group(2) or "").strip()
    gen = find_dir("generated-sa", root)
    if gen and os.path.exists(os.path.join(gen, "relocate_tables.json")):
        try:
            out["json"] = json.loads(_read(os.path.join(gen, "relocate_tables.json")))
        except ValueError:
            pass
    return out


@functools.lru_cache(None)
def wideids(root=ROOT):
    """{name: value} of the constants in src/game/sa_wideids.h (values resolved where they are literals)."""
    rel = "src/game/sa_wideids.h"
    idx = ci.load(root)
    return {c["name"]: c.get("value") for c in idx.get(rel, {}).get("consts", [])}


def table_of(addr, root=ROOT):
    """(name, table tuple, index offset, wideids name) when addr is inside a relocated table's ORIGINAL range."""
    w = wideids(root)
    for name, t in reloc(root)["tables"].items():
        old, size = t[0], t[1]
        if old <= addr < old + size:
            orig = next((k for k, v in w.items() if k.startswith("kOriginal") and v == old), None)
            use = ("wideids::" + orig.replace("kOriginal", "k", 1)) if orig else "wideids (sa_wideids.h)"
            j = reloc(root)["json"] or {}
            new = j.get("tables", {}).get(name, {}).get("new_base")
            if new:
                use += " = %s in the current generated-sa/ (relocate_tables.json)" % hexa(new)
            return name, t, addr - old, use
    return None


def relocated_new(addr, root=ROOT):
    j = reloc(root)["json"]
    if not j:
        return None
    for name, t in j.get("tables", {}).items():
        new = t.get("new_base")
        if new and new <= addr < new + 0x10000 and RELOC_BLOCK[0] <= new < RELOC_BLOCK[1]:
            return name, t
    return None


# ---- generated code + call graph ------------------------------------------------------------------------------------
@functools.lru_cache(None)
def generated_home(root=ROOT, game="sa"):
    """The game's generated code here, in the main checkout or (another game than San Andreas) in another worktree; None: nowhere."""
    rel = GAMES[game].generated
    g = find_dir(rel, root)
    if g or game == "sa":
        return g
    try:
        trees = subprocess.run(["git", "-C", root, "worktree", "list", "--porcelain"], capture_output=True, text=True, timeout=20).stdout
    except Exception:
        trees = ""
    return next((p for p in (os.path.join(t, rel) for t in re.findall(r"^worktree (.+)$", trees, re.M)) if os.path.isdir(p)), None)


@functools.lru_cache(None)
def _generated_names(g):
    """{address: file name} of <generated>/ee, whatever the function is called there."""
    ee = os.path.join(g, "ee")
    hits = (re.search(r"_0x([0-9a-f]+)\.cpp$", f) for f in (os.listdir(ee) if os.path.isdir(ee) else []))
    return {int(m.group(1), 16): m.string for m in hits if m}


def generated_file(addr, root=ROOT, game="sa"):
    g = generated_home(root, game)
    if not g:
        return None
    if game != "sa":
        name = _generated_names(g).get(addr)
        return os.path.join(g, "ee", name) if name else None
    p = os.path.join(g, "ee", "fn_%08X_0x%x.cpp" % (addr, addr))
    return p if os.path.exists(p) else None


_JAL = re.compile(r"//\s*0x([0-9a-f]+):\s*0x[0-9a-f]+\s+(jal|j)\s+func_([0-9A-F]+)")
_FUNC = re.compile(r"^// Function: (?:fn|FUN)_([0-9A-Fa-f]{8})", re.M)


def callgraph(root=ROOT, rebuild=False, game="sa"):
    """{'callees': {fn: [[callee, pc, kind]]}, 'callers': {callee: [[fn, pc]]}, 'overlay_fns': {addr: [file]}} or None."""
    g = generated_home(root, game)
    if not g:
        return None
    stamp = os.path.join(g, "recompile_stamp.json")
    ee = os.path.join(g, "ee")
    key = "%s|%s|%s" % (g, os.path.getmtime(stamp) if os.path.exists(stamp) else 0,
                        os.path.getmtime(ee) if os.path.isdir(ee) else 0)
    cpath = os.path.join(root, "build", "cache", "callgraph.json" if game == "sa" else "callgraph_%s.json" % game)
    if not rebuild and os.path.exists(cpath):
        try:
            data = json.loads(_read(cpath))
            if data.get("key") == key:
                return data
        except ValueError:
            pass
    callees, callers, ovl = {}, {}, {}

    def scan(text, default_fn, fname):
        # a file may hold several functions (overlays): split on "// Function:"
        marks = [(m.start(), int(m.group(1), 16)) for m in _FUNC.finditer(text)] or [(0, default_fn)]
        for i, (pos, fn) in enumerate(marks):
            end = marks[i + 1][0] if i + 1 < len(marks) else len(text)
            if fname:
                ovl.setdefault("%X" % fn, []).append(fname)
            lst = callees.setdefault("%X" % fn, [])
            for m in _JAL.finditer(text, pos, end):
                tgt = int(m.group(3), 16)
                if m.group(2) == "j" and tgt == fn:
                    continue
                lst.append([tgt, int(m.group(1), 16), m.group(2)])
                callers.setdefault("%X" % tgt, []).append([fn, int(m.group(1), 16)])

    for f in os.listdir(ee) if os.path.isdir(ee) else []:
        m = re.match(r"fn_([0-9A-F]{8})_", f) if game == "sa" else re.search(r"_0x([0-9a-f]+)\.cpp$", f)
        if m:
            scan(_read(os.path.join(ee, f)), int(m.group(1), 16), None)
    od = os.path.join(g, "overlays")
    for f in sorted(os.listdir(od)) if os.path.isdir(od) else []:
        if f.startswith("ovl_") and f.endswith(".cpp"):
            scan(_read(os.path.join(od, f)), 0, f)
    data = {"key": key, "callees": callees, "callers": callers, "overlay_fns": ovl}
    try:
        os.makedirs(os.path.dirname(cpath), exist_ok=True)
        with open(cpath, "w") as f:
            json.dump(data, f)
    except OSError:
        pass
    return data


# ---- host hooks + mentions in src -----------------------------------------------------------------------------------
@functools.lru_cache(None)
def hooks(root=ROOT, game="sa"):
    """[(addr or None, call, arg text, file:line, line text)] for every hook registration in the game's code (tools/guesthooks.py finds them)."""
    out = []
    for r in guesthooks.replacements(root, game=game):
        line = _read(os.path.join(root, r["file"])).split("\n")[r["line"] - 1].strip()[:160]
        out += [(a, r["call"], r["arg"], "%s:%d" % (r["file"], r["line"]), line) for a in r["addresses"] or [None]]
    return out


def mentions(addr, root=ROOT, limit=40, game="sa"):
    """file:line places in the game's code and docs that write the address as a literal (any common spelling)."""
    spell = sorted({"%x" % addr, "%08x" % addr, "%06x" % addr})
    ere = "%s(%s)([^0-9A-Fa-f]|$)" % ("0[xX]" if game == "sa" else "(0[xX]|FUN_)", "|".join(spell))
    out = []
    try:
        res = subprocess.run(["git", "-C", root, "grep", "-n", "-I", "-i", "-E", ere, "--"] + list(GAMES[game].docs) + ([] if game == "sa" else [":!*.csv", ":!*.toml"]),
                             capture_output=True, text=True, timeout=20).stdout
    except Exception:
        res = ""
    for line in res.split("\n"):
        if line:
            out.append(re.sub(r"\s+", " ", line)[:200])
    return out[:limit], len(out)


# ---- fields ---------------------------------------------------------------------------------------------------------
def canon_struct(s):
    k = s.strip().lower().replace("_", "")
    if k in STRUCT_ALIASES:
        return STRUCT_ALIASES[k]
    if s[:1] == "C" and s[1:2].isupper():
        return s
    return "C" + s[:1].upper() + s[1:]


@functools.lru_cache(None)
def fields(root=ROOT, game="sa"):
    """[{struct, off, pc_off, size, name, status, source}] (console offsets unless pc_only)."""
    out = []
    if game in ("vcs", "lcs"):
        out += [{"struct": "CPad" if s["name"].startswith("off.pad") else "CPed", "off": s["addr"], "pc_off": None, "size": None, "name": s["name"],
                 "status": s["status"], "source": s["source"], "note": s["note"][:160]} for s in stories_table(root, game) if s["group"] == "off"]
    if game != "sa":
        return out + const_fields(root, game)
    groups = memshim(root)
    gmap = {"kEntity": "CEntity", "kPed": "CPed", "kVeh": "CVehicle"}
    for g, st in gmap.items():
        for f in groups.get(g, []):
            out.append({"struct": st, "off": f["ps2"], "pc_off": f["pc"], "size": f["size"], "name": f["name"],
                        "status": "VERIFIED in this project" if f["verified"] else "inferred (memshim table)",
                        "source": f["source"]})
    # research docs: rows with `x + 0x..` / `+0x..` under a struct heading
    for path in research_files(root):
        rel = "internal/research/" + os.path.basename(path)
        heading_struct = None
        for n, line in enumerate(_read(path).split("\n"), 1):
            if line.startswith("#"):
                m = re.search(r"`?(C[A-Z]\w+)", line)
                heading_struct = m.group(1) if m else None
                continue
            if not line.startswith("|"):
                continue
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) < 3:
                continue
            for cell in cells[1:4]:
                m = re.search(r"`?(\w+)\s*\+\s*(0x[0-9A-Fa-f]+)`?", cell) or re.fullmatch(r"`?\+\s*(0x[0-9A-Fa-f]+)`?", cell)
                if not m:
                    continue
                if m.re.groups == 2:
                    var, off = m.group(1), int(m.group(2), 16)
                    st = STRUCT_ALIASES.get(var.lower().replace("_", "")) or heading_struct
                    if var.lower() in ("gp",):
                        st = None
                else:
                    off, st = int(m.group(1), 16), heading_struct
                if st and off < 0x4000:
                    nm = re.findall(r"`([^`]+)`", cells[0])
                    out.append({"struct": st, "off": off, "pc_off": None, "size": None,
                                "name": (nm[0] if nm else cells[0])[:60], "status": _status_of(cells),
                                "source": "%s:%d" % (rel, n), "note": re.sub(r"\s+", " ", cells[-1])[:160]})
                break
    return out + const_fields(root, game)


def const_fields(root=ROOT, game="sa"):
    """fields() entries of the constants named after a struct (kPedHealth = 0x580u; kLcsPedVehicle in Stories' code)."""
    out = []
    for rel, c in game_consts(root, game):
        if (game == "sa" and not rel.startswith(("src/", "tools/tests/"))) or rel == "src/game/sa_wideids.h":
            continue
        v = c.get("value")
        if v is None or v >= 0x4000 or c["scope"] == "#define":
            continue
        name = re.sub(r"^k(Vcs|Lcs)(?=[A-Z])", "k", c["name"]) if game in ("vcs", "lcs") else c["name"]
        for pre, st in CONST_PREFIX:
            rest = name[len(pre):]
            if name.startswith(pre) and rest[:1].isupper() and not NOT_FIELD.search(rest):
                out.append({"struct": st, "off": v, "pc_off": None, "size": None, "name": c["name"],
                            "status": const_status(rel, c["name"], game), "source": "%s:%d" % (rel, c["line"]),
                            "note": (c.get("comment") or "")[:160]})
                break
    return out


NOT_FIELD = re.compile(r"(Size|Stride|Count|Max|Min|Slots|Cap|Capacity|Mask|Bits?|Limit|Reserve|Entry|Base|Ptr|Ids?|Num|Index|"
                       r"Extra|Kinds?)$|Pool|Grp|Group|Reloc|^Gen|^Cols")


def elsewhere(addr, root=ROOT, game="sa"):
    """[(game, what it is there)] for the other games that know something at the address."""
    out = []
    for g in GAMES:
        if g == game:
            continue
        names = sorted({n for s in symbols_by_addr(root, g).get(addr, []) for n in s.get("syms") or [s["name"]]})
        f = containing_function(addr, root, g)
        what = (["function start"] if f and f[0] == addr else []) + [", ".join(names[:3])] * bool(names)
        if what:
            out.append((g, ": ".join(what)))
    return out


def wrong(value, kind, struct="", game="sa"):
    if game != "sa":
        return None  # KNOWN_WRONG lists San Andreas' values
    k = (value, kind, struct if kind == "off" else "")
    if k in KNOWN_WRONG:
        return KNOWN_WRONG[k]
    if kind == "off":
        for b in STRUCT_BASES.get(struct, []):
            if (value, "off", b) in KNOWN_WRONG:
                return KNOWN_WRONG[(value, "off", b)]
    return None
