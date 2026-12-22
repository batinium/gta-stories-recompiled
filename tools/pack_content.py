#!/usr/bin/env python3
"""What a game pack is made of, as ids (docs/ANDROID.md "The game pack"): the CONTENT id and the LAYOUT id.

A pack (libsa_game.so) is the code recompiled from the player's disc. The app refuses it only where it cannot work:
the interface id (`abi`, CMake: the runtime's headers and src/android/pack_abi.h; tools/pack_abi_check.py holds it at the released one), the format, the game, the disc's
executable, the processor baseline and the library's checksum. Everything else about "which source made it" is the
content id here, and it never refuses a pack: a pack with another content id still plays, and the app only says that a
newer one is available (launcher/model/pack_status.cpp).

  content_id(root, abi, flags)   16 hex digits over what really determines the pack's code:
        - the recompiler's source, its config and function map, the translation scripts: the files tools/recompile.py
          lists as STAMP_INPUTS (the same list that says when generated code is out of date), read from the tree's own
          recompile.py; of recompile.py itself only the code that makes code (not why_recompile and its helpers)
        - the pack's own C++ glue, src/android/pack_entry.cpp, and what writes the second versions of busy functions
        - the interface id
        - the code generation flags that change results (canonical_flags): target, baseline (-march), floating point
          and aliasing options, the defines of the runtime headers; not the optimisation level, link-time optimisation,
          hardening or debug flags
        - MIN_REVISION below
      Not in it: the commit, the version, a path, a date, the platform, any file outside the list. A checkout in another
      folder, with other line endings, comment lines or a build folder inside gives the same id; the same id comes out
      of the computer's tree, the app's build and the phone's copy of the kit (a folder with the same files).

  layout_from_json / _flags       the guest addresses and sizes the recompiler moved the game's tables to
      (tools/relocate_tables.py -> generated-sa/relocate_tables.json). The generated code has them baked in and the app
      is compiled with the same numbers (SA_*_BASE, SA_*_CAPACITY, SA_*_EXTRA): a pack with other numbers than the app
      would write over other memory, and no header says so. Written to pack.json as `layout`; a pack without it (0.1.0,
      0.1.1) is accepted, one with another is refused (code "layout").

MIN_REVISION is THE place to say "a pack made before this change can no longer work with this app". Default 0: not
needed. Raise it, in the commit that makes the app depend on a change in the pack's code (a fix the app relies on), and
say why in the comment below. Packs record the number they were made with (`content_rev`; none = 0) and the app refuses
a pack with a lower one with "make it again". The number is in the content id too.

REVISION numbers the fixes in the converted code that every player should have. Raise it by one in the commit that changes the
converted code and give the number its sentence in launcher/model/fixes.h. A pack and a build on a computer record the number
they were made with (`content_rev`; `revision` of recompile_stamp.json and build_info.json). A computer is held to it: after the
update the launcher names the fix and asks for the build, also when the player only presses Play.

PACK_REVISION is THE number that decides about phones: a pack made with a lower one still plays, but the app says "The game pack
has to be made once more", why, and asks before Play, once. 0 = no pack has to be made again. Set it to a fix's number only when
the app cannot help an old pack itself (a pack costs a phone an hour); at most REVISION.
"""
import ast
import hashlib
import json
import os
import re

# Raise this (and say why here) only when the app can no longer run a pack made before the change: a fix in generated
# code the app depends on. Not for anything that merely makes a pack better: that is the content id's "newer pack
# available". History: (none yet)
MIN_REVISION = 0

# The fixes in the converted code (above), each with its sentence in launcher/model/fixes.h. History:
#   1  the casino doors (Four Dragons): tools/relocate_tables.py LOADEDVEH_CODE_PCS
#   2  the hand models of the gang signs are held while peds use them: tools/relocate_tables.py scan() (a call's delay slot)
REVISION = 2

# The fix a phone's pack has to have, or the player is asked to make it again (above). 0: none.
# (The app guards an old pack itself, src/game/sa_newids.cpp. Fix 1: SA_PEDLIST_GUARD, fix 2: SA_HANDMODEL_GUARD.)
PACK_REVISION = 0

GAME = "sa"  # whose files the ids here are made from; another game's pack: content_id_of
DEFAULT_MARCH = "armv8-a"  # the -march of every Android native library and pack: ARMv8.0, with -moutline-atomics (LSE where there)
RECOMPILE = "tools/recompile.py"
GLUE = ("src/android/pack_entry.cpp", "tools/fast_functions.py", "tools/fast_functions.txt", "tools/vu1_fast.py")
# recompile.py's functions that only decide whether generated code is out of date: not what makes the code
# and the ones that start programs, say what happens or tell the app's build where the tables are
STALENESS = ("why_recompile", "generated_files", "inputs_hash", "read_stamp", "write_stamp", "stamp_inputs", "step", "generated_root",
             "reloc_base", "cmake_game_defines", "for_recompiler", "toml_paths", "run_logged", "main")
