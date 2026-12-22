#!/usr/bin/env python3
"""Find functions of one PS2 executable in another by their code, and carry the names over.

Two games built with the same compiler and libraries hold the same library functions at other addresses. Two functions
match when their instructions are equal apart from what the linker filled in (call and jump targets, addresses built
with lui, gp-relative offsets). Where that leaves several candidates, the call graph decides: matched functions call
matched functions in the same order.

    python -I tools/match_functions.py <elf A> <functions A.csv> <elf B> <functions B.csv> [--names NAMES.csv] [--out OUT.csv]

The function maps are Name,Start,End,Size files (tools/ghidra_analyze.py, tools/find_functions.py). --names: more names
for A, same format or Address,Name. The output lists A's start, B's start, the size in instructions, the name and how
the pair was found (code: the only one with this code; call: from the call graph).
Only names and addresses are written, no code. A match is evidence, not proof: short functions are often alike.
"""
import argparse
import collections
import csv
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

JUMPS = (2, 3)
LOADS_STORES = set(range(0x20, 0x40)) | {0x1A, 0x1B, 0x1E, 0x1F}
IMMEDIATES = {0x09, 0x0D, 0x19}  # addiu, ori, daddiu


class Image:
    def __init__(self, path):
        d = open(path, "rb").read()
        phoff, phnum = struct.unpack_from("<I", d, 28)[0], struct.unpack_from("<H", d, 44)[0]
        self.segments = []
        for i in range(phnum):
            p = struct.unpack_from("<8I", d, phoff + 32 * i)
            if p[0] == 1 and p[4]:
                self.segments.append((p[2], d[p[1]:p[1] + p[4]]))

    def words(self, lo, hi):
        for base, blob in self.segments:
            if base <= lo and hi <= base + len(blob):
                return struct.unpack_from("<%dI" % ((hi - lo) // 4), blob, lo - base)
        return ()


def masked(words):
    """The instructions without linker-made fields, and the function's call targets in order."""
    out, calls = [], []
    upper = {28}  # registers that hold an address from lui, and gp
    for w in words:
        op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
        if op in JUMPS:
            if op == 3:
                calls.append((w & 0x3FFFFFF) << 2)
            out.append(op << 26)
        elif op == 0x0F:
            upper.add(rt)
            out.append(w & 0xFFFF0000)
        elif op in IMMEDIATES or op in LOADS_STORES:
            out.append(w & 0xFFFF0000 if rs in upper else w)
            if rt != 28 and rt in upper and (op in IMMEDIATES or 0x20 <= op < 0x28):
                upper.discard(rt)
        else:
            out.append(w)
    return tuple(out), calls


def load(image, path):
    functions = {}
    for r in csv.DictReader(open(path, encoding="utf-8")):
        lo, hi = int(r["Start"], 16), int(r["End"], 16)
        words = list(image.words(lo, hi))
        while words and words[-1] == 0:  # padding; a delay slot's nop goes too, in both
            words.pop()
        if words:
            code, calls = masked(words)
            functions[lo] = (code, calls, r["Name"])
    return functions


def pair_functions(a, b, smallest=6):
    by_code = collections.defaultdict(list), collections.defaultdict(list)
    for side, functions in enumerate((a, b)):
        for lo, (code, _, _) in functions.items():
            by_code[side][code].append(lo)
    pairs, taken, how = {}, set(), {}

    def add(x, y, why):
        if x in pairs or y in taken:
            return False
        pairs[x], how[x] = y, why
        taken.add(y)
        return True

    for code, xs in by_code[0].items():
        ys = by_code[1].get(code, ())
        if len(xs) == 1 and len(ys) == 1 and len(code) >= smallest:
            add(xs[0], ys[0], "code")
    queue = list(pairs)
    while queue:
        x = queue.pop()
        for p, q in zip(a[x][1], b[pairs[x]][1]):
            if p in a and q in b and a[p][0] == b[q][0] and add(p, q, "call"):
                queue.append(p)
    return pairs, how


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("elf_a", "map_a", "elf_b", "map_b"):
        ap.add_argument(name)
    ap.add_argument("--names", action="append", default=[])
    ap.add_argument("--out")
    args = ap.parse_args()
    a, b = load(Image(args.elf_a), args.map_a), load(Image(args.elf_b), args.map_b)
    names = {}
    for path in args.names:
        for r in csv.DictReader(open(path, encoding="utf-8")):
            names[int(r.get("Address") or r["Start"], 16)] = r["Name"]
    pairs, how = pair_functions(a, b)
    size = sum(len(a[x][0]) for x in pairs)
    print("%d of %d functions of A found in B (%d of %d in B): %.1f%% of A's code, %.1f%% of B's" % (
        len(pairs), len(a), len(pairs), len(b), 100.0 * size / max(1, sum(len(f[0]) for f in a.values())),
        100.0 * size / max(1, sum(len(f[0]) for f in b.values()))))
    if args.out:
        with open(args.out, "w", encoding="utf-8", newline="\n") as f:
            f.write("A,B,Instructions,Name,How\n")
            for x in sorted(pairs):
                f.write("0x%08X,0x%08X,%d,%s,%s\n" % (x, pairs[x], len(a[x][0]), names.get(x, a[x][2]), how[x]))
        print("wrote " + args.out)


if __name__ == "__main__":
    main()
