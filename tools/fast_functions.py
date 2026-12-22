#!/usr/bin/env python3
"""Second versions of the game's busiest functions that keep the guest's registers in host registers (docs/PERFORMANCE.md "Guest
registers in host registers").

The recompiler writes every guest instruction as C++ that loads and stores the register file in memory (R5900Context). Where a
function may be entered at any instruction (it calls through a pointer), no value survives from one instruction to the next
either. This tool reads that generated code for the functions in tools/fast_functions.txt and writes the same instructions with
the registers as local variables: loaded at the entry, stored before every call, return and scheduler stop, loaded again after a
call. Nothing else changes: every memory access, call and scheduler charge happens in the same order with the same values. A
function is entered at its start, after its calls and at its loops; anywhere else its first version runs.

    python3 tools/fast_functions.py <generated folder>     (generated-sa; its ee/ is read) -> <generated folder>/fast/*.cpp
    python3 tools/fast_functions.py <generated folder> --verify     also the pair of versions SA_EE_VERIFY=1 compares
    python3 tools/fast_functions.py <generated folder> --show 0x123770     one function's second version on the screen

tools/build.py, android.py and ios.py run it before every configure; only files that differ are written. SA_FAST_VERIFY_BUILD=1 in their
environment is --verify. SA_FAST_FUNCS=0 runs the first versions; SA_FAST_SKIP=0x...,0x... leaves some out. A function whose code has a form this tool does not know is left alone
(listed at the end).
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "tools", "fast_functions.txt")
PART_LINES = 9000  # C++ lines in one file: small enough to compile side by side

COMMENT = re.compile(r"^\s*// 0x([0-9a-f]+): 0x([0-9a-f]+)(?:\s|$)")
LABEL = re.compile(r"^label_(?:fallthrough_0x)?[0-9a-f]+:$")
HEAD = re.compile(r"^// Address: 0x([0-9a-f]+) - 0x([0-9a-f]+)", re.M)
NAME = re.compile(r"^PS2_GUEST_CC void (\w+)\(uint8_t\* ?rdram, R5900Context\* (?:__restrict )?ctx, PS2Runtime \*runtime\) \{", re.M)
ACCESS = re.compile(r"^\{ constexpr uint32_t ps2AccessPc = 0x[0-9A-Fa-f]+u; (.*) \}$", re.S)
REGISTER = re.compile(r"\b(GPR_U32|GPR_S32|GPR_U64|GPR_S64|GPR_VEC)\(ctx,\s*(\d+)\)")
SETTER = re.compile(r"\bSET_GPR_(U32|ZE32|S32|U64|S64|VEC)\(ctx,\s*(\d+),\s*")
MEMBER = re.compile(r"\bctx->(\w+)(?:\[(\d+)\])?")
WRITTEN = re.compile(r"(?:&ctx->(\w+)(?:\[(\d+)\])?\s*,\s*&\w+,|\bctx->(\w+)(?:\[(\d+)\])?\s*[|&+\-]?=(?!=))")
FLOW_END = re.compile(r"^\s*(ctx->in_delay_slot = false;|if \(branch_taken|if \(!runtime->dispatchGuestBranch|goto |ctx->pc = |#if|return;|"
                      r"fn_\w+\(rdram|switch \(jumpTarget|label_|\{$)")
# the parts of R5900Context kept in local variables: name -> C++ type
KEPT = {"f": "float", "vu0_vf": "__m128", "f_acc": "float", "fcr31": "uint32_t", "hi": "uint64_t", "lo": "uint64_t", "hi1": "uint64_t",
        "lo1": "uint64_t", "sa": "uint32_t", "vu0_acc": "__m128", "vi": "uint16_t"}
VU0 = ("vu0_vf", "vu0_acc", "vi")
PC_ONLY = ("pc", "in_delay_slot", "branch_pc")


class Unknown(Exception):
    """A form of generated code this tool does not know: the function keeps its first version."""


def closing(text, at):
    """The index of the parenthesis that closes the one before text[at]."""
    depth = 1
    for i in range(at, len(text)):
        depth += (text[i] == "(") - (text[i] == ")")
        if not depth:
            return i
    raise Unknown("parentheses")


class Instruction:
    def __init__(self, address, word):
        self.address, self.word = address, word
        self.body = []
        self.copies = 0

    op = property(lambda s: s.word >> 26)
    rs = property(lambda s: s.word >> 21 & 31)
    rt = property(lambda s: s.word >> 16 & 31)
    rd = property(lambda s: s.word >> 11 & 31)
    fn = property(lambda s: s.word & 63)
    imm = property(lambda s: (s.word & 0x7FFF) - (s.word & 0x8000))

    def kind(self):
        """None: no control flow. Else j, jal, jr, jalr, branch, likely."""
        if self.op in (2, 3):
            return "j" if self.op == 2 else "jal"
        if self.op == 0 and self.fn in (8, 9):
            return "jr" if self.fn == 8 else "jalr"
        if self.op in (4, 5, 6, 7) or (self.op == 1 and self.rt in (0, 1)) or (self.op in (16, 17) and self.rs == 8 and self.rt in (0, 1)):
            return "branch"  # op 16, the DMA wait: the recompiler writes a condition that is never true
        if self.op in (20, 21, 22, 23) or (self.op == 1 and self.rt in (2, 3)) or (self.op in (16, 17) and self.rs == 8 and self.rt in (2, 3)):
            return "likely"
        if (self.op == 1 and self.rt in (16, 17, 18, 19)) or (self.op == 18 and self.rs == 8):
            raise Unknown("branch form at 0x%x" % self.address)
        return None

    def target(self):
        if self.op in (2, 3):
            return (self.address + 4 & 0xF0000000) | (self.word & 0x3FFFFFF) << 2
        return self.address + 4 + self.imm * 4


class Function:
    def __init__(self, text):
        head, name = HEAD.search(text), NAME.search(text)
        if not head or not name:
            raise Unknown("no function")
        self.start, self.end, self.name = int(head.group(1), 16), int(head.group(2), 16), name.group(1)
        self.code = {}
        self.flow = {}  # address of a branch / jump -> the lines generated for it
        self.read(text[name.end():])
        self.order = sorted(self.code)
        if not self.order or self.order[0] != self.start:
            raise Unknown("start")

    def read(self, text):
        lines = text.split("\n")
        here, owner, depth = None, None, 0  # the instruction whose lines are read; the branch it is the delay slot of
        for line in lines:
            m = COMMENT.match(line)
            if m:
                address, word = int(m.group(1), 16), int(m.group(2), 16)
                here = self.code.get(address)
                if here is None:
                    here = self.code[address] = Instruction(address, word)
                here.copies += 1
                here.body = []
                depth = 0
                if line.rstrip().endswith("(Delay Slot)"):
                    owner = address - 4
                else:
                    owner = None
                    if here.kind():
                        self.flow[address] = []
                continue
            if LABEL.match(line):
                if owner is not None:
                    here = None
                continue
            if here is None and owner is None:
                continue
            if owner is not None:
                if here is not None:
                    ends = depth + line.count("{") - line.count("}") < 0
                    if not ends and not (depth == 0 and FLOW_END.match(line)):
                        depth += line.count("{") - line.count("}")
                        here.body.append(line.strip())
                        continue
                    here = None
                self.flow[owner].append(line.strip())
            elif here.address in self.flow:
                self.flow[here.address].append(line.strip())
            else:
                here.body.append(line.strip())
        for address in list(self.flow):  # an empty delay slot is not in the generated code
            if address + 4 not in self.code:
                self.code[address + 4] = Instruction(address + 4, 0)
        last = self.code[max(self.code)]
        if last.address not in self.flow and last.body and last.body[-1] == "}":
            last.body.pop()


class Body:
    """One instruction that is no control flow: its C++ on local variables, what it writes, or the C++ as it was on the context."""

    def __init__(self, inst):
        lines = [l for l in inst.body if l and l != "// NOP" and not re.match(r"^ctx->pc = 0x[0-9A-Fa-f]+u;$", l)]
        self.address = inst.address
        self.raw = " ".join(re.sub(r"(?<!:)//.*$", "", l) for l in lines).strip() if not any("#" in l for l in lines) else None
        if self.raw is None:
            raise Unknown("preprocessor line at 0x%x" % inst.address)
        m = ACCESS.match(self.raw)
        if m:
            self.raw = m.group(1)
        # a store with a known address also tells a debug watch, with the context: the checked store does the same
        self.raw = re.sub(r"do \{ \w+ _value = ([^;]*);(?: const uint64_t _lo = [^;]*; const uint64_t _hi = [^;]*;)? ps2TraceGuestWrite\(rdram, (0x[0-9A-Fa-f]+u)(?:/\*[^*]*\*/)?, [^;]*\"(WRITE\d+)\", ctx\); "
                          r"FAST_WRITE\d+\([^;]*, _value\); \} while \(0\);", r"\3(\2, \1);", self.raw)
        if "return;" in self.raw or "goto" in self.raw or "handleSyscall" in self.raw or "ctx->pc" in self.raw:
            raise Unknown("control flow at 0x%x" % inst.address)
        self.memory = bool(re.search(r"\b(READ|WRITE)\d+\(", self.raw))
        # something that is handed the whole context: registers are stored before it and loaded again after it
        bare = REGISTER.sub("", SETTER.sub("", self.raw)).replace("FPU_SET_ACC(ctx,", "")
        self.calls = bool(re.search(r"\bctx\b(?!->)", bare))
        self.vu0 = self.calls and bool(re.fullmatch(r"\{\s*ctx->vu0_tpc = 0x[0-9A-F]+;\s*runtime->executeVU0Microprogram\(rdram, ctx, "
                                                    r"0x[0-9A-F]+\);\s*\}", self.raw))
        self.uses, self.writes, self.wide = set(), set(), set()
        for kind, n in REGISTER.findall(self.raw):
            self.uses.add(("r", int(n)))
            if kind == "GPR_VEC":
                self.wide.add(int(n))
        for kind, n in SETTER.findall(self.raw):
            self.writes.add(("r", int(n)))
            if kind == "VEC":
                self.wide.add(int(n))
        for name, n in MEMBER.findall(self.raw):
            if name in KEPT:
                self.uses.add((name, int(n) if n else None))
            elif name in PC_ONLY:
                raise Unknown("pc at 0x%x" % inst.address)
        for a, an, b, bn in WRITTEN.findall(self.raw):
            name, n = (a, an) if a else (b, bn)
            if name in KEPT:
                self.writes.add((name, int(n) if n else None))
        if "FPU_SET_ACC(ctx," in self.raw:
            self.writes.add(("f_acc", None))
        for text in re.findall(r"&ctx->(\w+(?:\[\d+\])?)", self.raw):  # every address taken is one of the two forms above, or a source
            if not re.search(r"memcpy\(&\w+, &ctx->" + re.escape(text) + r",|memcpy\(&ctx->" + re.escape(text) + r", &\w+,", self.raw):
                raise Unknown("address of a register at 0x%x" % inst.address)
        self.uses |= self.writes
        self.uses.discard(("r", 0))
        self.writes.discard(("r", 0))
        self.wide.discard(0)


def local(key):
    name, n = key
    return {"r": "g"}.get(name, name) + ("%d" % n if n is not None else "")


class Writer:
    def __init__(self, function, verify=False):
        self.f = function
        self.verify = verify
        self.out = []
        f = function
        self.bodies, self.slot_of = {}, {}
        slots = set()
        for a in f.order:
            if f.code[a].kind():
                if a + 4 not in f.code:
                    raise Unknown("no delay slot at 0x%x" % a)
                if f.code[a + 4].kind():
                    raise Unknown("branch in a delay slot at 0x%x" % a)
                slots.add(a + 4)
        for a in f.order:
            if not f.code[a].kind():
                self.bodies[a] = Body(f.code[a])
        self.slots = slots
        self.plan()
        self.choose()
        self.spread()

    # ---- where control goes ---------------------------------------------------------------------------------------------
    def plan(self):
        f = self.f
        self.entries, self.labels, self.tables = set(), set(), {}
        for a in f.order:
            inst, kind = f.code[a], f.code[a].kind()
            if not kind:
                continue
            text = "\n".join(f.flow[a])
            if kind in ("jal", "jalr"):
                self.entries.add(a + 8)
                if a + 8 not in f.code:
                    raise Unknown("call at the end")
            if kind == "jalr" and "switch (jumpTarget)" in text:
                raise Unknown("call through a table")
            if kind == "jr" and inst.rs != 31:
                self.tables[a] = sorted({int(x, 16) for x in re.findall(r"case 0x([0-9A-Fa-f]+)u: goto", text)})
                self.labels |= set(self.tables[a])
            if kind in ("branch", "likely", "j", "jal"):
                t = inst.target()
                if t in f.code:
                    self.labels.add(t)
                    if t <= a and kind != "jal":
                        self.entries.add(t)
        self.entries.discard(f.start)
        for t in self.labels | self.entries:
            if t not in f.code:
                raise Unknown("target 0x%x" % t)
        self.labels |= self.entries

    # ---- which registers live where -------------------------------------------------------------------------------------
    def choose(self):
        used, scalar, vector, self.hi = set(), {}, {}, set()
        for a, b in self.bodies.items():
            if b.calls and not b.vu0:
                continue
            used |= b.uses
            lanes = bool(re.search(r"PS2_P|_mm_(?!castsi128_ps|castps_si128)", b.raw)) or "vu0_vf" in b.raw
            for n in {n for k, n in b.uses if k == "r"}:
                if n in b.wide and lanes:
                    vector[n] = vector.get(n, 0) + 1
                else:
                    scalar[n] = scalar.get(n, 0) + 1
            self.hi |= b.wide
        for a in self.f.order:
            inst, kind = self.f.code[a], self.f.code[a].kind()
            if kind in ("branch", "likely") and inst.op not in (16, 17):
                used |= {("r", n) for n in ([inst.rs, inst.rt] if inst.op != 1 else [inst.rs]) if n}
            if kind in ("branch", "likely") and inst.op == 17:
                used.add(("fcr31", None))
            if kind in ("jr", "jalr"):
                used.add(("r", inst.rs))
            if kind == "jal":
                used.add(("r", 31))
            if kind == "jalr" and inst.rd:
                used.add(("r", inst.rd))
        used.discard(("r", 0))
        self.used = used
        self.whole = {n for n in self.hi if vector.get(n, 0) > scalar.get(n, 0)}  # one 128-bit variable instead of two halves
        self.hi -= self.whole

    def cells(self, keys):
        return sorted(keys, key=lambda k: (k[0], -1 if k[1] is None else k[1]))

    def load(self, keys):
        parts = []
        for k in self.cells(keys):
            name, n = k
            if name == "r":
                if n in self.whole:
                    parts.append("g%d = ctx->r[%d];" % (n, n))
                else:
                    parts.append("FAST_LOAD_LOW(%d);" % n)
                    if n in self.hi:
                        parts.append("FAST_LOAD_HIGH(%d);" % n)
            else:
                parts.append("%s = ctx->%s;" % (local(k), name if n is None else "%s[%d]" % (name, n)))
        return parts

    def store(self, dirty):
        parts = []
        for name, n in self.cells({(("h", k[1]) if k[0] == "high" else k) for k in dirty}):
            if name == "h":
                parts.append("FAST_STORE_HIGH(%d);" % n)
            elif name == "r":
                parts.append("ctx->r[%d] = g%d;" % (n, n) if n in self.whole else "FAST_STORE_LOW(%d);" % n)
            else:
                parts.append("ctx->%s = %s;" % (name if n is None else "%s[%d]" % (name, n), local((name, n))))
        return " ".join(parts)

    # ---- which registers may differ from the context at each place (a forward data flow) -----------------------------------
    def writes(self, b):
        out = set(b.writes)
        for n in b.wide:
            if ("r", n) in b.writes and n in self.hi and re.search(r"SET_GPR_VEC\(ctx,\s*%d," % n, b.raw):
                out.add(("high", n))
        return out

    def after(self, a, dirty):
        """The dirty set after the body at `a`."""
        b = self.bodies[a]
        if b.vu0:
            return frozenset(k for k in dirty if k[0] not in VU0)
        return frozenset() if b.calls else dirty | self.writes(b)

    def spread(self):
        f = self.f
        self.before = {}
        work = [(f.start, frozenset())] + [(e, frozenset()) for e in self.entries]
        while work:
            a, dirty = work.pop()
            known = self.before.get(a)
            if known is not None and dirty <= known:
                continue
            dirty = self.before[a] = dirty | known if known is not None else dirty
            inst, kind = f.code[a], f.code[a].kind()
            if not kind:
                if a + 4 in f.code:
                    work.append((a + 4, self.after(a, dirty)))
                continue
            after = self.after(a + 4, dirty)
            if kind in ("jal", "jalr"):
                if kind == "jal" and inst.target() in f.code:  # the function calls itself: a jump, as in its first version
                    work.append((inst.target(), self.after(a + 4, dirty | {("r", 31)})))
                else:
                    work.append((a + 8, frozenset()))
            elif kind == "jr":
                for t in self.tables.get(a, ()):
                    work.append((t, after))
            else:
                if inst.target() in f.code:
                    work.append((inst.target(), after))
                if kind != "j" and a + 8 in f.code:
                    work.append((a + 8, dirty if kind == "likely" else after))

    # ---- C++ ------------------------------------------------------------------------------------------------------------
    def rewrite(self, text):
        """The instruction's C++ with local variables for the registers."""
        def read(m):
            kind, n = m.group(1), int(m.group(2))
            if n == 0:
                return {"GPR_U32": "0u", "GPR_S32": "0", "GPR_U64": "0ull", "GPR_S64": "int64_t(0)", "GPR_VEC": "_mm_setzero_si128()"}[kind]
            if n in self.whole:
                return {"GPR_U32": "uint32_t(fastLow(g%d))", "GPR_S32": "int32_t(fastLow(g%d))", "GPR_U64": "fastLow(g%d)",
                        "GPR_S64": "int64_t(fastLow(g%d))", "GPR_VEC": "g%d"}[kind] % n
            if kind == "GPR_VEC":
                return "fastPair(g%d, h%d)" % (n, n)
            return {"GPR_U32": "uint32_t(g%d)", "GPR_S32": "int32_t(g%d)", "GPR_U64": "g%d", "GPR_S64": "int64_t(g%d)"}[kind] % n

        out, at = [], 0
        while True:
            m = SETTER.search(text, at)
            if not m:
                out.append(text[at:])
                break
            end = closing(text, m.end())
            kind, n, value = m.group(1), int(m.group(2)), text[m.end():end]
            if SETTER.search(value):
                raise Unknown("nested write")
            out.append(text[at:m.start()])
            if n == 0:
                out.append("(void)0")
            else:
                cast = {"U32": "uint64_t(int64_t(int32_t(%s)))", "S32": "uint64_t(int64_t(int32_t(%s)))", "ZE32": "uint64_t(uint32_t(%s))",
                        "U64": "uint64_t(%s)", "S64": "uint64_t(%s)", "VEC": "%s"}[kind] % value
                if kind == "VEC":
                    out.append("g%d = (%s)" % (n, value) if n in self.whole else "fastSplit(g%d, h%d, %s)" % (n, n, value))
                else:
                    out.append("g%d = fastSetLow(g%d, %s)" % (n, n, cast) if n in self.whole else "g%d = %s" % (n, cast))
            at = end + 1
        text = REGISTER.sub(read, "".join(out))
        text = re.sub(r"FPU_SET_ACC\(ctx, (.*)\);", r"f_acc = \1;", text)
        return MEMBER.sub(lambda m: local((m.group(1), int(m.group(2)) if m.group(2) else None)) if m.group(1) in KEPT else m.group(0), text)

    def emit(self, text):
        self.out.append("    " + text)

    def body(self, a, dirty):
        """Emits the body at `a`; `dirty` is what differs from the context before it."""
        b = self.bodies[a]
        if not b.raw:
            return
        if b.vu0:
            address = re.search(r"tpc = (0x[0-9A-F]+);", b.raw).group(1)
            keep = {k for k in self.used if k[0] in VU0}
            self.emit("%s ctx->pc = 0x%xu; ctx->vu0_tpc = %s; FAST_VU0(%s); %s" % (
                self.store({k for k in dirty if k[0] in VU0}), a, address, address, " ".join(self.load(keep))))
        elif b.calls:
            self.emit("{ %s ctx->pc = 0x%xu; %s } %s" % (self.store(dirty), a, b.raw, " ".join(self.load(self.used))))
        elif b.memory:
            self.emit("{ constexpr uint32_t ps2AccessPc = 0x%xu; %s }" % (a, self.rewrite(b.raw)))
        else:
            text = self.rewrite(b.raw)
            self.emit(text if text.startswith("{") or text.count(";") == 1 and not re.match(r"\w[\w:]* \w+ =", text) else "{ %s }" % text)

    def leave(self, dirty, pc):
        return "%s ctx->pc = %s; return;" % (self.store(dirty), pc)

    def go(self, source, target, dirty, call=False):
        """The C++ that goes from `source` to `target` (inside or outside the function)."""
        if target not in self.f.code:
            return self.leave(dirty, "0x%Xu" % target)
        stop = ""
        if target <= source and not call:
            stop = "if (runtime->eeCheckpointDue()) [[unlikely]] { %s } " % self.leave(dirty, "0x%Xu" % target)
        return stop + "goto label_%x;" % target

    def condition(self, a):
        for line in self.f.flow[a]:
            m = re.match(r"const bool branch_taken_0x%x = \((.*)\);$" % a, line)
            if m:
                return self.rewrite(m.group(1))
        raise Unknown("condition at 0x%x" % a)

    def dispatch(self, a, dirty, target):
        """A call or a jump out of the function through the runtime, as the recompiler wrote it."""
        line = next((l for l in self.f.flow[a] if l.startswith("if (!runtime->dispatchGuestBranch(")), None)
        if not line:
            raise Unknown("call at 0x%x" % a)
        self.emit("%s ctx->pc = %s;" % (self.store(dirty), target))
        self.emit(line + " return; }")

    def control(self, a):
        f, inst, dirty = self.f, self.f.code[a], self.before[a]
        kind = inst.kind()
        after = self.after(a + 4, dirty)
        if kind in ("branch", "likely"):
            always = inst.op in (4, 20) and inst.rs == 0 and inst.rt == 0
            self.emit("{ const bool taken = %s;" % ("true" if always else self.condition(a)))
            if kind == "likely":
                self.emit("if (taken) {")
                self.body(a + 4, dirty)
                self.emit(self.go(a, inst.target(), after) + " } }")
            else:
                self.body(a + 4, dirty)
                self.emit("if (taken) { " + self.go(a, inst.target(), after) + " } }")
        elif kind == "j":
            self.body(a + 4, dirty)
            if inst.target() in f.code:
                self.emit(self.go(a, inst.target(), after))
            else:
                direct = next((l for l in f.flow[a] if re.match(r"fn_\w+\(rdram, ctx, runtime\); return;$", l)), None)
                if direct:
                    self.emit("%s ctx->pc = 0x%Xu; %s" % (self.store(after), inst.target(), direct))
                    self.direct.add(re.match(r"fn_\w+", direct).group(0))
                else:
                    self.dispatch(a, after, "0x%Xu" % inst.target())
                    self.emit("return;")
        elif kind == "jal":
            self.emit("g31 = 0x%Xu;" % (a + 8) if 31 not in self.whole else "g31 = fastSetLow(g31, 0x%Xu);" % (a + 8))
            dirty = dirty | {("r", 31)}
            self.body(a + 4, dirty)
            after = self.after(a + 4, dirty)
            if inst.target() in f.code:
                self.emit(self.go(a, inst.target(), after, call=True))
            elif any("ps2_stubs::" in l or "ps2_syscalls::" in l for l in f.flow[a]):
                raise Unknown("runtime call at 0x%x" % a)
            else:
                self.dispatch(a, after, "0x%Xu" % inst.target())
                self.emit(" ".join(self.load(self.used)) + " FAST_LIMITS();")
        else:
            jump = "fastLow(g%d)" % inst.rs if inst.rs in self.whole else "g%d" % inst.rs
            self.emit("{ const uint32_t jumpTarget = uint32_t(%s);" % jump)
            if kind == "jalr" and inst.rd:
                if inst.rd in self.whole:
                    raise Unknown("link register")
                self.emit("g%d = 0x%Xu;" % (inst.rd, a + 8))
                dirty = dirty | {("r", inst.rd)}
            self.body(a + 4, dirty)
            after = self.after(a + 4, dirty)
            if kind == "jr" and inst.rs == 31:
                self.emit(self.leave(after, "jumpTarget") + " }")
            else:
                if self.tables.get(a):
                    self.emit("switch (jumpTarget) { %s default: break; }" % " ".join(
                        "case 0x%Xu: goto label_%x;" % (t, t) for t in self.tables[a]))
                self.dispatch(a, after, "jumpTarget")
                if kind == "jr":
                    self.emit("return; }")
                else:
                    self.emit(" ".join(self.load(self.used)) + " FAST_LIMITS(); }")

    def text(self, name):
        f = self.f
        self.out, self.direct = [], set()
        i = 0
        order = f.order
        while i < len(order):
            a = order[i]
            if a in self.slots and f.code[a - 4].kind() if a - 4 in f.code else False:
                # a delay slot that is also jumped to: its own copy, off the way of the code before it
                if a in self.labels and a in self.before:
                    self.out.append("label_%x:" % a)
                    self.body(a, self.before[a])
                    if a + 4 in f.code:
                        self.labels.add(a + 4)
                i += 1
                continue
            if a in self.before:
                if a in self.labels:
                    self.out.append("label_%x:" % a)
                if f.code[a].kind():
                    skip = a + 4 in self.labels and a + 4 in self.before
                    self.control(a)
                    if skip and f.code[a].kind() not in ("j", "jr"):
                        if a + 8 not in f.code:
                            raise Unknown("branch at the end")
                        self.labels.add(a + 8)
                        self.emit("goto label_%x;" % (a + 8))
                else:
                    self.body(a, self.before[a])
                    if a + 4 not in f.code:
                        self.emit(self.leave(self.after(a, self.before[a]), "0x%Xu" % (a + 4)))
                last = f.code[a].kind()
                if last in ("branch", "likely") and a + 8 not in f.code:
                    self.emit(self.leave(self.after(a + 4, self.before[a]) if last == "branch" else self.before[a], "0x%Xu" % (a + 8)))
            i += 1
        code = self.out
        # a label the two passes above added late (after a delay slot's own copy)
        have = {l[:-1] for l in code if l.startswith("label_")}
        want = set(re.findall(r"goto (label_[0-9a-f]+);", "\n".join(code)))
        if want - have:
            raise Unknown("labels %s" % sorted(want - have)[:3])
        entries = sorted(e for e in self.entries if "label_%x" % e in have)
        head = ["// 0x%x - 0x%x" % (f.start, f.end),
                "PS2_GUEST_CC void %s(uint8_t *rdram, R5900Context *__restrict ctx, PS2Runtime *runtime)" % name, "{",
                "    FAST_ENTRY();"]
        types = {}
        for k in self.cells(self.used):
            if k[0] == "r" and k[1] in self.whole:
                types.setdefault("__m128i", []).append("g%d" % k[1])
            elif k[0] == "r":
                types.setdefault("uint64_t", []).append("g%d" % k[1])
                if k[1] in self.hi:
                    types["uint64_t"].append("h%d" % k[1])
            else:
                types.setdefault(KEPT[k[0]], []).append(local(k))
        for t in sorted(types):
            head.append("    %s %s;" % (t, ", ".join(types[t])))
        if entries:
            head.append("    switch (ctx->pc) { case 0x%Xu: %s break; default: FAST_ELSEWHERE(%s); return; }" % (
                f.start, " ".join("case 0x%Xu:" % e for e in entries), f.name))
        else:
            head.append("    if (ctx->pc != 0x%Xu) [[unlikely]] { FAST_ELSEWHERE(%s); return; }" % (f.start, f.name))
        loads = self.load(self.used)
        for at in range(0, len(loads), 8):
            head.append("    " + " ".join(loads[at:at + 8]))
        if entries:
            head.append("    switch (ctx->pc) { %s default: break; }" % " ".join("case 0x%Xu: goto label_%x;" % (e, e) for e in entries))
        return "\n".join(head + code + ["}", ""])


