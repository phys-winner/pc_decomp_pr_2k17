"""Lift base-game PreyDll.dll (Win64) to C. Whiplash is refused by hash.

The lifter is the unchanged pcrecomp generate64 used by the Frostpunk port,
with Prey-local fixes for MPX branches, MSVC's stack fence, BSWAP, and
scalar SSE add/mul. It does not apply Frostpunk addresses.
"""

from __future__ import annotations

import bisect
import hashlib
import json
import os
import struct
import sys
import time
from pathlib import Path
from prey_resolution_patch import patch_body

ROOT = Path(__file__).resolve().parents[1]
PCRECOMP = ROOT / "third_party" / "pcrecomp" / "tools" / "lift"
sys.path.insert(0, str(PCRECOMP))

from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG, X86_REG_RSP  # noqa: E402
import generate64  # noqa: E402
from lift64_cpu import Lifter, PACKED_CMP_RE, SSE_CMP_PRED  # noqa: E402

PREYDLL_SHA256 = "7d6e322f61b28331095a400f0ba5f09bd9a39c57bf993602285dd6acb05311a7"
WHIPLASH_PREYDLL_SHA256 = "f2b778478cb96eb12b691a0afaaea9f0c3f72753c1547ffbb1579308a214c113"
DEFAULT_DLL = Path(r"C:\Program Files (x86)\Steam\steamapps\common\Prey\Binaries\Danielle\x64\Release\PreyDll.dll")
BND = {"call", "ret", "jmp", "ja", "jae", "jb", "jbe", "je", "jne", "jg", "jge", "jl", "jle", "jo", "jno", "jp", "jnp", "js", "jns"}


class UnprefixedBranch:
    def __init__(self, instruction):
        self.instruction = instruction
        self.mnemonic = instruction.mnemonic[4:]

    def __getattr__(self, name):
        return getattr(self.instruction, name)


