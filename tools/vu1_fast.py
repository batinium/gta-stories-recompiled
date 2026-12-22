#!/usr/bin/env python3
"""Second versions of the untimed VU1 programs (docs/PERFORMANCE.md "Untimed VU1 programs", runtime/ps2_vu1_fast.h).

tools/vu1_recomp.py writes an untimed program as one block per instruction pair, every pair enterable: each one loads its
registers from memory, clamps them, stores the result and counts a cycle. This reads the program words back out of the generated
vu1_compiled.cpp and writes the same instructions again for the whole program:
  - the registers are local variables; a way in exists only at the program's start, after an E bit, at return addresses and loops
  - the Q / clip / MAC latencies are worked out here for everything inside a block; only what crosses a block is checked at run time
  - no clamp of a value that is a clamped result already (followed over the whole program, per lane)
  - the RNEXTs between two reads of R are one step; MAC flags are computed only where a reader can see them
The results are the same bit for bit (SA_UNTIMED_FAST=verify compares them batch by batch). Where a version has no way in, or meets
an instruction it does not know, the untimed one goes on from there.

    python3 tools/vu1_fast.py <generated folder>     (generated-sa; its vu1/ is read) -> <generated folder>/fast/vu1_fast_*.cpp

A pack built on the phone has only these, not the untimed ones (tools/vu1_lean.py). tools/fast_functions.py runs it, so build.py, android.py and ios.py do before every configure. SA_UNTIMED_FAST=0: not used.
"""
import copy
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vu1_recomp as vr  # noqa: E402  (the instruction decoder)

PART_LINES = 12000
DIV_LATENCY, RSQRT_LATENCY, FLAG_LATENCY = 7, 13, 4  # the untimed model's (ps2_vu1_untimed.h)
EXTRA_ENTRIES = {"sa_water": (0x0110,)}              # ways in the game's own code uses (src/game/sa_hle_water.cpp)
HEADER = "// Made by tools/vu1_fast.py from the VU1 code in ../vu1. Do not edit, do not commit.\n#include \"runtime/ps2_vu1_fast.h\"\n\n" \
         "#if defined(_MSC_VER)\n#pragma float_control(precise, on, push) // the VU maths must not be reordered or fused\n#endif\n\n" \
         "namespace vu1fastgen\n{\nusing vu1v::V;\n"
FOOTER = "}\n\n#if defined(_MSC_VER)\n#pragma float_control(pop)\n#endif\n"


class Leave(Exception):
    """An instruction this does not write: the untimed version goes on at that pair."""


class State:
    """What is known at one place of a block."""

    def __init__(self, clean):
        self.clean = list(clean)     # per VF register (and ACC at 32): mask of the lanes known to be clamped
        self.dt = 0                  # cycles since `t` was last moved
        self.epoch = 0               # changes where `t` moves by an amount only known at run time
        self.q = "dyn"               # "dyn" (in the variables), None (nothing in flight) or (dt, epoch, suffix, latency)
        self.q_clean = False
        self.flags = []              # results in flight: (kind, dt, epoch, suffix, expression)
        self.early = True            # an earlier block's flag results may still be in vu.fq
        self.r_steps = 0             # RNEXTs not carried out yet
        self.bk = "dyn"              # the branch's old VI: "dyn", None or (register, variable)
        self.pairs = 0


