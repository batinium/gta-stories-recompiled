"""The VU1 code arranged for a short compile on a phone (tools/device_pack.py; docs/ANDROID.md "What the phone compiles").

tools/vu1_recomp.py writes three kinds of functions. This writes the same code into other files, from which a pack compiles in
well under half the time:
  - exact  `vu1c_pN_cM`    used only with PS2X_VU1_FAST=0, which a phone can't set: replaced by a function that hands the
                           program to the interpreter (what the real one does too when it can't run)
  - fast   `vu1c_pN_cM_t`  unchanged
  - untimed `vu1u_*`       unchanged, apart from the casino images (`vu1u_sa_cas_*`): they are near copies of each other, so
                           the alike ones become one function with the image's number, the code they share in it once.
                           Where the pack has the program's fast version (tools/vu1_fast.py): a function that gives up, for
                           which the game hands the program to the VU1 from then on (the fast ones leave nothing to it)

merge_images() only moves code: every block of the generated code ends in its own jump, so a block that is the same in several images
is written once, and a jump into a block that differs goes to the image's own. split_images() is the way back, for the check.
"""
import glob
import os
import re

HEAD = ('// Arranged by tools/vu1_lean.py from tools/vu1_recomp.py\'s files - do not edit, do not commit.\n#include "vu1_compiled.h"\n\n'
        "namespace vu1gen\n{\n")
START = re.compile(r"^(?:Vu1CompiledResult|Vu1UntimedResult) (vu1[cu]_\w+)\([^;{)]*\)\n\{\n", re.M)
END = "\n}\n\n#if defined(_MSC_VER)\n#pragma float_control(pop)"  # the namespace's, after the last function
BLOCK = re.compile(r"^([PDE]_[0-9a-f]+):", re.M)
JUMP = re.compile(r"\bgoto ([PDE]_[0-9a-f]+);")
CASE = re.compile(r"^    case (0x[0-9a-f]+u): goto (P_[0-9a-f]+);\n", re.M)
ALIKE = 0.75       # an image joins a group when this much of it is already there
GROUP_MAX = 5      # images in one function: its compile time and memory grow with it
FILE_BYTES = 1_100_000
# Flags after the kit's own. Both only leave out work that brings nothing on this code (measured, docs/ANDROID.md).
FAST_FLAGS = ["-mllvm", "-enable-load-pre=false", "-mllvm", "-enable-pre=false"]
KEPT = {"sa_water"}  # src/game/sa_hle_water.cpp runs the start of this one itself
UNTIMED_FLAGS = ["-O1", "-fno-unroll-loops", "-mllvm", "-rotation-max-header-size=0", "-mllvm", "-enable-misched=false"]


def vu1_functions(folder):
    """[(name, text)] of every VU1 function in the generated part files; [] when a file has another shape than expected."""
    out = []
    for path in sorted(glob.glob(os.path.join(glob.escape(folder), "vu1_compiled_part*.cpp"))):
        with open(path, encoding="utf-8") as f:
            text = f.read()
        starts = list(START.finditer(text))
        if not starts or text.count(END) != 1 or len(starts) != text.count("\nVu1CompiledResult ") + text.count("\nVu1UntimedResult "):
            return []
        ends = [m.start() for m in starts[1:]] + [text.index(END)]
        for m, end in zip(starts, ends):
            body = text[m.start():end].rstrip("\n") + "\n"
            if not body.endswith("\n}\n"):
                return []
            out.append((m.group(1), body))
    return out