class PreyLifter(Lifter):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        disassemble = self.md.disasm

        def without_mpx(*a, **k):
            for instruction in disassemble(*a, **k):
                if instruction.mnemonic.startswith("bnd ") and instruction.mnemonic[4:] in BND:
                    yield UnprefixedBranch(instruction)
                else:
                    yield instruction

        self.md.disasm = without_mpx

    def _locked_rmw(self, instruction, operation):
        """`lock op [mem](, src)` as one atomic helper call (cpu64.h lock_<op><width>).

        The shared lifter strips `lock` and emits a plain load/op/store, which loses updates
        between threads (2026-11-18: the CheckOcclusion producer count, reference counts).
        Flags are computed from the old value the helper returns, exactly as the plain form
        computed them from its load.
        """
        destination = instruction.operands[0]
        size = destination.size
        width = size * 8
        address = self.addr_expr(instruction, destination)
        kind = "uint%d_t" % width
        if operation in ("inc", "dec"):
            helper = "lock_add%d" if operation == "inc" else "lock_sub%d"
            flags = "flags_incs" if operation == "inc" else "flags_decs"
            return ["{ %s _old = %s(%s, (%s)1u); (void)%s(c, _old, %d); }"
                    % (kind, helper % width, address, kind, flags, size)]
        if operation in ("neg", "not"):
            if operation == "not":
                return ["(void)lock_not%d(%s);" % (width, address)]
            return ["{ %s _old = lock_neg%d(%s); (void)flags_sub(c, 0, _old, %d); }"
                    % (kind, width, address, size)]
        source = self.src_ext(instruction, instruction.operands[1], size)
        if operation in ("add", "sub"):
            return ["{ %s _v = (%s)(%s); %s _old = lock_%s%d(%s, _v); (void)flags_%s(c, _old, _v, %d); }"
                    % (kind, kind, source, kind, operation, width, address, operation, size)]
        symbol = {"or": "|", "and": "&", "xor": "^"}[operation]
        return ["{ %s _v = (%s)(%s); %s _old = lock_%s%d(%s, _v); flags_logicz(c, (%s)(_old %s _v), %d); }"
                % (kind, kind, source, kind, operation, width, address, kind, symbol, size)]

    def _locked_xchg(self, instruction):
        """`xchg` with a memory operand is implicitly locked and a full barrier on x86."""
        first, second = instruction.operands
        memory, register = (first, second) if first.type == X86_OP_MEM else (second, first)
        width = memory.size * 8
        kind = "uint%d_t" % width
        address = self.addr_expr(instruction, memory)
        value = self.src(instruction, register)
        return ["{ %s _old = lock_xchg%d(%s, (%s)(%s)); %s }"
                % (kind, width, address, kind, value, self.dst_write(instruction, register, "_old"))]

    def translate(self, instruction, labels):
        mnemonic = instruction.mnemonic
        operands = instruction.operands
        if mnemonic.startswith("lock ") and operands and operands[0].type == X86_OP_MEM \
                and self.seg_name(operands[0]) is None and operands[0].size in (1, 2, 4, 8):
            operation = mnemonic[5:]
            if operation in ("inc", "dec", "neg", "not") or \
                    (operation in ("add", "sub", "or", "and", "xor") and len(operands) == 2):
                if not (operation == "or" and operands[0].mem.base == X86_REG_RSP
                        and operands[1].type == X86_OP_IMM and operands[1].imm == 0):
                    return self._locked_rmw(instruction, operation)
        if mnemonic == "lock cmpxchg16b" and operands and operands[0].type == X86_OP_MEM \
                and self.seg_name(operands[0]) is None:
            return ["guest_cmpxchg16b(c, %s);" % self.addr_expr(instruction, operands[0])]
        if mnemonic in ("xchg", "lock xchg") and len(operands) == 2 \
                and sum(op.type == X86_OP_MEM for op in operands) == 1 \
                and all(op.type in (X86_OP_MEM, X86_OP_REG) for op in operands):
            memory = operands[0] if operands[0].type == X86_OP_MEM else operands[1]
            if self.seg_name(memory) is None and memory.size in (1, 2, 4, 8):
                return self._locked_xchg(instruction)
        if instruction.mnemonic == "lock or":
            destination, source = instruction.operands
            if (destination.type == X86_OP_MEM and destination.mem.base == X86_REG_RSP
                    and source.type == X86_OP_IMM and source.imm == 0):
                return ["__atomic_thread_fence(__ATOMIC_SEQ_CST);"] + super().translate(instruction, labels)
        extra = self._bink_ops(instruction)
        if extra is not None:
            return extra
        if instruction.mnemonic == "bswap" and instruction.operands and instruction.operands[0].size in (4, 8):
            operand = instruction.operands[0]
            value = f"guest_bswap{operand.size * 8}({self.src(instruction, operand)})"
            return [self.dst_write(instruction, operand, value)]
        return super().translate(instruction, labels)

    def _bink_ops(self, insn):
        """Instructions the shared lifter leaves as RECOMP_TODO, first met in bink2w64.dll (Bink 2):
        movnti, div with a 128-bit numerator, pmaddubsw, addsubps, movsldup/movshdup, psllw by a
        memory count. None when the instruction is not one of them."""
        m, ops = insn.mnemonic, insn.operands
        if m == "movnti" and len(ops) == 2:
            return [self.dst_write(insn, ops[0], self.src(insn, ops[1]))]
        if m == "div" and len(ops) == 1 and ops[0].size == 8:
            divisor = self.src(insn, ops[0])
            return ["{ uint64_t _d = %s; unsigned __int128 _n = ((unsigned __int128)c->rdx << 64) | c->rax;"
                    " if (!_d || (c->rdx >= _d)) RECOMP_TODO(%#x, \"div: #DE\");"
                    " c->rax = (uint64_t)(_n / _d); c->rdx = (uint64_t)(_n %% _d); }" % (divisor, insn.address)]
        if m == "pmaddubsw" and len(ops) == 2:
            k = self._xi(ops[0])
            body = " ".join("{ int32_t _v = (int32_t)_d.u8[%d] * _s.i8[%d] + (int32_t)_d.u8[%d] * _s.i8[%d];"
                            " c->xmm[%d].i16[%d] = (int16_t)(_v < -32768 ? -32768 : _v > 32767 ? 32767 : _v); }"
                            % (2 * i, 2 * i, 2 * i + 1, 2 * i + 1, k, i) for i in range(8))
            return ["{ XMM _d = c->xmm[%d], _s = %s; %s }" % (k, self._xm(insn, ops[1]), body)]
        if m == "addsubps" and len(ops) == 2:
            k = self._xi(ops[0])
            return ["{ XMM _s = %s; c->xmm[%d].f32[0] -= _s.f32[0]; c->xmm[%d].f32[1] += _s.f32[1];"
                    " c->xmm[%d].f32[2] -= _s.f32[2]; c->xmm[%d].f32[3] += _s.f32[3]; }"
                    % (self._xm(insn, ops[1]), k, k, k, k)]
        if m in ("movsldup", "movshdup") and len(ops) == 2:
            k, o = self._xi(ops[0]), 0 if m == "movsldup" else 1
            return ["{ XMM _s = %s; c->xmm[%d].u32[0] = _s.u32[%d]; c->xmm[%d].u32[1] = _s.u32[%d];"
                    " c->xmm[%d].u32[2] = _s.u32[%d]; c->xmm[%d].u32[3] = _s.u32[%d]; }"
                    % (self._xm(insn, ops[1]), k, o, k, o, k, 2 + o, k, 2 + o)]
        if m in ("psllw", "psrlw", "psraw") and len(ops) == 2 and ops[1].type == X86_OP_MEM:
            k = self._xi(ops[0])
            if m == "psraw":
                lane = "c->xmm[%d].i16[%d] = (int16_t)(_n > 15 ? (c->xmm[%d].i16[%d] < 0 ? -1 : 0) : c->xmm[%d].i16[%d] >> _n);"
                body = " ".join(lane % (k, i, k, i, k, i) for i in range(8))
            else:
                op = "<<" if m == "psllw" else ">>"
                body = " ".join("c->xmm[%d].u16[%d] = (uint16_t)(_n > 15 ? 0 : (uint32_t)c->xmm[%d].u16[%d] %s _n);"
                                % (k, i, k, i, op) for i in range(8))
            return ["{ XMM _s = %s; uint64_t _n = _s.u64[0]; %s }" % (self._xm(insn, ops[1]), body)]
        return None

    def sse(self, instruction):
        if PACKED_CMP_RE.match(instruction.mnemonic):
            return self._packed_cmp(instruction)
        if instruction.mnemonic in ("addss", "mulss"):
            destination, source = instruction.operands
            target = self._ss(instruction, destination)
            return [f"{target} = guest_{instruction.mnemonic}({target}, {self._ss(instruction, source)});"]
        return super().sse(instruction)

    def _packed_cmp(self, insn):
        """cmpps/cmppd: a mask per lane (4 floats or 2 doubles).

        The shared lift64 tests its scalar SSE_CMP_RE, which also matches the ps/pd mnemonics, before
        its packed branch, so it lifted every packed compare as a float compare of lane 0 (and cmppd
        on the low half of the double); lanes 1-3 kept the destination's bits.  2026-11-21: 72 sites,
        the coverage-buffer rasterizer and merge, Wwise effects, double math.  This is lift64's own
        packed branch, which it never reached; tools/fix_packed_cmp.py rewrites a tree lifted before.
        """
        pm = PACKED_CMP_RE.match(insn.mnemonic)
        pred, width = pm.group(1), pm.group(2)
        d, s = insn.operands[0], insn.operands[1]
        wide = width == "pd"
        fld, ufld, lanes = ("f64", "u64", 2) if wide else ("f32", "u32", 4)
        ctype = "double" if wide else "float"
        ones = "~(uint64_t)0" if wide else "0xFFFFFFFFu"
        zero = "(uint64_t)0" if wide else "0u"
        n = self._xi(d)
        body = ["{ %s _a = c->xmm[%d].%s[%d], _b = _s.%s[%d]; c->xmm[%d].%s[%d] = %s ? %s : %s; }"
                % (ctype, n, fld, i, fld, i, n, ufld, i, SSE_CMP_PRED[pred], ones, zero) for i in range(lanes)]
        return ["{ XMM _s = %s; %s }" % (self._xm(insn, s), " ".join(body))]


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def self_test() -> None:
    lifter = PreyLifter(image_size=0x100000, image_base=0x180000000)
    bswap = lifter.lift_function(bytes.fromhex("0fc8c3"), 0x180001000)
    if "guest_bswap32" not in bswap or "RECOMP_TODO" in bswap:
        raise AssertionError(bswap)
    fence = lifter.lift_function(bytes.fromhex("f0830c2400c3"), 0x180001000)
    if fence.count("__atomic_thread_fence(__ATOMIC_SEQ_CST)") != 1:
        raise AssertionError(fence)
    added = lifter.lift_function(bytes.fromhex("f30f58c0c3"), 0x180001000)
    if "guest_addss" not in added:
        raise AssertionError(added)
    multiplied = lifter.lift_function(bytes.fromhex("f30f59c0c3"), 0x180001000)
    if "guest_mulss" not in multiplied:
        raise AssertionError(multiplied)
    branch = lifter.lift_function(bytes.fromhex("f2c3"), 0x180001000)
    if "RECOMP_TODO" in branch:
        raise AssertionError(branch)
    # Packed compares write every lane (the shared lift64 lifted them as lane 0 floats).
    packed = {
        "0fc2cc02c3": ("c->xmm[1].u32[3] = (_a <= _b)", "XMM _s = c->xmm[4];"),        # cmpleps xmm1, xmm4
        "660fc2c501c3": ("c->xmm[0].u64[1] = (_a < _b)", "double _a = c->xmm[0].f64[1]"),  # cmpltpd xmm0, xmm5
        "0fc20100c3": ("c->xmm[0].u32[2] = (_a == _b)", "XMM _s = rdxm("),             # cmpeqps xmm0, xmmword ptr [rcx]
    }
    for code, needles in packed.items():
        body = lifter.lift_function(bytes.fromhex(code), 0x180001000)
        for needle in needles:
            if needle not in body:
                raise AssertionError((code, needle, body))
    ordinary = lifter.lift_function(bytes.fromhex("e800000000c3"), 0x180001000)
    if "dispatch(c, 0x180001005ull)" not in ordinary:
        raise AssertionError(ordinary)
    # Locked read-modify-writes are atomic helpers, not a plain load/op/store.
    expected = {
        "f0ff00c3": ("lock_add32(", "flags_incs"),            # lock inc dword ptr [rax]
        "f048ff00c3": ("lock_add64(", "flags_incs"),          # lock inc qword ptr [rax]
        "f0ff4908c3": ("lock_sub32(", "flags_decs"),          # lock dec dword ptr [rcx + 8]
        "f0834108ffc3": ("lock_add32(", "0xFFFFFFFFu"),       # lock add dword ptr [rcx + 8], -1
        "f081483c00010000c3": ("lock_or32(", "flags_logicz"),  # lock or dword ptr [rax + 0x3c], 0x100
        "f0802001c3": ("lock_and8(", "flags_logicz"),         # lock and byte ptr [rax], 1
        "8601c3": ("lock_xchg8(", "SET8L(c->rax"),            # xchg byte ptr [rcx], al
        "488711c3": ("lock_xchg64(", "c->rdx"),               # xchg qword ptr [rcx], rdx
        "f0480fc70ec3": ("guest_cmpxchg16b(c, ", ""),          # lock cmpxchg16b xmmword ptr [rsi]
    }
    for code, needles in expected.items():
        body = lifter.lift_function(bytes.fromhex(code), 0x180001000)
        for needle in needles:
            if needle and needle not in body:
                raise AssertionError((code, needle, body))
        if "flags_incs(c, rd" in body or "flags_decs(c, rd" in body or "RECOMP_TODO" in body:
            raise AssertionError((code, body))
    fence_only = lifter.lift_function(bytes.fromhex("f0830c2400c3"), 0x180001000)
    if "lock_or" in fence_only:
        raise AssertionError(fence_only)