class Writer:
    def __init__(self, name, vu0, code):
        self.name = name
        self.prog = vr.Program(0, vu0, code)
        self.vu0 = vu0
        self.window = vr.untimed_mac_window(self.prog, wide=name != "sa_water")
        self.labels = {a for a in self.prog.pairs if self.prog.compiled(a)}
        self.used_vf, self.used_vi = set(), set()
        self.out = []
        self.leave_count = 0

    # ---- registers
    def vf(self, r):
        if r == 0:
            return "k0"
        self.used_vf.add(r)
        return "f%d" % r

    def vi(self, r):
        if r == 0:
            return "0"
        self.used_vi.add(r)
        return "i%d" % r

    def operand(self, st, r, lanes):
        """The whole register, clamped in the lanes that count."""
        return self.vf(r) if (st.clean[r] & lanes) == lanes else "Vu1Fast::clean(%s)" % self.vf(r)

    def operand_lane(self, st, r, lane):
        text = "Vu1Fast::lane<%d>(%s)" % (lane, self.vf(r))
        return text if st.clean[r] & (1 << lane) else "Vu1Fast::clean(%s)" % text

    def put(self, st, r, mask, value, clean):
        """Register r (32 = ACC) gets the lanes of `mask`."""
        if r == 0 or not mask:
            return []
        name = "acc" if r == 32 else self.vf(r)
        st.clean[r] = (st.clean[r] & ~mask) | (mask if clean is True else clean & mask)
        return ["%s = %s;" % (name, value if mask == 0xF else "Vu1Fast::blend<0x%xu>(%s, %s)" % (mask, name, value))]

    # ---- time
    def now(self, st, more=0):
        return "t + %d" % (st.dt + more) if st.dt + more else "t"

    def rebase(self, st):
        """t itself becomes the current cycle."""
        if not st.dt:
            return []
        d, st.dt = st.dt, 0
        if isinstance(st.q, tuple):
            st.q = (st.q[0] - d,) + st.q[1:]
        st.flags = [(k, at - d, e, s, x) for k, at, e, s, x in st.flags]
        return ["t += %d;" % d]

    def commit_q(self, st):
        if st.q is None:
            return []
        if st.q == "dyn":
            st.q_clean = False
            return ["if (qPend && qReady <= %s) { q = qVal; qPend = false; }" % self.now(st)]
        at, epoch, s, latency = st.q
        if st.dt >= at + latency:
            st.q, st.q_clean = None, True
            return ["q = qv%s;" % s]
        if st.epoch == epoch:
            return []
        out = self.q_to_variables(st)
        return out + self.commit_q(st)

    def q_to_variables(self, st):
        """A division in flight goes into the variables the next block looks at."""
        if not isinstance(st.q, tuple):
            return []
        s = st.q[2]
        st.q = "dyn"
        return ["qPend = true; qReady = qr%s; qVal = qv%s;" % (s, s)]

    def wait_q(self, st):
        if st.q is None:
            return []
        if st.q == "dyn":
            out = ["if (qPend) { if (qReady > %s) t = qReady - %d; q = qVal; qPend = false; }" % (self.now(st), st.dt)]
            st.q, st.q_clean, st.epoch = None, False, st.epoch + 1
            return out
        at, epoch, s, latency = st.q
        out = []
        if st.dt < at + latency:
            if st.epoch == epoch:
                st.dt = at + latency
            else:
                out = ["if (qr%s > %s) t = qr%s - %d;" % (s, self.now(st), s, st.dt)]
                st.epoch += 1
        st.q, st.q_clean = None, True
        return out + ["q = qv%s;" % s]

    def land_flags(self, st):
        """The clip / MAC registers as a reader sees them now."""
        out = []
        if st.early:
            out.append("Vu1Fast::landFlags(vu, %s, clip, mac);" % self.now(st))
        keep, last = [], {}
        for f in st.flags:
            kind, at, epoch, s, expr = f
            if st.dt >= at + FLAG_LATENCY and not keep:
                last[kind] = expr
                st.early = False
            else:
                keep.append(f)
        out += ["%s = %s;" % (k, x) for k, x in last.items()]
        for kind, at, epoch, s, expr in keep:
            if st.epoch != epoch or st.dt >= at + FLAG_LATENCY:
                out.append("if (fr%s <= %s) %s = %s;" % (s, self.now(st), kind, expr))
        st.flags = keep
        return out

    def step_r(self, st):
        n, st.r_steps = st.r_steps, 0
        return ["r = Vu1Fast::advance<%du>(r);" % n] if n else []

    # ---- one instruction
    def upper(self, st, p, s):
        u = p.upper
        op, dest, fs, ft, fd = u & 0x3F, vr.DEST(u), vr.FS(u), vr.FT(u), vr.FD(u)
        mask = vr.components(dest)
        kind, acc, source, bc = None, False, None, 0
        if op < 0x3C:
            if op <= 0x1B:
                kind, source, bc = ["add", "sub", "madd", "msub", "max", "mini", "mul"][op >> 2], "bc", op & 3
            elif op in vr.FAST_UPPER:
                kind, source = vr.FAST_UPPER[op]
        else:
            sp = vr.upper_special(u)
            if sp in (0x2F, 0x30):
                return []
            if 0x14 <= sp <= 0x17:
                scale = ["1.0f", "16.0f", "4096.0f", "32768.0f"][sp & 3]
                return self.put(st, ft, mask, "Vu1Fast::toInt(%s, %s)" % (self.operand(st, fs, mask), scale), 0)
            if 0x10 <= sp <= 0x13:
                div = ["", ", 16.0f", ", 4096.0f", ", 32768.0f"][sp & 3]
                return self.put(st, ft, mask, "vu1v::intToFloat(%s%s)" % (self.vf(fs), div), True)
            if sp == 0x1D:
                return self.put(st, ft, mask, "vu1v::abs(%s)" % self.operand(st, fs, mask), True)
            if sp == 0x1F:
                out = ["wclip = ((wclip << 6) | Vu1Fast::clipFlags(%s, Vu1Fast::lane<3>(%s))) & 0xFFFFFFu;" % (self.vf(fs), self.vf(ft)),
                       "const uint32_t cl%s = wclip; (void)cl%s;" % (s, s)]
                return out + self.flag_result(st, "clip", s, "cl" + s)
            if sp <= 0x0F:
                kind, source, bc, acc = ["add", "sub", "madd", "msub"][sp >> 2], "bc", sp & 3, True
            elif 0x18 <= sp <= 0x1B:
                kind, source, bc, acc = "mul", "bc", sp & 3, True
            elif sp in vr.FAST_UPPER_ACC:
                (kind, source), acc = vr.FAST_UPPER_ACC[sp], True
        window = p.address in self.window
        target = 32 if acc else fd
        if kind is None:
            special = op >= 0x3C and vr.upper_special(u) == 0x2E
            if not (op == 0x2E or special) or mask & 8:
                raise Leave(vr.upper_name(u))
            out = ["const V a%s = vu1v::yzx(%s);" % (s, self.operand(st, fs, 7)), "const V b%s = vu1v::zxy(%s);" % (s, self.operand(st, ft, 7))]
            if special:
                out += self.put(st, 32, mask, "Vu1Fast::clean(vu1v::mul(a%s, b%s))" % (s, s), True)
                mac = "vu1v::macFlags<0x%xu, vu1v::MacMul>(a%s, b%s, a%s)" % (mask, s, s, s)
            else:
                out.append("const V c%s = %s;" % (s, "acc" if st.clean[32] & mask == mask else "Vu1Fast::clean(acc)"))
                out += self.put(st, fd, mask, "Vu1Fast::clean(vu1v::sub(c%s, vu1v::mul(a%s, b%s)))" % (s, s, s), True)
                mac = "vu1v::macFlags<0x%xu, vu1v::MacMsub>(a%s, b%s, c%s)" % (mask, s, s, s)
            return out + (self.flag_result(st, "mac", s, "(%s & 0xFFFFu)" % mac) if window else [])
        if not mask:
            return []
        if kind in ("max", "mini"):
            b = {"bc": "Vu1Fast::lane<%d>(%s)" % (bc, self.vf(ft) if source == "bc" else ""), "i": "vu1v::splat(i)", "q": "vu1v::splat(q)"}.get(source) \
                or self.vf(ft)
            both = st.clean[fs] & ((0xF if st.clean[ft] & (1 << bc) else 0) if source == "bc" else 0xF if source == "i" and self.i_clean else
                                   st.clean[ft] if source == "lane" else 0)
            return self.put(st, target, mask, "vu1v::%sBits(%s, %s)" % ("max" if kind == "max" else "min", self.vf(fs), b), both)
        out = ["const V a%s = %s;" % (s, self.operand(st, fs, mask))]
        if source == "bc":
            b = self.operand_lane(st, ft, bc)
        elif source == "q":
            b = "vu1v::splat(q)" if st.q_clean else "vu1v::splat(vu1fast::operand(q))"
        elif source == "i":
            b = "vu1v::splat(i)" if self.i_clean else "vu1v::splat(vu1fast::operand(i))"
        else:
            b = self.operand(st, ft, mask)
        out.append("const V b%s = %s;" % (s, b))
        if kind in ("madd", "msub"):
            out.append("const V c%s = %s;" % (s, "acc" if st.clean[32] & mask == mask else "Vu1Fast::clean(acc)"))
            result = "vu1v::%s(c%s, vu1v::mul(a%s, b%s))" % ("add" if kind == "madd" else "sub", s, s, s)
        else:
            result = "vu1v::%s(a%s, b%s)" % (kind, s, s)
        out += self.put(st, target, mask, "Vu1Fast::clean(%s)" % result, True)
        if window:
            name = {"add": "MacAdd", "sub": "MacSub", "mul": "MacMul", "madd": "MacMadd", "msub": "MacMsub"}[kind]
            out += self.flag_result(st, "mac", s, "(vu1v::macFlags<0x%xu, vu1v::%s>(a%s, b%s, %s%s) & 0xFFFFu)" % (
                mask, name, s, s, "c" if kind in ("madd", "msub") else "a", s))
        return out

    def flag_result(self, st, kind, s, expr):
        name = s + kind[0]
        out = ["const int64_t fr%s = %s; (void)fr%s;" % (name, self.now(st, FLAG_LATENCY), name)]
        st.flags.append((kind, st.dt, st.epoch, name, expr))
        return out

    def address(self, reg, imm):
        return "data + ((static_cast<uint32_t>(%s + (%d)) * 16u) & 0x3FFFu)" % (self.vi(reg), imm)

    def address_indirect(self, reg):
        return "data + ((static_cast<uint32_t>(static_cast<uint16_t>(%s)) * 16u) & 0x3FFFu)" % self.vi(reg)

    def branch_vi(self, st, reg):
        if reg == 0:
            return "0"
        if st.bk == "dyn":
            return "(bkReg == %d ? bkValue : %s)" % (reg, self.vi(reg))
        return st.bk[1] if st.bk and st.bk[0] == reg else self.vi(reg)

    def lower(self, st, p, s):
        """(lines, branch)"""
        i = p.lower
        if i in (0, 0x8000033C):
            return [], None
        op = (i >> 25) & 0x7F
        vft, vfs, vit, vis, vid = vr.FT(i), vr.FS(i), vr.VIT(i), vr.VIS(i), vr.VID(i)
        dest, imm = vr.DEST(i), vr.IMM11(i)
        mask = vr.components(dest)
        lane = next((c for c in range(4) if mask & (1 << c)), 3)
        target = (p.address + 8 + imm * 8) & 0x3FFF

        def set_vi(reg, text):
            return ["%s = %s;" % (self.vi(reg), text)] if reg else []
        if op == 0x00:
            return self.put(st, vft, mask, "vu1v::loadBytes(%s)" % self.address(vis, imm), 0), None
        if op == 0x01:
            return (["Vu1Fast::storeTo<0x%xu>(%s, %s);" % (mask, self.address(vit, imm), self.vf(vfs))] if mask else []), None
        if op == 0x04:
            return set_vi(vit, "Vu1Fast::loadInt(%s + %d)" % (self.address(vis, imm), lane * 4)), None
        if op == 0x05:
            return (["Vu1Fast::storeInt<0x%xu>(%s, %s);" % (mask, self.address(vis, imm), self.vi(vit))] if mask else []), None
        if op in (0x08, 0x09):
            imm15 = (i & 0x7FF) | ((i >> 10) & 0x7800)
            return set_vi(vit, "static_cast<int16_t>(%s %s %d)" % (self.vi(vis), "+" if op == 0x08 else "-", imm15)), None
        value = i & 0xFFFFFF
        if op == 0x10:
            return set_vi(1, "(clip & 0xFFFFFFu) == 0x%xu ? 1 : 0" % value), None
        if op == 0x11:
            return ["wclip = 0x%xu;" % value] + self.flag_result(st, "clip", s, "0x%xu" % value), None
        if op == 0x12:
            return set_vi(1, "(clip & 0x%xu) != 0u ? 1 : 0" % value), None
        if op == 0x13:
            return set_vi(1, "(clip | 0x%xu) == 0xFFFFFFu ? 1 : 0" % value), None
        if op == 0x1C:
            return set_vi(vit, "static_cast<int32_t>(clip & 0x0FFFu)"), None
        if op in (0x18, 0x1A, 0x1B):
            v = "static_cast<uint32_t>(static_cast<uint16_t>(%s))" % self.vi(vis)
            return set_vi(vit, "(mac & 0xFFFFu) == %s ? 1 : 0" % v if op == 0x18 else "static_cast<int32_t>(mac %s %s)" % ("&" if op == 0x1A else "|", v)), None
        if op in (0x20, 0x21):
            return set_vi(vit, str((p.address + 16) // 8)) if op == 0x21 else [], ("always", target)
        if op in (0x24, 0x25):
            out = ["jump = (static_cast<uint32_t>(static_cast<uint16_t>(%s)) * 8u) & 0x3FFFu;" % self.vi(vis)]
            return out + (set_vi(vit, str((p.address + 16) // 8)) if op == 0x25 else []), ("jump",)
        if op in (0x28, 0x29):
            return ["const bool taken%s = static_cast<int16_t>(%s) %s static_cast<int16_t>(%s);" % (
                s, self.branch_vi(st, vis), "==" if op == 0x28 else "!=", self.branch_vi(st, vit))], ("if", target, "taken" + s)
        if op in (0x2C, 0x2D, 0x2E, 0x2F):
            sym = {0x2C: "<", 0x2D: ">", 0x2E: "<=", 0x2F: ">="}[op]
            return ["const bool taken%s = static_cast<int16_t>(%s) %s 0;" % (s, self.branch_vi(st, vis), sym)], ("if", target, "taken" + s)
        if op != 0x40:
            raise Leave(vr.lower_name(i))
        direct = i & 0x3F
        if direct == 0x32:
            imm5 = (i >> 6) & 0x1F
            return set_vi(vit, "static_cast<int16_t>(%s + (%d))" % (self.vi(vis), imm5 - 32 if imm5 & 0x10 else imm5)), None
        if direct in (0x30, 0x31):
            return set_vi(vid, "static_cast<int16_t>(%s %s %s)" % (self.vi(vis), "+" if direct == 0x30 else "-", self.vi(vit))), None
        if direct in (0x34, 0x35):
            return set_vi(vid, "%s %s %s" % (self.vi(vis), "&" if direct == 0x34 else "|", self.vi(vit))), None
        if direct < 0x3C:
            raise Leave(vr.lower_name(i))
        sp = vr.lower_special(i)
        fsf, ftf = (i >> 21) & 3, (i >> 23) & 3
        if sp == 0x30:
            return self.put(st, vft, mask, self.vf(vfs), st.clean[vfs]), None
        if sp == 0x31:
            c = st.clean[vfs]
            return self.put(st, vft, mask, "vu1v::rotate(%s)" % self.vf(vfs), (c >> 1) | ((c & 1) << 3)), None
        if sp in (0x34, 0x36):
            out = set_vi(vis, "static_cast<int16_t>(%s - 1)" % self.vi(vis)) if sp == 0x36 else []
            out += self.put(st, vft, mask, "vu1v::loadBytes(%s)" % self.address_indirect(vis), 0)
            return out + (set_vi(vis, "static_cast<int16_t>(%s + 1)" % self.vi(vis)) if sp == 0x34 else []), None
        if sp in (0x35, 0x37):
            out = set_vi(vit, "static_cast<int16_t>(%s - 1)" % self.vi(vit)) if sp == 0x37 else []
            if mask:
                out.append("Vu1Fast::storeTo<0x%xu>(%s, %s);" % (mask, self.address_indirect(vit), self.vf(vfs)))
            return out + (set_vi(vit, "static_cast<int16_t>(%s + 1)" % self.vi(vit)) if sp == 0x35 else []), None
        if sp in (0x38, 0x39, 0x3A):
            num, den = "Vu1Fast::scalar<%d>(%s)" % (fsf, self.vf(vfs)), "Vu1Fast::scalar<%d>(%s)" % (ftf, self.vf(vft))
            text = {0x38: "div(%s, %s)" % (num, den), 0x39: "sqrt(%s)" % den, 0x3A: "rsqrt(%s, %s)" % (num, den)}[sp]
            latency = RSQRT_LATENCY if sp == 0x3A else DIV_LATENCY
            assert st.q is None
            st.q = (st.dt, st.epoch, s, latency)
            return ["const float qv%s = Vu1Fast::%s;" % (s, text), "const int64_t qr%s = %s; (void)qr%s;" % (s, self.now(st, latency), s)], None
        if sp in (0x3B, 0x7B):
            return [], None  # WAITQ / WAITP: the wait itself is the pair's stall
        if sp == 0x3C:
            return set_vi(vit, "Vu1Fast::laneInt<%d>(%s)" % (fsf, self.vf(vfs))), None
        if sp == 0x3D:
            return self.put(st, vft, mask, "vu1v::splatBits(static_cast<int32_t>(static_cast<int16_t>(%s)))" % self.vi(vis), 0), None
        if sp == 0x3E:
            return set_vi(vit, "Vu1Fast::loadInt(%s + %d)" % (self.address_indirect(vis), lane * 4)), None
        if sp == 0x3F:
            return (["Vu1Fast::storeInt<0x%xu>(%s, %s);" % (mask, self.address_indirect(vis), self.vi(vit))] if mask else []), None
        if sp in (0x40, 0x41):
            st.r_steps += sp == 0x40
            if vft == 0 or not mask:
                return [], None
            return self.step_r(st) + self.put(st, vft, mask, "vu1v::splatBits(static_cast<int32_t>(r))", True), None
        if sp in (0x42, 0x43):
            out = self.step_r(st) if sp == 0x43 else []
            st.r_steps = 0
            bits = "static_cast<uint32_t>(Vu1Fast::bits(Vu1Fast::scalar<%d>(%s)))" % (fsf, self.vf(vfs))
            return out + ["r = 0x3F800000u | ((%s%s) & 0x007FFFFFu);" % ("r ^ " if sp == 0x43 else "", bits)], None
        if sp == 0x64:
            return (self.put(st, vft, mask, "vu1v::splat(Vu1Fast::readP(vu, %s))" % self.now(st), 0) if mask else []), None
        if sp in (0x68, 0x69):
            return set_vi(vit, "static_cast<int32_t>(s.%s & 0x3FFu)" % ("top" if sp == 0x68 else "itop")), None
        if sp == 0x6C:
            out = ["{ const int64_t n = Vu1Fast::kick(vu, static_cast<uint32_t>(static_cast<uint16_t>(%s)));" % self.vi(vis),
                   "  if (n < 0) { vu.error = true; vu.errorPc = 0x%04xu; return false; }" % p.address,
                   "  kickEnd = %s + n; }" % self.now(st)]
            return out, None
        if sp in (0x7A, 0x78, 0x77):
            out = self.rebase(st) + ["Vu1Fast::efu(vu, t, 0x%x, Vu1Fast::scalar<%d>(%s));" % (sp, fsf, self.vf(vfs))]
            return out, None
        raise Leave(vr.lower_name(i))

    # ---- a pair, its time included
    def pair(self, st, a, copy_suffix=""):
        """(lines, branch); raises Leave with the state untouched when the pair is not for this version."""
        p = self.prog.pairs[a]
        s = "%04x%s" % (a, copy_suffix)
        keep = copy.deepcopy(st)
        self.i_clean = False
        try:
            return self.pair_work(st, p, s)
        except Leave:
            st.__dict__.update(keep.__dict__)
            raise

    def pair_work(self, st, p, s):
        out = []
        special = not p.i_bit and ((p.lower >> 25) & 0x7F) == 0x40 and (p.lower & 0x3F) >= 0x3C
        sp = vr.lower_special(p.lower) if special else None
        op = None if p.i_bit else (p.lower >> 25) & 0x7F
        if sp is not None and 0x38 <= sp <= 0x3B:
            out += self.wait_q(st)
        if sp is not None and 0x70 <= sp <= 0x7D:
            out += self.rebase(st)
            out.append("Vu1Fast::waitP(vu, t);" if sp == 0x7B else "Vu1Fast::waitEfu(vu, t);")
            st.epoch += 1
        if sp == 0x6C:
            out.append("if (kickEnd > %s) t = kickEnd - %d;" % (self.now(st), st.dt))
            st.epoch += 1
        if vr.upper_name(p.upper).endswith("q"):
            out += self.commit_q(st)
        if op in (0x10, 0x12, 0x13, 0x1C, 0x18, 0x1A, 0x1B):
            out += self.land_flags(st)
        backup = p.lower_vi_write and p.lo.delays_branch
        if backup:
            out.append("const int32_t bk%s = %s; (void)bk%s;" % (s, self.vi(p.lower_vi_write), s))
        branch = None
        if p.i_bit:
            out += self.upper(st, p, s)
            out.append("i = vu1fast::fromBits(0x%08xu);" % vr.f32_normalised_bits(p.lower))
        elif p.shadow:
            # the lower instruction reads the register the upper one writes: it sees the old value, the upper's stays
            r = p.shadow
            old_clean = st.clean[r]
            out.append("const V so%s = %s;" % (s, self.vf(r)))
            out += self.upper(st, p, s)
            new_clean = st.clean[r]
            out += ["const V sn%s = %s;" % (s, self.vf(r)), "%s = so%s;" % (self.vf(r), s)]
            st.clean[r] = old_clean
            low, branch = self.lower(st, p, s)
            out += low + ["%s = sn%s;" % (self.vf(r), s)]
            st.clean[r] = new_clean
        else:
            out += self.upper(st, p, s)
            low, branch = self.lower(st, p, s)
            out += low
        st.bk = (p.lower_vi_write, "bk" + s) if backup else None
        st.dt += 1
        st.pairs += 1
        return out, branch

    # ---- leaving a block
    def to_variables(self, st, target=None):
        """Everything worked out here goes into the variables. target: the pair that runs next, None = any."""
        out = self.q_to_variables(st) + self.step_r(st)
        if st.flags:
            ready = [f for f in st.flags if st.dt >= f[1] + FLAG_LATENCY]
            rest = st.flags[len(ready):]
            if ready:
                if st.early:
                    out.append("Vu1Fast::landFlags(vu, %s, clip, mac);" % self.now(st))
                last = {f[0]: f[4] for f in ready}
                out += ["%s = %s;" % x for x in last.items()]
            out += ["Vu1Fast::keepFlag(vu, fr%s, %s, %s, clip, mac);" % (f[3], f[4], "true" if f[0] == "clip" else "false") for f in rest]
        if target is None or (target in self.prog.pairs and self.prog.pairs[target].branch):
            if st.bk != "dyn":
                out.append("bkReg = %d; bkValue = %s;" % st.bk if st.bk else "bkReg = 0;")
        if st.dt:
            out.append("t += %d;" % st.dt)
        out.append("pairs += %du;" % st.pairs)
        return out

    def leave(self, st, address):
        self.leave_count += 1
        return self.to_variables(st) + ["s.pc = 0x%04xu; goto leave;" % address]

    def go(self, st, target, at, flows):
        if target not in self.labels:
            return self.leave(st, target)
        flows.append((target, tuple(st.clean)))
        out = self.to_variables(st, target)
        if target <= at:
            out.append("if (pairs > maxPairs) goto tooLong;")
        return out + ["goto P_%04x;" % target]

    def block(self, start, clean):
        """The code from `start` to where every way leaves it. (lines, [(next block, its clean lanes)])"""
        st, out, flows, a = State(clean), [], [], start
        while True:
            if a != start and a in self.leaders or a not in self.labels:
                out += self.go(st, a, a, flows)
                return out, flows
            p = self.prog.pairs[a]
            nxt = vr.next_pc(a)
            out.append("// 0x%04x: %s%s | %s" % (a, vr.upper_name(p.upper), "[E]" if p.e_bit else "", "LOI" if p.i_bit else vr.lower_name(p.lower)))
            follows = p.e_bit or p.branch
            if follows and not self.prog.plain(nxt):
                return out + self.leave(st, a), flows
            try:
                trial = copy.deepcopy(st)
                lines, branch = self.pair(trial, a)
                if follows:  # the delay slot too, before anything of the two is written
                    self.pair(copy.deepcopy(trial), nxt)
            except Leave:
                return out + self.leave(st, a), flows
            st = trial
            out += lines
            if p.e_bit:
                lines, _ = self.pair(st, nxt, "e")
                st.pairs -= 1  # (as the untimed version counts)
                out += lines + self.to_variables(st) + ["s.pc = 0x%04xu; goto ended;" % vr.next_pc(nxt)]
                return out, flows
            if branch is None:
                a = nxt
                continue
            if branch[0] == "if":
                side = copy.deepcopy(st)
                lines, _ = self.pair(side, nxt, "d%04x" % a)
                out += ["if (%s)" % branch[2], "{"] + lines + self.go(side, branch[1], a, flows) + ["}"]
                a = nxt
                continue
            lines, _ = self.pair(st, nxt, "d%04x" % a)
            out += lines
            if branch[0] == "always":
                out += self.go(st, branch[1], a, flows)
            else:
                out += self.to_variables(st) + ["if (pairs > maxPairs) goto tooLong;", "s.pc = jump;", "goto dispatch;"]
            return out, flows

    def jump_constants(self):
        """Where the JRs can lead besides return addresses: the constants put into their registers, also by way of another one."""
        lowers = [p.lower for p in self.prog.pairs.values() if not p.i_bit]
        regs = {vr.VIS(i) for i in lowers if (i >> 25) & 0x7F in (0x24, 0x25)}
        for _ in range(16):  # IADD a, b, vi0: a copy
            for i in lowers:
                if (i >> 25) & 0x7F == 0x40 and i & 0x3F == 0x30 and vr.VID(i) in regs and 0 in (vr.VIS(i), vr.VIT(i)):
                    regs.add(vr.VIS(i) | vr.VIT(i))
        regs.discard(0)
        return {((i & 0x7FF) | ((i >> 10) & 0x7800)) * 8 for i in lowers
                if (i >> 25) & 0x7F == 0x08 and vr.VIS(i) == 0 and vr.VIT(i) in regs}

    def used_words(self):
        """The pairs that can run from the program's start, as 32 words of bits, or None. A JR leads to a return address or to a constant some
        instruction puts into an integer register (SA's programs keep such addresses in registers and in their own data word 1023); every
        constant that could be an address counts, so this is rather too much. None when one of them leads out of the program."""
        pairs, seen, work = self.prog.pairs, set(), [self.vu0]
        while work:
            a = work.pop()
            while a not in seen:
                p = pairs.get(a)
                after = pairs.get(vr.next_pc(a))
                if p is None or ((p.e_bit or p.branch) and after is None):
                    return None
                seen.add(a)
                ran = [p]
                if p.e_bit or p.branch:
                    seen.add(vr.next_pc(a))  # (the delay slot; what follows it is reached only if something leads there)
                    ran.append(after)
                for q in ran:
                    if not q.i_bit and (q.lower >> 25) & 0x7F == 0x08 and vr.VIS(q.lower) == 0:
                        constant = ((q.lower & 0x7FF) | ((q.lower >> 10) & 0x7800)) * 8
                        if 0x100 <= constant < 0x4000:
                            work.append(constant)
                if p.e_bit:
                    work.append(a + 16)
                    break
                if p.branch:
                    op = (p.lower >> 25) & 0x7F
                    if op not in (0x24, 0x25):
                        work.append((a + 8 + vr.IMM11(p.lower) * 8) & 0x3FFF)
                    if op in (0x21, 0x25):
                        work.append(a + 16)
                    if op in (0x20, 0x21, 0x24, 0x25):
                        break
                a = vr.next_pc(a)
        bits = sum(1 << (a // 8) for a in seen)
        return [(bits >> (64 * k)) & (2 ** 64 - 1) for k in range(32)]

    def find_blocks(self):
        """The ways in from outside (and by JR), and every block's first pair."""
        pairs = self.prog.pairs
        self.entries, self.leaders = set(), set()
        outside = {self.vu0} | set(EXTRA_ENTRIES.get(self.name, ()))
        last = []
        for a, p in pairs.items():
            if p.e_bit or p.branch:
                op = (p.lower >> 25) & 0x7F
                if p.e_bit or op in (0x21, 0x25):  # the next program; a call's return address
                    outside.add(a + 16)
                elif op in (0x20, 0x24):
                    last.append(a + 16)
                if not p.e_bit and op not in (0x24, 0x25):
                    self.leaders.add((a + 8 + vr.IMM11(p.lower) * 8) & 0x3FFF)
        outside = {a for a in outside | self.jump_constants() if a in self.labels}
        self.leaders = {a for a in self.leaders if a in self.labels} | outside
        seen = set()

        def walk(work):
            while work:
                a = work.pop()
                while a in self.labels and a not in seen:
                    seen.add(a)
                    p = pairs[a]
                    if p.e_bit:
                        break
                    if p.branch:
                        op = (p.lower >> 25) & 0x7F
                        if op not in (0x24, 0x25):
                            work.append((a + 8 + vr.IMM11(p.lower) * 8) & 0x3FFF)
                        if op in (0x20, 0x21, 0x24, 0x25):
                            break
                    a = vr.next_pc(a)
        walk(list(outside))
        for a in sorted(last):  # nothing leads there: perhaps the game starts a program at it
            if a in self.labels and a not in seen:
                outside.add(a)
                self.leaders.add(a)
                walk([a])
        self.entries = outside

    def text(self):
        self.find_blocks()
        nothing = [0xF] + [0] * 32
        known = {a: list(nothing) for a in self.entries}
        code, work = {}, sorted(self.entries)
        while work:
            a = work.pop(0)
            code[a], flows = self.block(a, known[a])
            for target, clean in flows:
                old = known.get(target)
                new = list(clean) if old is None else [x & y for x, y in zip(old, clean)]
                if new != old:
                    known[target] = new
                    if target not in work:
                        work.append(target)
        vfs, vis = sorted(self.used_vf), sorted(self.used_vi)
        out = ["bool vu1f_%s(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs)" % self.name, "{",
               "VU1State &s = vu.s;", "uint8_t *const data = vu.data;", "const V k0 = Vu1Fast::vf0(); (void)k0;"]
        out += ["V f%d = vu1v::load(s.vf[%d]);" % (r, r) for r in vfs]
        out += ["int32_t i%d = s.vi[%d];" % (r, r) for r in vis]
        out += ["V acc = vu1v::load(s.acc);", "float q = s.q, i = s.i, qVal = vu.qValue;", "uint32_t r = s.r, clip = s.clip, mac = s.mac, wclip = vu.workingClip;",
                "int64_t t = static_cast<int64_t>(vu.t), kickEnd = static_cast<int64_t>(vu.kickEnd), qReady = static_cast<int64_t>(vu.qReady);",
                "bool qPend = vu.qPending, done = false;", "uint64_t pairs = 0;", "uint32_t jump = 0;", "int bkReg = 0;", "int32_t bkValue = 0;",
                "(void)data; (void)i; (void)mac; (void)jump; (void)bkReg; (void)bkValue; (void)maxPairs;", "s.pc = startPc;"]
        out += ["dispatch:", "switch (s.pc)", "{"] + ["case 0x%04xu: goto P_%04x;" % (a, a) for a in sorted(self.entries)] + ["default: goto leave;", "}"]
        for a in sorted(code):
            out += ["P_%04x:" % a, "{"] + code[a] + ["}"]
        body = "\n".join(out)
        tail = (["tooLong:", "vu.error = true; vu.errorPc = s.pc;", "goto leave;"] if "goto tooLong;" in body else []) + \
            (["ended:", "done = true;"] if "goto ended;" in body else []) + ["leave:"]
        tail += ["vu1v::store<0xFu>(s.vf[%d], f%d);" % (r, r) for r in vfs] + ["s.vi[%d] = i%d;" % (r, r) for r in vis]
        tail += ["vu1v::store<0xFu>(s.acc, acc);", "s.q = q; s.i = i; s.r = r; s.clip = clip; s.mac = mac;",
                 "vu.workingClip = wclip; vu.t = static_cast<uint64_t>(t); vu.kickEnd = static_cast<uint64_t>(kickEnd);",
                 "vu.qPending = qPend; vu.qReady = static_cast<uint64_t>(qReady); vu.qValue = qVal;", "vu.pairsRun += pairs;", "return done;", "}", ""]
        return body + "\n" + "\n".join(tail)


def read_programs(path):
    """[(name, VU address, code bytes)] out of the generated tables."""
    with open(path, encoding="utf-8") as fh:
        text = fh.read()
    words = {m.group(1): [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)u", m.group(2))]
             for m in re.finditer(r"^const uint32_t (vu1u_\w+)_code\[\] = \{\n(.*?)^\};", text, re.M | re.S)}
    out = []
    for m in re.finditer(r'^    \{"(\w+)", 0x([0-9a-f]+)u, (\d+)u, (vu1u_\w+)_code, vu1u_\w+\},', text, re.M):
        w = words[m.group(4)]
        out.append((m.group(1), int(m.group(2), 16), struct.pack("<%dI" % len(w), *w)))
    return out


def make_programs(root, say=print):
    """Writes <root>/fast/vu1_fast_*.cpp, only the files that differ."""
    from fast_functions import write_part
    source, out = os.path.join(root, "vu1", "vu1_compiled.cpp"), os.path.join(root, "fast")
    programs = read_programs(source) if os.path.isfile(source) else []
    os.makedirs(out, exist_ok=True)
    files, part, lines, table, leaves = {}, [], 0, [], 0
    for name, vu0, code in programs:
        w = Writer(name, vu0, code)
        text = w.text()
        leaves += w.leave_count
        n = text.count("\n")
        if part and lines + n > PART_LINES:
            files["vu1_fast_part%02d.cpp" % len(files)] = HEADER + "\n".join(part) + FOOTER
            part, lines = [], 0
        part.append(text)
        lines += n
        table.append((name, code, w.used_words() if vu0 == 0 else None))
    if part:
        files["vu1_fast_part%02d.cpp" % len(files)] = HEADER + "\n".join(part) + FOOTER
    if table:
        t = [HEADER] + ["bool vu1f_%s(Vu1UntimedState &vu, uint32_t startPc, uint64_t maxPairs);" % name for name, _, _ in table]
        for name, code, used in table:
            w = struct.unpack("<%dI" % (len(code) // 4), code)
            t.append("static const uint32_t code_%s[] = {" % name)
            t += ["    " + ", ".join("0x%08xu" % x for x in w[k:k + 8]) + "," for k in range(0, len(w), 8)] + ["};"]
            if used:
                t.append("static const uint64_t used_%s[32] = {%s};" % (name, ", ".join("0x%xull" % x for x in used)))
        t += ["static const Vu1FastProgram kPrograms[] = {"]
        t += ['    {"%s", code_%s, %du, &vu1f_%s, %s},' % (name, name, len(code), name, "used_" + name if used else "nullptr") for name, code, used in table] + ["};"]
        t.append("static const bool registered = vu1RegisterFast != nullptr && vu1RegisterFast(kPrograms, %du);" % len(table))
        files["vu1_fast_table.cpp"] = "\n".join(t) + "\n" + FOOTER
    changed = sum(write_part(os.path.join(out, name), text) for name, text in sorted(files.items()))
    for name in os.listdir(out):
        if name.startswith("vu1_fast_") and name.endswith(".cpp") and name not in files:
            os.remove(os.path.join(out, name))
            changed += 1
    if say and programs:
        say("[fast] %d VU1 programs in %d files, %d files changed, %d ways back to the untimed versions" % (len(programs), len(files), changed, leaves))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    make_programs(sys.argv[1])