class Image:
    """One untimed function in pieces: the text before its dispatch switch, its entry points and its blocks."""

    def __init__(self, name, text):
        self.name = name
        self.prologue = text[text.index("{\n") + 2:text.index("dispatch:\n")]
        table = text[text.index("dispatch:\n"):BLOCK.search(text).start()]
        self.entries = dict(CASE.findall(table))
        self.table_rest = CASE.sub("", table)
        body = text[BLOCK.search(text).start():text.rindex("}\n")]
        marks = [m.start() for m in BLOCK.finditer(body)] + [len(body)]
        self.blocks = {}
        for a, b in zip(marks, marks[1:]):
            label = BLOCK.match(body[a:]).group(1)
            self.blocks[label] = body[a + len(label) + 1:b]
        ends = re.compile(r"(goto \w+;|return [\w:]+;(?: \})?)\n\}\n\Z")
        if len(self.blocks) != len(marks) - 1 or not all(ends.search(b) for b in self.blocks.values()):
            raise ValueError(name + ": a block without a jump at its end")


def alike(image, others):
    have = {(k, v) for o in others for k, v in o.blocks.items()}
    return sum(len(v) for k, v in image.blocks.items() if (k, v) in have) / max(1, sum(map(len, image.blocks.values())))


def group(images):
    groups = []
    for im in images:
        best = max((g for g in groups if len(g) < GROUP_MAX and g[0].prologue == im.prologue and g[0].table_rest == im.table_rest),
                   key=lambda g: alike(im, g), default=None)
        if best and alike(im, best) >= ALIKE:
            best.append(im)
        else:
            groups.append([im])
    return groups


def merge_images(images, name):
    """One function for several images, and the functions by which the game calls it."""
    labels = sorted({k for im in images for k in im.blocks}, key=lambda k: (k[0] != "P", k))
    kind = {}  # label -> for each image, the number of its version of the block (None: it has none)
    texts = {}
    for label in labels:
        seen = []
        for im in images:
            text = im.blocks.get(label)
            if text is not None and text not in seen:
                seen.append(text)
        kind[label] = [seen.index(im.blocks[label]) if label in im.blocks else None for im in images]
        texts[label] = seen

    def place(label, members):
        """Where a jump from code of these images goes: the one version they all have, or the label that asks which."""
        kinds = {kind[label][i] for i in members}
        if len(set(kind[label])) == 1:
            return label
        return "%s_v%d" % (label, kinds.pop()) if len(kinds) == 1 and None not in kinds else label

    everyone = range(len(images))
    out = ["static Vu1UntimedResult %s(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs, unsigned image)\n{\n" % name,
           images[0].prologue, "dispatch:\n"]
    rest = images[0].table_rest
    switch = rest.index("    {\n") + len("    {\n")
    out.append(rest[len("dispatch:\n"):switch])
    for pc in sorted({pc for im in images for pc in im.entries}):
        out.append("    case %s: goto P_%s;\n" % (pc, pc[2:-1]))
    out.append(rest[switch:])
    for label in labels:
        if len(set(kind[label])) > 1:
            out.append("%s:\n    switch (image)\n    {\n" % label)
            for v in range(len(texts[label])):
                out.append("    " + " ".join("case %du:" % i for i in everyone if kind[label][i] == v) + " goto %s_v%d;\n" % (label, v))
            out.append("    default: vu.errorPc = s.pc; return Vu1UntimedResult::Error;\n    }\n")
        for v, text in enumerate(texts[label]):
            members = [i for i in everyone if kind[label][i] == v]
            own = label if len(set(kind[label])) == 1 else "%s_v%d" % (label, v)
            out.append(own + ":" + JUMP.sub(lambda m: "goto %s;" % place(m.group(1), members), text))
    out.append("}\n")
    for i, im in enumerate(images):
        out.append("Vu1UntimedResult %s(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)\n"
                   "{\n    return %s(vu, startPc, maxPairs, %du);\n}\n" % (im.name, name, i))
    return "".join(out)