def exception_directory(data: bytes):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    if magic != 0x20B:
        raise SystemExit(f"not PE32+ ({magic:#x})")
    return struct.unpack_from("<II", data, opt + 112 + 3 * 8)


def export_rva(data: bytes, sections, name: str) -> int:
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    opt = pe + 24
    exp_rva, _exp_sz = struct.unpack_from("<II", data, opt + 112)
    if not exp_rva:
        raise SystemExit("no export directory")
    export_off = generate64.rva_to_off(sections, exp_rva)
    _nfuncs, nnames, functions, names, ordinals = struct.unpack_from("<IIIII", data, export_off + 20)
    for index in range(nnames):
        name_rva = struct.unpack_from("<I", data, generate64.rva_to_off(sections, names) + 4 * index)[0]
        name_off = generate64.rva_to_off(sections, name_rva)
        end = data.index(b"\0", name_off)
        if data[name_off:end].decode("ascii") != name:
            continue
        ordinal = struct.unpack_from("<H", data, generate64.rva_to_off(sections, ordinals) + 2 * index)[0]
        return struct.unpack_from("<I", data, generate64.rva_to_off(sections, functions) + 4 * ordinal)[0]
    raise SystemExit(f"export {name} not found")


def write_catalog(data: bytes, base: int, image_size: int, sections, catalog: Path) -> int:
    rva, size = exception_directory(data)
    offset = generate64.rva_to_off(sections, rva)
    if offset is None or size % 12 or offset + size > len(data):
        raise SystemExit("exception directory is missing or truncated")
    lines = ["# PreyDll.dll .pdata ranges. Not a complete function list.\n"]
    count = 0
    for start, end, unwind in struct.iter_unpack("<III", data[offset:offset + size]):
        if not (0 < start < end <= image_size and 0 < unwind < image_size):
            raise SystemExit(f"invalid unwind range {start:#x}..{end:#x}")
        lines.append(f"0x{base + start:X} {end - start:X} pdata_{base + start:X}\n")
        count += 1
    catalog.parent.mkdir(parents=True, exist_ok=True)
    catalog.write_text("".join(lines), encoding="utf-8")
    return count