NOT_CODE = ("third_party/PS2Recomp/ps2xRecomp/tools/",)  # Ghidra scripts: the analysis, long done (game/sa holds its result)
SOURCE_EXT = (".cpp", ".h", ".hpp", ".inl", ".txt", ".cmake", ".toml", ".csv", ".py", ".java")
HASH_COMMENT_EXT = (".py", ".toml", ".cmake", ".txt")
# flags that change speed or size, not what the code computes: left out of the id
SPEED_FLAGS = ("-O", "-flto", "-fdata-sections", "-ffunction-sections", "-funwind-tables", "-fstack-protector",
               "-fno-stack-protector", "-D_FORTIFY_SOURCE", "-DNDEBUG", "-fPIC", "-g", "-DANDROID", "-Dps2")


def made_with():
    """The number what is converted now carries (pack.json `content_rev`, `revision` of recompile_stamp.json)."""
    return max(MIN_REVISION, REVISION)


def arch_name(march):
    """The CPU baseline a pack says it was built for (pack.json "arch"): "armv8.0" for -march=armv8-a, "armv8.2" for
    armv8.2-a (any "+extension" is dropped), else the -march itself. The app on an ARMv8.0 phone (no LSE atomics, no RDM) refuses all but "armv8.0"; a
    pack with no "arch" (made before this field) counts as "armv8.2"."""
    m = (march or DEFAULT_MARCH).split("+")[0]
    v = re.fullmatch(r"armv8(?:\.(\d))?-a", m)
    return "armv8.%s" % (v.group(1) or "0") if v else m


def flags_arch(flags):
    """arch_name of the -march in compile flags (the runtime's compile command), the last one given."""
    marches = [f[len("-march="):] for f in flags if f.startswith("-march=")]
    return arch_name(marches[-1] if marches else DEFAULT_MARCH)


def canonical_flags(flags):
    """The flags that change what the code computes, in a fixed form: the target, the baseline (the last -march, as
    arch_name says it), then the rest sorted without duplicates."""
    keep = sorted({f for f in flags if not f.startswith("-march=") and not f.startswith("--target=")
                   and not f.startswith(SPEED_FLAGS)})
    return [f for f in flags if f.startswith("--target=")][-1:] + ["arch=" + flags_arch(flags)] + keep


def _normalised(path, rel):
    """A file's text as the id sees it: LF line endings, no trailing blanks or blank lines, no whole-line comments."""
    with open(path, "rb") as f:
        text = f.read().decode("utf-8", "replace").replace("\r\n", "\n")
    if rel == RECOMPILE:
        text = _without_defs(text, STALENESS)
    mark = "#" if rel.endswith(HASH_COMMENT_EXT) else "//" if rel.endswith((".cpp", ".h", ".hpp", ".inl", ".java")) else None
    lines = (ln.rstrip() for ln in text.split("\n"))
    return "\n".join(ln for ln in lines if ln and not (mark and ln.lstrip().startswith(mark)))


def _without_defs(text, names):
    """`text` of a Python file without its top-level functions `names` (each up to the next top-level statement)."""
    out, skipping = [], False
    for ln in text.split("\n"):
        if re.match(r"def (%s)\(" % "|".join(names), ln):
            skipping = True
        elif skipping and ln and not ln[0].isspace() and not ln.startswith((")", "#")):
            skipping = False
        if not skipping:
            out.append(ln)
    return "\n".join(out)


def recompile_inputs_at(root):
    """tools/recompile.py's STAMP_INPUTS of the tree at `root`, read without importing it."""
    with open(os.path.join(root, RECOMPILE), encoding="utf-8") as f:
        for node in ast.parse(f.read()).body:
            if isinstance(node, ast.Assign) and any(getattr(t, "id", "") == "STAMP_INPUTS" for t in node.targets):
                return list(ast.literal_eval(node.value))
    raise SystemExit("pack_content: no STAMP_INPUTS in %s/%s" % (root, RECOMPILE))


def content_files(root):
    """The files (relative, sorted) the content id reads."""
    found = set(GLUE)
    for rel in recompile_inputs_at(root) + [RECOMPILE]:
        path = os.path.join(root, rel)
        if os.path.isfile(path):
            found.add(rel)
            continue
        for d, dirs, names in os.walk(path):
            dirs[:] = [x for x in dirs if not x.startswith(".") and x not in ("__pycache__", "build")]
            for name in names:
                if name.endswith(SOURCE_EXT) and not name.startswith("."):
                    found.add(os.path.relpath(os.path.join(d, name), root).replace(os.sep, "/"))
    return sorted(f for f in found if not f.startswith(NOT_CODE))


def _files_digest(root, files):
    out = []
    for rel in files:
        path = os.path.join(root, rel)
        if os.path.isfile(path):
            out.append("%s %s\n" % (rel, hashlib.sha1(_normalised(path, rel).encode()).hexdigest()))
        else:
            out.append("%s missing\n" % rel)
    return "".join(out)


