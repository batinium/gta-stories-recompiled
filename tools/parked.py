#!/usr/bin/env python3
"""Parked paths: code that is in the repository but not yet on the shared code (docs/SHARED_CODE.md "Parked paths").

    python3 tools/parked.py            the gate `parked`: the list is well formed and did not grow; exit 1 otherwise
    python3 tools/parked.py --list     the parked prefixes with their reasons

A game that joins the repository with its own copies of shared code (GTA Stories, 2026-12-21) is ported stage by stage. Until a
stage ports a folder, the gates that would trip on the old copies (shared_code, platform_rules, docs, old_python) leave it out:
they call `is_parked(path, gate)`. The list is tools/parked_paths.txt, one prefix per line followed by its reason. A prefix may name
in brackets the gates it is still parked for, `games/x/ [shared_code] reason`: every other gate covers it. Without brackets it is
parked for all four.

The list only shrinks. Every prefix that is in the list as it was committed (HEAD) may stay or go; a prefix that is NOT in
HEAD's list fails the gate unless its reason carries `grow-ok: <why>` (the documented exception). A prefix
that names nothing in the tree any more fails too: take it off. A gate is a part of the list like a prefix: once an entry is
parked for fewer gates, naming one more (or dropping the brackets) is growth. When HEAD has no list yet (the commit that brings the list
in, or a merge into a branch without it), every entry is new and the check only looks at the form.
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = "tools/parked_paths.txt"
GROW = "grow-ok:"
GATES = ("shared_code", "platform_rules", "docs", "old_python")  # the gates that leave parked paths out

_cache = {}


def parse_list(text):
    """-> [(prefix, reason, line number)] of the list's text; blank lines and lines starting with # are left out."""
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        parts = s.split(None, 1)
        out.append((parts[0], parts[1].strip() if len(parts) > 1 else "", n))
    return out


def gates_of(reason):
    """The gates an entry is parked for: the ones in the brackets its reason starts with, else all."""
    if not reason.startswith("["):
        return GATES
    return tuple(reason[1:].split("]", 1)[0].replace(",", " ").split())


def parked_entries(root=ROOT):
    root = os.path.abspath(root)
    if root not in _cache:
        try:
            with open(os.path.join(root, LIST), encoding="utf-8") as f:
                _cache[root] = parse_list(f.read())
        except OSError:
            _cache[root] = []
    return _cache[root]


def prefixes(root=ROOT, gate=None):
    """The parked prefixes; with `gate` only those parked for it."""
    return tuple(p for p, reason, _ in parked_entries(root) if gate is None or gate in gates_of(reason))


def is_parked(rel, gate, root=ROOT):
    """True when the repository-relative path `rel` ('/' or os.sep) lies under a prefix parked for `gate` (one of GATES)."""
    rel = rel.replace(os.sep, "/")
    if os.path.isabs(rel):
        rel = os.path.relpath(rel, root).replace(os.sep, "/")
    return any(rel == p.rstrip("/") or rel.startswith(p if p.endswith("/") else p + "/") for p in prefixes(root, gate))


def committed(root):
    """HEAD's list, or None when HEAD has none (the list comes in now, or this branch has none)."""
    r = subprocess.run(["git", "-C", root, "show", "HEAD:" + LIST], capture_output=True)
    if r.returncode != 0:
        return None
    return parse_list(r.stdout.decode("utf-8", "replace"))


def check(root=ROOT):
    problems, notes = [], []
    now = parked_entries(root)
    before = committed(root)
    old = {p: set(gates_of(r)) for p, r, _ in before} if before is not None else None
    seen = set()
    for p, reason, n in now:
        where = "%s:%d %s" % (LIST, n, p)
        if p in seen:
            problems.append("%s: listed twice" % where)
        seen.add(p)
        if p.startswith("/") or ".." in p.split("/") or p in (".", "./"):
            problems.append("%s: a prefix is a path inside the repository, like games/stories/" % where)
        gates = gates_of(reason)
        if not gates or set(gates) - set(GATES):
            problems.append("%s: the brackets name gates of parked paths: %s" % (where, ", ".join(GATES)))
        if len(reason.split("]", 1)[-1].split() if reason.startswith("[") else reason.split()) < 3:
            problems.append("%s: needs a reason (a sentence: what is parked and which stage ports it)" % where)
        if not os.path.exists(os.path.join(root, p)):
            gone = subprocess.run(["git", "-C", root, "cat-file", "-e", "HEAD:" + p.rstrip("/")], capture_output=True).returncode == 0
            if gone or (old is not None and p in old):
                problems.append("%s: names nothing in the tree any more: take it off the list" % where)
            else:
                notes.append("%s: not in the tree yet (the change that brings it in follows)" % where)
        more = sorted(set(gates) - old[p]) if old is not None and p in old else []
        if more or (old is not None and p not in old):
            i = reason.find(GROW)
            if i < 0 or len(reason[i + len(GROW):].split()) < 3:
                problems.append("%s: new on the list%s, which only shrinks; port the code instead, or (a deliberate exception) end the "
                                "reason with '%s <why>' and say why in the commit message" % (where, " for " + ", ".join(more) if more else "", GROW))
    return problems, notes, before is None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--list", action="store_true", help="print the parked prefixes and their reasons")
    ap.add_argument("--root", default=ROOT)
    a = ap.parse_args(argv)
    if a.list:
        for p, reason, _ in parked_entries(a.root):
            print("%-32s %s" % (p, reason))
        return 0
    problems, notes, new_list = check(a.root)
    for p in notes:
        print("[parked] note: " + p)
    for p in problems:
        print("[parked] " + p)
    print("parked: %d prefix(es)%s, %d problem(s)" % (len(parked_entries(a.root)), " (the list is new in this change)" if new_list else "",
                                                       len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