REG64 = {
    "eax": "rax", "ebx": "rbx", "ecx": "rcx", "edx": "rdx", "esi": "rsi", "edi": "rdi", "ebp": "rbp", "esp": "rsp",
    "r8d": "r8", "r9d": "r9", "r10d": "r10", "r11d": "r11", "r12d": "r12", "r13d": "r13", "r14d": "r14", "r15d": "r15",
}


def reg64(name: str) -> str:
    return REG64.get(name, name)


def register_jump_tables(read_va, base: int, bounds, text_lo: int, text_hi: int):
    """Arms of MSVC switches that jump through a REGISTER, keyed by the jmp address.

        lea rB, [__ImageBase] / mov eT, [rB + rI*4 + table] / add rT, rB / jmp rT

    The base lifter resolves `jmp [mem]` tables and gives a `jmp reg` a local label dispatch over
    its own body.  When MSVC splits a function into several .pdata ranges (shrink-wrapped
    prologues), the arms lie in OTHER ranges, often in the middle of one: the local dispatch
    cannot reach them and the global one only knows range starts.  c1-131 stopped on such an arm
    (0x181261B81, jmp at 0x181261AE9) at "Press any key".  Every arm becomes a lift entry here.

    The table length comes from the bound check (`cmp rI, N` / `ja`), or for a two-level switch
    from the byte table in front of it (`movzx eI, byte [rB + rX + bytes]`).  Without either the
    walk stops at the first entry outside .text or farther than 64 KB from the jmp."""
    from capstone import CS_ARCH_X86, CS_MODE_64, Cs
    from capstone.x86 import X86_REG_RIP as RIP
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    tables = {}
    for start in sorted(bounds):
        size = bounds[start][0]
        try:
            insns = list(md.disasm(read_va(start, size), start))
        except Exception:
            continue
        for k, ins in enumerate(insns):
            if ins.mnemonic != "jmp" or len(ins.operands) != 1 or ins.operands[0].type != X86_OP_REG:
                continue
            jreg = reg64(ins.reg_name(ins.operands[0].reg))
            window = insns[max(0, k - 14):k]
            base_reg = load = None
            for w in reversed(window):
                ops = w.operands
                if base_reg is None and w.mnemonic == "add" and len(ops) == 2 and ops[0].type == X86_OP_REG \
                        and ops[1].type == X86_OP_REG and reg64(w.reg_name(ops[0].reg)) == jreg:
                    base_reg = reg64(w.reg_name(ops[1].reg))
                    continue
                if base_reg and w.mnemonic in ("mov", "movsxd") and len(ops) == 2 and ops[0].type == X86_OP_REG \
                        and reg64(w.reg_name(ops[0].reg)) == jreg and ops[1].type == X86_OP_MEM \
                        and ops[1].mem.scale == 4 and ops[1].mem.index and ops[1].mem.base \
                        and reg64(w.reg_name(ops[1].mem.base)) == base_reg and ops[1].mem.segment == 0:
                    load = w
                    break
            if load is None:
                continue
            image = any(w.mnemonic == "lea" and w.operands[0].type == X86_OP_REG
                        and reg64(w.reg_name(w.operands[0].reg)) == base_reg
                        and w.operands[1].type == X86_OP_MEM and w.operands[1].mem.base == RIP
                        and w.operands[1].mem.index == 0
                        and w.address + w.size + w.operands[1].mem.disp == base
                        for w in insns[max(0, k - 24):k])
            if not image:
                continue
            index_reg = reg64(load.reg_name(load.operands[1].mem.index))
            table = base + load.operands[1].mem.disp
            before = [w for w in window if w.address < load.address]
            count = None
            bound = None
            for j in range(len(before) - 1, 0, -1):
                if before[j].mnemonic in ("ja", "jae") and before[j - 1].mnemonic == "cmp" \
                        and before[j - 1].operands[1].type == X86_OP_IMM \
                        and before[j - 1].operands[0].type == X86_OP_REG:
                    bound = before[j - 1].operands[1].imm + (1 if before[j].mnemonic == "ja" else 0)
                    bound_at = j
                    break
            if bound is not None and 0 < bound <= 4096:
                count = bound
                # Two-level switch: the bound covers the byte table that selects the arm.
                for w in before[bound_at:]:
                    ops = w.operands
                    if w.mnemonic == "movzx" and len(ops) == 2 and ops[0].type == X86_OP_REG \
                            and reg64(w.reg_name(ops[0].reg)) == index_reg and ops[1].type == X86_OP_MEM \
                            and ops[1].size == 1 and ops[1].mem.base \
                            and reg64(w.reg_name(ops[1].mem.base)) == base_reg and ops[1].mem.scale == 1:
                        try:
                            selectors = read_va(base + ops[1].mem.disp, bound)
                        except Exception:
                            selectors = b""
                        count = max(selectors) + 1 if selectors else None
            targets = []
            for i in range(count if count else 512):
                try:
                    off = int.from_bytes(read_va(table + 4 * i, 4), "little", signed=True)
                except Exception:
                    break
                target = (base + off) & 0xFFFFFFFFFFFFFFFF
                if not (text_lo <= target < text_hi):
                    if count:
                        targets = []   # a bounded table with a bad entry is not a table
                    break
                if not count and abs(target - ins.address) > 0x10000:
                    break
                targets.append(target)
            if targets:
                tables[ins.address] = (start, size, targets)
    return tables