def converter_id(root):
    """What the converted code is made with (40 hex digits): the files above without the pack's glue. tools/recompile.py's stamp
    has it: the disc is read and converted again only when this changes, not for a comment, a line ending, a date, a path or a
    script that only starts the programs."""
    return hashlib.sha1(("converter 2\n" + _files_digest(root, [f for f in content_files(root) if f not in GLUE])).encode()).hexdigest()


def content_id_of(inputs, abi, flags):
    """The content id of another game's pack: `inputs`, its recompile.py's inputs_hash(), says what its converted code is made with."""
    return hashlib.sha1(("inputs %s\nabi %s\nflags %s\n" % (inputs, abi, " ".join(canonical_flags(flags)))).encode()).hexdigest()[:16]


def content_id(root, abi, flags):
    """The content id (16 hex digits) of the source tree `root` for interface `abi` and code generation flags `flags`
    (device_pack.codegen_flags of the runtime's compile command)."""
    h = hashlib.sha1()
    h.update(("abi %s\nrevision %d\nflags %s\n" % (abi, MIN_REVISION, " ".join(canonical_flags(flags)))).encode())
    h.update(_files_digest(root, content_files(root)).encode())
    return h.hexdigest()[:16]


# ---- the layout ---------------------------------------------------------------------------------------------------------
# relocate_tables.json's table -> the CMake / compile definitions of the app (CMakeLists.txt, tools/recompile.py's
# cmake_game_defines): (base, capacity)
TABLE_DEFINES = {
    "ptrs": ("SA_MODELINFO_PTRS_BASE", None), "stream": ("SA_STREAMINFO_BASE", None),
    "cargen": ("SA_CARGEN_BASE", "SA_CARGEN_CAPACITY"), "img": ("SA_IMAGE_BASE", "SA_IMAGE_CAPACITY"),
    "objdat": ("SA_OBJECTDAT_BASE", "SA_OBJECTDAT_CAPACITY"), "carcols": ("SA_CARCOLS_BASE", "SA_CARCOLS_CAPACITY"),
    "darkel": ("SA_DARKEL_BASE", "SA_DARKEL_CAPACITY"), "vislist": ("SA_VISLIST_BASE", "SA_VISLIST_CAPACITY"),
    "lodlist": ("SA_LODLIST_BASE", "SA_LODLIST_CAPACITY"), "invlist": ("SA_INVLIST_BASE", "SA_INVLIST_CAPACITY"),
    "scratchlod": ("SA_SCRATCHLOD_BASE", "SA_SCRATCHLOD_CAPACITY"), "loadedveh": ("SA_LOADEDVEH_BASE", "SA_LOADEDVEH_CAPACITY"),
    "cargrp": ("SA_CARGRP_BASE", "SA_CARGRP_CAPACITY"), "cargrpcnt": ("SA_CARGRPCNT_BASE", None),
    "pedgrp": ("SA_PEDGRP_BASE", "SA_PEDGRP_CAPACITY"), "pedgrpcnt": ("SA_PEDGRPCNT_BASE", None),
    "carmods": (None, "SA_CARMODS_SLOTS"),
}
EXTRAS = (("id_extra", "SA_ID_EXTRA"), ("txd_extra", "SA_TXD_EXTRA"), ("col_extra", "SA_COL_EXTRA"), ("ipl_extra", "SA_IPL_EXTRA"))


def layout_from_json(path):
    """The layout string ("SA_CARGEN_BASE=167247872,...", sorted) of a generated-sa/relocate_tables.json, "" when there is
    none or it names no table (generated code from before the relocation pass)."""
    try:
        with open(path, encoding="utf-8") as f:
            j = json.load(f)
    except (OSError, ValueError):
        return ""
    pairs = {}
    for table, (base, cap) in TABLE_DEFINES.items():
        entry = (j.get("tables") or {}).get(table)
        if not entry:
            continue
        if base and "new_base" in entry:
            pairs[base] = int(entry["new_base"])
        if cap and "capacity" in entry:
            pairs[cap] = int(entry["capacity"])
        if table == "cargrp" and "members" in entry:
            pairs["SA_CARGRP_MEMBERS"] = int(entry["members"])
    for key, name in EXTRAS:
        if key in j:
            pairs[name] = int(j[key])
    return ",".join("%s=%d" % kv for kv in sorted(pairs.items()))


def layout_from_flags(flags):
    """The same string out of a compile command's -DSA_X_BASE=0x...u definitions (the app's own numbers). Only the names
    a pack's layout can have."""
    names = {n for pair in TABLE_DEFINES.values() for n in pair if n} | {n for _, n in EXTRAS} | {"SA_CARGRP_MEMBERS"}
    pairs = {}
    for f in flags:
        m = re.fullmatch(r"-D(SA_[A-Z0-9_]+)=(0[xX][0-9a-fA-F]+|\d+)[uU]?", f)
        if m and m.group(1) in names:
            pairs[m.group(1)] = int(m.group(2), 0)
    return ",".join("%s=%d" % kv for kv in sorted(pairs.items()))