def verify_original(text, f):
    """The function's first version again, its memory accesses and calls going through the recorder (runtime/ps2_fast_functions.h)."""
    body = text[NAME.search(text).start():]
    body = body.replace(f.name + "(", "original_%08X(" % f.start, 1).replace("PS2_GUEST_CC void", "PS2_GUEST_CC static void", 1)
    body = re.sub(r"#ifdef PS2_FUNCTION_LOG_TRACKER\n.*?#endif\n", "", body, count=1, flags=re.S)
    body = re.sub(r"(\) \{\n)", r"\1    FAST_ENTRY();\n", body, count=1)
    return through_recorder(body)


def through_recorder(code):
    """Calls of the runtime and direct jumps to other functions go to the recorder's stand-in (`checked`, FAST_ENTRY)."""
    code = re.sub(r"(?<!\w)(fn_[0-9A-F]{8}_0x[0-9a-f]+)\(rdram, ctx, runtime\)", r"checked.jump(&\1, rdram, ctx)", code)
    return code.replace("runtime->", "checked.")


def read_list(path):
    with open(path, encoding="utf-8") as fh:
        return [int(m.group(1), 16) for m in (re.match(r"\s*(0x[0-9A-Fa-f]+)", line) for line in fh) if m]


def source_file(ee, address):
    path = os.path.join(ee, "fn_%08X_0x%x.cpp" % (address, address))
    return path if os.path.isfile(path) else None