def lift(dll: Path, outdir: Path, split: int) -> None:
    import re
    sha = digest(dll)
    if sha == WHIPLASH_PREYDLL_SHA256:
        raise SystemExit("refusing Whiplash PreyDll.dll")
    if sha != PREYDLL_SHA256:
        raise SystemExit(f"PreyDll.dll hash is {sha}, expected the pinned base game")
    self_test()
    print("[*] lifter self-test passed", flush=True)
    data, base, image_size, entry, sections, import_rva, reloc_rva, reloc_size = generate64.read_pe(dll)
    catalog = ROOT / "config" / "PreyDll.pdata.functions.txt"
    pdata_count = write_catalog(data, base, image_size, sections, catalog)
    print(f"[*] pdata catalog {pdata_count} ranges", flush=True)
    entry_main = export_rva(data, sections, "EntryMain")
    print(f"[*] EntryMain rva {entry_main:#x} va {base + entry_main:#x}", flush=True)

    generate64.Lifter = PreyLifter
    # generate64.main looks up Lifter as a global. Rebind the name it calls.
    generate64_lifter = PreyLifter
    read_va = generate64.make_reader(data, base, sections)
    lifter = generate64_lifter(image_size=image_size, read_va=read_va, image_base=base)
    bounds = generate64.load_bounds(catalog)
    iat = generate64.parse_imports(data, base, sections, import_rva)
    print(f"[*] image base {base:#x} entry {base + entry:#x} catalog {len(bounds)} imports {len(iat)}", flush=True)

    dispatch_re = re.compile(r"dispatch(?:_jmp)?\(c, 0x([0-9A-Fa-f]+)ull\)")
    text = [section for section in sections if section[0] == ".text"][0]
    text_lo = base + text[1]
    text_hi = text_lo + text[2]

    def lift_one(va: int) -> str:
        size, name = bounds[va]
        fname = "L_%012X" % va
        try:
            return lifter.lift_function(read_va(va, size), va, name=fname)
        except Exception as error:
            return ('/* ERROR %s at %#x: %s */\n'
                    'void %s(CPU *c) { (void)c; RECOMP_TODO(%#x, "lift error"); }'
                    % (name, va, error, fname, va))

    print("[*] scanning relocations", flush=True)
    pointers = generate64.reloc_code_pointers(data, base, sections, reloc_rva, reloc_size, text_lo, text_hi)
    starts = sorted(bounds)
    added_pointers = 0
    for target in sorted(pointers):
        if target in bounds:
            continue
        index = bisect.bisect_right(starts, target)
        end_of = starts[index] if index < len(starts) else text_hi
        size = min(end_of - target, 0x10000)
        if size > 0:
            bounds[target] = (size, "sub_%X_ptr" % target)
            added_pointers += 1
    if added_pointers:
        print(f"[*] {added_pointers} relocated code pointers added ({len(pointers)} scanned)", flush=True)

    print("[*] scanning jump thunks", flush=True)
    thunks = generate64.jmp_thunks(data, base, sections, text_lo, text_hi)
    added_thunks = 0
    for target in sorted(thunks):
        if target in bounds:
            continue
        bounds[target] = (5, "sub_%X_thunk" % target)
        added_thunks += 1
    if added_thunks:
        print(f"[*] {added_thunks} of {len(thunks)} jump thunks added", flush=True)

    print("[*] scanning C++ EH tables", flush=True)
    eh_starts, eh_handlers = generate64.eh_tables(data, base, sections)
    lifter.eh_funcs = eh_starts
    starts = sorted(bounds)
    added_eh = 0
    for target in sorted(eh_handlers):
        if target in bounds:
            continue
        index = bisect.bisect_right(starts, target)
        end_of = starts[index] if index < len(starts) else text_hi
        size = min(end_of - target, 0x10000)
        if size > 0:
            bounds[target] = (size, "sub_%X_catch" % target)
            added_eh += 1
    if eh_starts:
        print(f"[*] C++ EH functions {len(eh_starts)} catch funclets {len(eh_handlers)} new {added_eh}", flush=True)

    print("[*] scanning register jump tables", flush=True)
    reg_tables = register_jump_tables(read_va, base, bounds, text_lo, text_hi)
    # Arms inside the jmp's own range are reached by its local label dispatch; only the others
    # need an entry of their own (an entry per inner arm would lift ~9000 function tails again).
    arms = sorted({t for fstart, fsize, targets in reg_tables.values() for t in targets
                   if not (fstart <= t < fstart + fsize)})
    starts = sorted(bounds)
    added_arms = 0
    outside_tables = 0
    for jmp, (fstart, fsize, targets) in reg_tables.items():
        if any(not (fstart <= t < fstart + fsize) for t in targets):
            outside_tables += 1
    for target in arms:
        if target in bounds:
            continue
        index = bisect.bisect_right(starts, target)
        end_of = starts[index] if index < len(starts) else text_hi
        size = min(end_of - target, 0x10000)
        if size > 0:
            bounds[target] = (size, "sub_%X_case" % target)
            added_arms += 1
    print(f"[*] register jump tables {len(reg_tables)} leaving their range {outside_tables} "
          f"arms {len(arms)} new {added_arms}", flush=True)
    if 0x181261AE9 not in reg_tables or 0x181261B81 not in bounds:
        raise SystemExit("register jump table scan missed the c1-131 switch at 0x181261AE9")

    bodies = {}
    pending = sorted(bounds)
    started = time.time()
    added_total = 0
    for round_index in range(1, 17):
        if not pending:
            break
        targets = set()
        print(f"[*] round {round_index} lifting {len(pending)}", flush=True)
        for done, va in enumerate(pending, 1):
            body = lift_one(va)
            bodies[va] = body
            for match in dispatch_re.finditer(body):
                targets.add(int(match.group(1), 16))
            if done % 2000 == 0:
                rate = done / max(time.time() - started, 1e-6)
                print(f"[*] round {round_index} {done}/{len(pending)} {rate:.0f}/s", flush=True)
        for target in lifter.lea_targets:
            if text_lo <= target < text_hi and target not in bounds and generate64.plausible_code(read_va, target):
                targets.add(target)
        lifter.lea_targets.clear()
        known = set(bounds)
        starts = sorted(known)
        new = []
        for target in sorted(targets):
            if target in known or not (text_lo <= target < text_hi):
                continue
            index = bisect.bisect_right(starts, target)
            end = starts[index] if index < len(starts) else text_hi
            size = min(end - target, 0x10000)
            if size <= 0:
                continue
            bounds[target] = (size, "sub_%X_split" % target)
            new.append(target)
        added_total += len(new)
        print(f"[*] round {round_index} added {len(new)}", flush=True)
        pending = new
        if not new:
            break

    outdir.mkdir(parents=True, exist_ok=True)
    for stale in outdir.glob("recomp_*"):
        stale.unlink()
    entries = []
    chunk = []
    file_idx = 0
    errors = 0
    todos = 0

    def flush():
        nonlocal file_idx, chunk
        if not chunk:
            return
        path = outdir / f"recomp_funcs_{file_idx:04d}.c"
        path.write_text(
            "/* generated by tools/lift_prey.py - do not edit */\n"
            "#include \"cpu64.h\"\n#include \"recomp_funcs.h\"\n\n"
            + "\n\n".join(chunk) + "\n",
            encoding="utf-8")
        file_idx += 1
        chunk = []

    for va in sorted(bounds):
        size, name = bounds[va]
        if size <= 0:
            continue
        body = bodies.get(va) or lift_one(va)
        # W124: reproduce the canonical resolution hand patch before localflags.
        body = patch_body(body)
        if va == 0x1814C7480:
            # Port compatibility: this audio lookup can return NULL on save restore.
            # Keep the original epilogue (including the saved nonvolatile rdi).
            call = r'(^[^\n]*0001814C748C: call 0x1814bfeb0[^\n]*\n)'
            guard = ("    /* During save restore the referenced audio object can be absent. Its lookup\n"
                     "     * explicitly returns NULL in that case; do not call its attach vtable. */\n"
                     "    if (!c->rax) {\n"
                     "        extern void prey_audio_restore_missing(void);\n"
                     "        prey_audio_restore_missing();\n"
                     "        goto L_0001814C751C;\n"
                     "    }\n")
            body, patched = re.subn(call, lambda m: m[0] + guard, body, flags=re.MULTILINE)
            if patched != 1 or "L_0001814C751C:\n" not in body:
                raise RuntimeError("Unexpected Prey audio-restore block; review the NULL guard")
        if body.startswith("/* ERROR"):
            errors += 1
        todos += body.count("RECOMP_TODO(")
        chunk.append(body)
        entries.append((va, "L_%012X" % va, name))
        if len(chunk) >= split:
            flush()
    flush()

    header = ["#pragma once\n#include \"cpu64.h\"\n\n", f"/* {len(entries)} recompiled functions */\n\n"]
    header.extend(f"void {fname}(CPU *c);  /* {va:#x} {orig} */\n" for va, fname, orig in entries)
    (outdir / "recomp_funcs.h").write_text("".join(header), encoding="utf-8")

    dispatch = ["/* generated by tools/lift_prey.py - do not edit */\n",
                "#include \"cpu64.h\"\n#include \"recomp_funcs.h\"\n#include \"recomp_dispatch.h\"\n\n",
                "const recomp_entry_t recomp_dispatch_table[] = {\n"]
    dispatch.extend(f"    {{ 0x{va:X}ull, {fname} }},\n" for va, fname, _orig in entries)
    dispatch.append("};\n\nconst uint32_t recomp_dispatch_count = %d;\n" % len(entries))
    (outdir / "recomp_dispatch.c").write_text("".join(dispatch), encoding="utf-8")

    hle = ["#pragma once\n#include \"cpu64.h\"\n\n",
           "typedef struct { uint64_t va; void (*fn)(CPU *); } recomp_entry_t;\n",
           "extern const recomp_entry_t recomp_dispatch_table[];\n",
           "extern const uint32_t recomp_dispatch_count;\n\n",
           f"#define HLE_BASE   0x{generate64.HLE_BASE:X}ull\n",
           f"#define HLE_STRIDE {generate64.HLE_STRIDE}\n",
           f"#define HLE_COUNT  {len(iat)}\n",
           "#define HLE_SENTINEL(i) (HLE_BASE + (uint64_t)(i) * HLE_STRIDE)\n\n",
           "typedef struct { uint64_t slot; const char *dll; const char *name; } hle_import_t;\n",
           "extern const hle_import_t recomp_imports[];\n"]
    (outdir / "recomp_dispatch.h").write_text("".join(hle), encoding="utf-8")
    imports = ["/* generated by tools/lift_prey.py - do not edit */\n#include \"recomp_dispatch.h\"\n\n",
               "const hle_import_t recomp_imports[] = {\n"]
    imports.extend('    { 0x%Xull, "%s", "%s" },\n' % (slot, dll_name, import_name)
                   for slot, (dll_name, import_name) in sorted(iat.items()))
    imports.append("};\n")
    (outdir / "recomp_imports.c").write_text("".join(imports), encoding="utf-8")

    meta = {
        "module": "PreyDll.dll",
        "original_sha256": sha,
        "image_base": base,
        "entry_point": base + entry,
        "entry_main": base + entry_main,
        "size_of_image": image_size,
        "functions": len(entries),
        "translation_units": file_idx,
        "lift_errors": errors,
        "recomp_todo_sites": todos,
        "imports": len(iat),
        "pdata_ranges": pdata_count,
        "closure_added": added_total,
        "whiplash_sha256_refused": WHIPLASH_PREYDLL_SHA256,
        "catalog_complete": False,
        "game_boot_proven": False,
    }
    (outdir / "recomp_meta.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(f"[*] COMPLETE functions={len(entries)} todos={todos} errors={errors} files={file_idx} "
          f"seconds={time.time() - started:.0f}", flush=True)
    # Direct guest calls as direct C calls, except where the host handles the address (tools/direct_calls.py).
    import direct_calls
    direct_calls.transform()
    # The shape that is compiled: flags in locals, `CPU *restrict c` (tools/localflags.py).
    import localflags
    localflags.make_header()
    localflags.units(max(1, (os.cpu_count() or 4) - 2), restrict=True)


def main() -> None:
    argv = sys.argv[1:]
    if argv[:1] == ["--self-test"]:
        self_test()
        print("self-test passed")
        return
    dll = Path(argv[0]) if argv else DEFAULT_DLL
    outdir = ROOT / "generated" / "preydll"
    lift(dll, outdir, split=300)


if __name__ == "__main__":
    main()