def split_images(text, count):
    """What each image runs, read back out of merge_images()'s text: [{label: block}], for the check."""
    body = text[:text.index("\n}\n", text.rindex("\n%s" % re.findall(r"^([PDE]_[0-9a-f]+(?:_v\d+)?):", text, re.M)[-1])) + 3]
    marks = list(re.finditer(r"^([PDE]_[0-9a-f]+(?:_v\d+)?):", body, re.M))
    blocks = {m.group(1): body[m.end():(marks[k + 1].start() if k + 1 < len(marks) else len(body))] for k, m in enumerate(marks)}
    entries = [p for _, p in CASE.findall(text)]
    images = []
    for i in range(count):
        def follow(label):
            choice = re.match(r"\n    switch \(image\)\n", blocks[label])
            if not choice:
                return label
            m = re.search(r"case %du:[^\n]*? goto (\w+);" % i, blocks[label])
            return m.group(1) if m else None

        got, todo = {}, list(entries)
        while todo:
            at = follow(todo.pop())
            if at is None or at.split("_v")[0] in got:
                continue
            got[at.split("_v")[0]] = re.sub(r"\bgoto ([PDE]_[0-9a-f]+)(?:_v\d+)?;", r"goto \1;", blocks[at])
            todo += re.findall(r"\bgoto ([PDE]_[0-9a-f]+(?:_v\d+)?);", blocks[at])
        images.append(got)
    return images


def fast_programs(generated):
    """The untimed programs that have a fast version in <generated>/fast (tools/vu1_fast.py)."""
    try:
        with open(os.path.join(generated, "fast", "vu1_fast_table.cpp"), encoding="utf-8") as f:
            return set(re.findall(r'^    \{"(\w+)", code_\1, ', f.read(), re.M))
    except OSError:
        return set()


def write_lean(folder, out, write_if_changed, replaced=()):
    """Writes the arranged files into `out`: [(path, extra flags)], the slowest first; [] when the generated files have
    another shape (they are compiled as they are then). `replaced`: the untimed programs whose fast version the pack has."""
    all_functions = vu1_functions(folder)
    if not all_functions:
        return []
    exact = [n for n, _ in all_functions if n.startswith("vu1c_") and not n.endswith("_t")]
    fast = [t for n, t in all_functions if n.startswith("vu1c_") and n.endswith("_t")]
    gone = {"vu1u_" + p for p in replaced if p not in KEPT}
    left_out = [n for n, _ in all_functions if n in gone]
    all_functions = [(n, t) for n, t in all_functions if n not in gone]
    casino = [(n, t) for n, t in all_functions if n.startswith("vu1u_sa_cas_")]
    untimed = [t for n, t in all_functions if n.startswith("vu1u_") and not n.startswith("vu1u_sa_cas_")]
    try:
        groups = group([Image(n, t) for n, t in casino])
    except (ValueError, AttributeError, KeyError):
        groups, untimed = [], untimed + [t for _, t in casino]
    files = []

    def add(name, texts, flags):
        path = os.path.join(out, name + ".cpp")
        write_if_changed(path, HEAD + "\n".join(texts) + "}\n")
        files.append((path, flags))

    for k, images in enumerate(groups):
        add("vu1_casino%02d" % k, [merge_images(images, "vu1m_casino%d" % k)], UNTIMED_FLAGS)
    for name, texts, flags in (("vu1_untimed", untimed, UNTIMED_FLAGS), ("vu1_fast", fast, FAST_FLAGS)):
        part, size, k = [], 0, 0
        for text in texts:
            if part and size + len(text) > FILE_BYTES:
                add("%s%02d" % (name, k), part, flags)
                part, size, k = [], 0, k + 1
            part.append(text)
            size += len(text)
        if part:
            add("%s%02d" % (name, k), part, flags)
    add("vu1_exact", ["Vu1CompiledResult %s(VU1Interpreter &, uint64_t, uint64_t &) { return Vu1CompiledResult::Continue; }\n" % n
                      for n in exact] +
        ["Vu1UntimedResult %s(Vu1UntimedState &vu, uint32_t startPc, uint64_t)\n{\n    vu.errorPc = startPc;\n    return Vu1UntimedResult::Error;\n}\n" % n
         for n in left_out], [])
    return files