HEADER = ("// Made by tools/fast_functions.py from the recompiled code next to it. Do not edit, do not commit.\n"
          "#include \"runtime/ps2_fast_functions.h\"\n#include \"ps2_recompiled_functions.h\"\n")


def write_part(path, text):
    try:
        with open(path, encoding="utf-8") as fh:
            if fh.read() == text:
                return False
    except OSError:
        pass
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)
    return True


def make_parts(root, verify=False, functions=None, say=print):
    """Writes <root>/fast/*.cpp. Returns (made, left alone)."""
    ee, out = os.path.join(root, "ee"), os.path.join(root, "fast")
    os.makedirs(out, exist_ok=True)
    made, left, parts, checks, ends = [], [], [[]], [[]], {}
    size, check_size = 0, 0
    for address in functions if functions is not None else read_list(LIST):
        path = source_file(ee, address)
        if not path:
            left.append((address, "no generated file"))
            continue
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
        try:
            f = Function(text)
            code = Writer(f).text("fast_%08X" % address)
        except Unknown as e:
            left.append((address, str(e)))
            continue
        lines = code.count("\n")
        if size and size + lines > PART_LINES:
            parts.append([])
            size = 0
        parts[-1].append(code)
        size += lines
        if verify:
            pair = code.replace("void fast_%08X(" % address, "static void checked_%08X(" % address)
            pair = through_recorder(pair.replace("FAST_ELSEWHERE(%s)" % f.name, "FAST_ELSEWHERE(original_%08X)" % address))
            pair = (verify_original(text, f) + "\n" + pair + "\nPS2_GUEST_CC void both_%08X(uint8_t *rdram, R5900Context *__restrict ctx, PS2Runtime "
                    "*runtime)\n{\n    ps2fastverify::check(0x%08Xu, &original_%08X, &checked_%08X, rdram, ctx, runtime);\n}\n" % ((address,) * 4))
            lines = pair.count("\n")
            if check_size and check_size + lines > 2 * PART_LINES:
                checks.append([])
                check_size = 0
            checks[-1].append(pair)
            check_size += lines
        made.append(address)
        ends[address] = f.end
    files = {}
    for i, part in enumerate(parts):
        files["fast_part%02d.cpp" % i] = HEADER + "\n" + "\n".join(part)
    if verify:
        for i, part in enumerate(checks):
            files["fast_check%02d.cpp" % i] = "#define FAST_VERIFY 1\n" + HEADER + "\n" + "\n".join(part)
    table = [HEADER]
    for a in made:
        table.append("PS2_GUEST_CC void fast_%08X(uint8_t *, R5900Context *__restrict, PS2Runtime *);" % a)
        if verify:
            table.append("PS2_GUEST_CC void both_%08X(uint8_t *, R5900Context *__restrict, PS2Runtime *);" % a)
    table.append("static const Ps2FastFunction kFastFunctions[] = {")
    for a in made:
        table.append("    {0x%08Xu, 0x%08Xu, &fast_%08X, %s}," % (a, ends[a], a, "&both_%08X" % a if verify else "nullptr"))
    table += ["    {0u, 0u, nullptr, nullptr},", "};",
              "static const bool registered = ps2RegisterFastFunctions != nullptr && ps2RegisterFastFunctions(kFastFunctions);", ""]
    files["fast_table.cpp"] = "\n".join(table)
    changed = sum(write_part(os.path.join(out, name), text) for name, text in sorted(files.items()))
    for name in os.listdir(out):
        if name.startswith("fast_") and name.endswith(".cpp") and name not in files:
            os.remove(os.path.join(out, name))
            changed += 1
    if say:
        say("[fast] %d functions in %d files, %d files changed%s" % (
            len(made), len(files), changed, "; left alone: " + ", ".join("0x%08X (%s)" % x for x in left) if left else ""))
    return made, left


