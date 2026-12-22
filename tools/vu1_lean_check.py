#!/usr/bin/env python3
"""Checks tools/vu1_lean.py (the VU1 code arranged for a phone's compile) on made-up functions, and, when the generated code is
here, that every casino image comes back block for block out of the merged function.

  python3 tools/vu1_lean_check.py [generated-sa/vu1]
"""
import os
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vu1_lean as lean  # noqa: E402

failed = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failed.append(what)


def untimed(name, blocks, entries):
    table = "".join("    case 0x%su: goto P_%s;\n" % (e, e) for e in entries)
    return ("Vu1UntimedResult %s(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)\n{\n    VU1State &s = vu.s;\n"
            "    s.pc = startPc;\ndispatch:\n    switch (s.pc)\n    {\n%s    default: vu.errorPc = s.pc; return Vu1UntimedResult::Error;\n    }\n"
            % (name, table) + "".join("%s: // x\n{\n    %s\n}\n" % b for b in blocks) + "}\n")


def reached(image):
    got, todo = {}, list(image.entries.values())
    while todo:
        at = todo.pop()
        if at not in got:
            got[at] = image.blocks[at]
            todo += lean.JUMP.findall(image.blocks[at])
    return got


def same(images):
    back = lean.split_images(lean.merge_images(images, "m"), len(images))
    return all(reached(im) == b for im, b in zip(images, back))


long_block = "run(" + "1, " * 60 + "0); "
a = untimed("vu1u_sa_cas_a", [("P_0000", long_block + "if (taken) goto D_0000;\n    goto P_0008;"), ("P_0008", "one(); goto P_0010;"),
                              ("P_0010", "two(); goto dispatch;"), ("D_0000", "slot(); goto P_0010;")], ["0000", "0008", "0010"])
b = a.replace("cas_a", "cas_b").replace("one();", "other();")
c = untimed("vu1u_sa_cas_c", [("P_0000", long_block + "if (taken) goto D_0000;\n    goto P_0008;"), ("P_0008", "one(); goto P_0018;"),
                              ("P_0018", "three(); return Vu1UntimedResult::Ended;"), ("D_0000", "slot(); goto P_0018;")], ["0000", "0008", "0018"])
images = [lean.Image("vu1u_sa_cas_" + n, t) for n, t in (("a", a), ("b", b), ("c", c))]
check(same(images[:2]), "two images that differ in one block: each gets its own back")
check(same(images), "an image with a block the others lack")
merged = lean.merge_images(images[:2], "m")
check(merged.count("run(") == 1 and merged.count("two();") == 1, "shared blocks are written once")
check(merged.count("switch (image)") == 1, "only the block that differs asks for the image")
check([len(g) for g in lean.group(images[:2])] == [2], "alike images make one group")

with tempfile.TemporaryDirectory() as work:
    def part(text):
        with open(os.path.join(work, "vu1_compiled_part00.cpp"), "w", encoding="utf-8") as f:
            f.write('#include "vu1_compiled.h"\nnamespace vu1gen\n{\n' + text + "}\n\n#if defined(_MSC_VER)\n#pragma float_control(pop)\n#endif\n")

    timed = "Vu1CompiledResult vu1c_p0_c0%s(VU1Interpreter &vu, uint64_t budgetEnd, uint64_t &pairsRun)\n{\n    body%s();\n}\n"
    part("\n".join((timed % ("", "Exact"), timed % ("_t", "Fast"), a, b)))
    written = {}
    files = lean.write_lean(work, work, lambda p, t: written.__setitem__(os.path.basename(p), t))
    everything = "".join(written.values())
    check("bodyFast" in everything and "bodyExact" not in everything, "the fast functions stay, the exact ones are stubs")
    check(all(("%s(" % n) in everything for n in ("vu1c_p0_c0", "vu1c_p0_c0_t", "vu1u_sa_cas_a", "vu1u_sa_cas_b")), "every function is still defined")
    check(len(files) == 3, "one file a kind: " + str(sorted(written)))
    part("Vu1CompiledResult vu1c_p0_c0(VU1Interpreter &vu) { return x; }\n")
    check(lean.write_lean(work, work, lambda p, t: None) == [], "a file of another shape: nothing is arranged (compiled as it is)")

folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "generated-sa", "vu1")
if os.path.isdir(folder):
    casino = [lean.Image(n, t) for n, t in lean.vu1_functions(folder) if n.startswith("vu1u_sa_cas_")]
    groups = lean.group(casino)
    check(casino and all(same(g) for g in groups), "the game's %d casino images in %d functions: every block comes back" % (len(casino), len(groups)))
    check(all(len(reached(im)) == len(im.blocks) for im in casino), "and none was unreachable")
else:
    print("skip the game's own code: not generated here")
print("vu1_lean_check: " + ("%d FAILED" % len(failed) if failed else "ok"))
sys.exit(1 if failed else 0)