def make_fast(root, say=print):
    """Before a build: the second versions that belong to the generated code in `root` (none without generated code)."""
    if os.path.isfile(os.path.join(root, "ee", "register_functions.cpp")) and os.path.isfile(LIST):
        make_parts(root, verify=os.environ.get("SA_FAST_VERIFY_BUILD") == "1", say=say)
    import vu1_fast
    vu1_fast.make_programs(root, say)  # and of the VU1 programs the game runs itself


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("generated")
    ap.add_argument("--verify", action="store_true")
    ap.add_argument("--show")
    ap.add_argument("--all", action="store_true", help="try every generated function and print what is not understood (writes nothing)")
    a = ap.parse_args()
    ee = os.path.join(a.generated, "ee")
    if a.show:
        with open(source_file(ee, int(a.show, 16)), encoding="utf-8") as fh:
            f = Function(fh.read())
        print(Writer(f).text("fast_%08X" % f.start))
        return
    if a.all:
        good, bad = 0, {}
        for name in sorted(os.listdir(ee)):
            m = re.match(r"fn_([0-9A-F]{8})_0x[0-9a-f]+\.cpp$", name)
            if not m:
                continue
            try:
                with open(os.path.join(ee, name), encoding="utf-8") as fh:
                    Writer(Function(fh.read())).text("x")
                good += 1
            except Unknown as e:
                bad.setdefault(re.sub(r"0x[0-9a-f]+", "#", str(e)), []).append(m.group(1))
        print("%d understood" % good)
        for why, names in sorted(bad.items(), key=lambda x: -len(x[1])):
            print("%5d %s  %s" % (len(names), why, " ".join(names[:6])))
        return
    make_parts(a.generated, a.verify)


if __name__ == "__main__":
    main()
