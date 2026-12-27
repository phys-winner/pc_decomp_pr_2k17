"""Replay Whiplash indirect-target repairs without relifting other units.

Repairs cover the original 78 cross-pdata arms, jt-audit's ten address-taken
leaves, 108 alternate-context arms, and tail closure. All 108 arms occur in
actual C switches with dispatch_site defaults (13 contexts, 113 target/site
pairs); none is dismissed on speculative reachability. Pinned inputs do not
depend on mutable audit output or the current dispatch table. Definitions are
replaced in their actual owning units after a full repack; missing definitions
are emitted into a fresh unit. Ownership is checked before any writes.

Run: python -X utf8 -B tools/lift_one_whiplash.py
Includes scoped packed-cmp, lock-RMW, direct-call and localflags --restrict
passes. Does not compile, package, delete files, or access a device.
"""
import bisect
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'third_party/pcrecomp/tools/lift'))
import generate64
from capstone.x86 import X86_OP_IMM
from lift_prey import PreyLifter, digest
from prey_editions import edition

# Exact original extents, including normal lifter instruction completion.
LEGACY_ENTRIES = {
    0x180197F74: 0x18019800B,
    0x1802EB17B: 0x1802EB193,
    0x18059C167: 0x18059C1C3,
    0x180E71AD8: 0x180E71AE9,
    0x180E71AE9: 0x180E71AFC,
    0x180E71AFC: 0x180E71B0F,
    0x180E71B0F: 0x180E71B22,
    0x180E71B22: 0x180E71B2A,
    0x180E71B2A: 0x180E71B40,
    0x180E71B40: 0x180E71B56,
    0x180E71B56: 0x180E71B6C,
    0x180E72002: 0x180E72029,
    0x180E73050: 0x180E7308A,
    0x180E730F3: 0x180E730FB,
    0x180E730FB: 0x180E73122,
    0x180E73122: 0x180E73145,
    0x180E73157: 0x180E7315F,
    0x180E7315F: 0x180E73175,
    0x180E73175: 0x180E7318B,
    0x180E7318B: 0x180E731A1,
    0x180E73CFC: 0x180E73D05,
    0x180E73D3A: 0x180E73D50,
    0x180E73D84: 0x180E73D99,
    0x180E73D99: 0x180E73DA8,
    0x180E73DEA: 0x180E73DFF,
    0x180E73DFF: 0x180E73E19,
    0x180E73E19: 0x180E73E3C,
    0x180E74DFB: 0x180E74E04,
    0x180E74E38: 0x180E74E4E,
    0x180E74E82: 0x180E74E97,
    0x180E74E97: 0x180E74EA6,
    0x180E74EE7: 0x180E74EFC,
    0x180E74EFC: 0x180E74F16,
    0x180E74F16: 0x180E74F38,
    0x180E7574C: 0x180E7575D,
    0x180E7575D: 0x180E75770,
    0x180E75770: 0x180E75783,
    0x180E75783: 0x180E75796,
    0x180E75796: 0x180E7579E,
    0x180E7579E: 0x180E757B4,
    0x180E757B4: 0x180E757CA,
    0x180E757CA: 0x180E757E0,
    0x180E75CD3: 0x180E75CFA,
    0x180E77938: 0x180E77941,
    0x180E77941: 0x180E7794F,
    0x180E7794F: 0x180E77977,
    0x180E780BA: 0x180E780C3,
    0x180E780C3: 0x180E781E5,
    0x180E781E5: 0x180E7826E,
    0x180E7A7A7: 0x180E7A7B0,
    0x180E7A7B0: 0x180E7A7BE,
    0x180E7A7BE: 0x180E7A7E6,
    0x180E7AF28: 0x180E7AF31,
    0x180E7AF31: 0x180E7B054,
    0x180E7B054: 0x180E7B0DD,
    0x180E7C589: 0x180E7C599,
    0x180E7C599: 0x180E7C5BA,
    0x180E7C648: 0x180E7C658,
    0x180E7C658: 0x180E7C668,
    0x180E7CD03: 0x180E7CD48,
    0x18118E62B: 0x18118E66B,
    0x18118E66B: 0x18118E6D6,
    0x18118E71E: 0x18118E768,
    0x1811A64D9: 0x1811A6503,
    0x1811A6503: 0x1811A653C,
    0x1811A653C: 0x1811A6591,
    0x181573AB1: 0x181573AC2,
    0x181573AC2: 0x181573B48,
    0x181573B48: 0x181573B64,
    0x181573B64: 0x181573B72,
    0x181573B72: 0x181573B85,
    0x181573B85: 0x181573BAD,
    0x181750551: 0x181750562,
    0x181750562: 0x18175056F,
    0x18182CA25: 0x18182CA72,
    0x18196E866: 0x18196E8CA,
    0x1819C82A4: 0x1819C8364,
    0x1819C8364: 0x1819C83C8,
}
# VA: (one reference site, confirmed leaf end or 0 for a switch arm).
AUDIT_ENTRIES = {
    0x1806B8E14: (0x1806B8D5A, 0x0),
    0x1806B8E2E: (0x1806B8D5A, 0x0),
    0x180A692AB: (0x180A67571, 0x0),
    0x180A692E1: (0x180A67571, 0x0),
    0x180E799CC: (0x180E79651, 0x0),
    0x180E79A05: (0x180E79997, 0x0),
    0x180E79A19: (0x180E79997, 0x0),
    0x180E79A2D: (0x180E79997, 0x0),
    0x180E79A75: (0x180E79651, 0x0),
    0x180E79A88: (0x180E79651, 0x0),
    0x180E79A9B: (0x180E79651, 0x0),
    0x180E7BA9C: (0x180E7B801, 0x0),
    0x180E7BAA1: (0x180E7B8BF, 0x0),
    0x180E7BACB: (0x180E7B8BF, 0x0),
    0x180E7BAF1: (0x180E7B8BF, 0x0),
    0x180ED0AE0: (0x180ECEB0B, 0x180ED0AE9),
    0x180ED0B80: (0x180ECF7FA, 0x180ED0B89),
    0x180ED0BA0: (0x180ECF750, 0x180ED0BA9),
    0x180ED2DD0: (0x180ED2356, 0x180ED2E13),
    0x180EDE6A0: (0x180EDF85B, 0x180EDE6A9),
    0x180EDE770: (0x180EDE9A3, 0x180EDE779),
    0x180F22180: (0x180F21959, 0x180F221A7),
    0x180F42104: (0x180F41BE6, 0x0),
    0x180F42173: (0x180F41BE6, 0x0),
    0x180F42216: (0x180F41BE6, 0x0),
    0x180F42269: (0x180F41BE6, 0x0),
    0x180F428EC: (0x180F427AA, 0x0),
    0x180F42903: (0x180F427AA, 0x0),
    0x180F42931: (0x180F427AA, 0x0),
    0x180F42940: (0x180F427AA, 0x0),
    0x180F4294F: (0x180F427AA, 0x0),
    0x180F4298C: (0x180F427AA, 0x0),
    0x180F4299B: (0x180F427AA, 0x0),
    0x180F429AA: (0x180F427AA, 0x0),
    0x180F429B9: (0x180F427AA, 0x0),
    0x180F429C8: (0x180F427AA, 0x0),
    0x180F429D7: (0x180F427AA, 0x0),
    0x180F429E6: (0x180F427AA, 0x0),
    0x180F429F9: (0x180F427AA, 0x0),
    0x180F42A08: (0x180F427AA, 0x0),
    0x180F42A17: (0x180F427AA, 0x0),
    0x180F42A26: (0x180F427AA, 0x0),
    0x180F42A35: (0x180F427AA, 0x0),
    0x180F42A44: (0x180F427AA, 0x0),
    0x180F42A57: (0x180F427AA, 0x0),
    0x180F42A66: (0x180F427AA, 0x0),
    0x180F42A75: (0x180F427AA, 0x0),
    0x180F42A84: (0x180F427AA, 0x0),
    0x180F42A93: (0x180F427AA, 0x0),
    0x180F42ABC: (0x180F427AA, 0x0),
    0x180F42AD1: (0x180F427AA, 0x0),
    0x180F42AE0: (0x180F427AA, 0x0),
    0x180F42AEF: (0x180F427AA, 0x0),
    0x180F42AFE: (0x180F427AA, 0x0),
    0x180F42B0D: (0x180F427AA, 0x0),
    0x180F42B1C: (0x180F427AA, 0x0),
    0x180F42B2B: (0x180F427AA, 0x0),
    0x180F42B3A: (0x180F427AA, 0x0),
    0x180F42B78: (0x180F427AA, 0x0),
    0x180F42BB2: (0x180F427AA, 0x0),
    0x180F42BBE: (0x180F427AA, 0x0),
    0x180F42BCA: (0x180F427AA, 0x0),
    0x180F42C09: (0x180F427AA, 0x0),
    0x1811215F0: (0x1811277C7, 0x1811215F9),
    0x1811478F0: (0x1811478AA, 0x0),
    0x181147912: (0x1811478AA, 0x0),
    0x181147934: (0x1811478AA, 0x0),
    0x181147956: (0x1811478AA, 0x0),
    0x181147978: (0x1811478AA, 0x0),
    0x18114799A: (0x1811478AA, 0x0),
    0x1811479BC: (0x1811478AA, 0x0),
    0x1811479DE: (0x1811478AA, 0x0),
    0x181147A00: (0x1811478AA, 0x0),
    0x181763440: (0x181704F1F, 0x18176344A),
    0x181B46077: (0x181B4604E, 0x0),
    0x181B4609E: (0x181B4604E, 0x0),
    0x181B4613A: (0x181B4604E, 0x0),
    0x181B46318: (0x181B4604E, 0x0),
    0x181B46397: (0x181B4604E, 0x0),
    0x181B46434: (0x181B4604E, 0x0),
    0x181B46559: (0x181B4604E, 0x0),
    0x181B46609: (0x181B4604E, 0x0),
    0x181B466D8: (0x181B4604E, 0x0),
    0x181B466FD: (0x181B4604E, 0x0),
    0x181B46753: (0x181B4604E, 0x0),
    0x181B467A0: (0x181B4604E, 0x0),
    0x181B467BD: (0x181B4604E, 0x0),
    0x181B467E2: (0x181B4604E, 0x0),
    0x181B46806: (0x181B4604E, 0x0),
    0x181B46818: (0x181B4604E, 0x0),
    0x181B46831: (0x181B4604E, 0x0),
    0x181B4686F: (0x181B4604E, 0x0),
    0x181B46880: (0x181B4604E, 0x0),
    0x181B468CB: (0x181B4604E, 0x0),
    0x181B468E1: (0x181B4604E, 0x0),
    0x181B468FE: (0x181B4604E, 0x0),
    0x181B46918: (0x181B4604E, 0x0),
    0x181B46932: (0x181B4604E, 0x0),
    0x181B46944: (0x181B4604E, 0x0),
    0x181B4696D: (0x181B4604E, 0x0),
    0x181B469FC: (0x181B4604E, 0x0),
    0x181B46A48: (0x181B4604E, 0x0),
    0x181B46A75: (0x181B4604E, 0x0),
    0x181B46B71: (0x181B4604E, 0x0),
    0x181B46CC7: (0x181B4604E, 0x0),
    0x181B46D0C: (0x181B4604E, 0x0),
    0x181B46D27: (0x181B4604E, 0x0),
    0x181B46E15: (0x181B4604E, 0x0),
    0x181B46E38: (0x181B4604E, 0x0),
    0x181B46E5B: (0x181B4604E, 0x0),
    0x181B46EB5: (0x181B4604E, 0x0),
    0x181B46F0C: (0x181B4604E, 0x0),
    0x181B46F20: (0x181B4604E, 0x0),
    0x181B46F98: (0x181B4604E, 0x0),
    0x181B46FEA: (0x181B4604E, 0x0),
    0x181B47004: (0x181B4604E, 0x0),
    0x181B4700E: (0x181B4604E, 0x0),
    0x181D675E0: (0x180EAE47F, 0x181D675FA),
}
# Continuations and nested-switch targets exposed by the 118 audit bodies.
CLOSURE_ENTRIES = {
    0x180F422B1: 0x180F42216,
    0x180F42AA6: 0x180F42ABC,
    0x180F42BD9: 0x180F428EC,
    0x180F42BE5: 0x180F42B3A,
    0x180F42BE8: 0x180F42903,
    0x181B46381: 0x181B46434,
    0x181B46388: 0x181B46434,
    0x181B463F2: 0x181B46559,
    0x181B46411: 0x181B466FD,
    0x181B4672F: 0x181B46753,
    0x181B467F1: 0x181B46806,
    0x181B4698E: 0x181B469FC,
    0x181B469AD: 0x181B4696D,
    0x181B46EA7: 0x181B46EB5,
    0x181B46F84: 0x181B46F98,
    0x181B47019: 0x181B4609E,
    0x181B47039: 0x181B4700E,
    0x181B47040: 0x181B4613A,
    0x181B47065: 0x181B4613A,
    0x181B470BA: 0x181B46077,
    0x181B46A8E: 0x181B46A8C,
    0x181B46AAD: 0x181B46A8C,
    0x181B46ACC: 0x181B46A8C,
    0x181B46AEB: 0x181B46A8C,
    0x181B46B03: 0x181B46A8C,
    0x181B46B22: 0x181B46A8C,
    0x181B46B3A: 0x181B46A8C,
}
# Definitions only: a unit of tools/lift_orphans.py starts with its prototypes.
FUNCTION = re.compile(r'^void L_([0-9A-Fa-f]+)\(CPU \*c\)(?!;)', re.M)
ROW = re.compile(r'^    \{ 0x([0-9A-Fa-f]+)ull, L_[0-9A-Fa-f]+ \},$', re.M)
TAIL = re.compile(r'dispatch\(c, 0x([0-9A-F]+)ull\); return;')


class EntryLifter(PreyLifter):
    """Keep deliberate traps after noreturn calls; do not enter the next arm."""

    def translate(self, instruction, labels):
        if instruction.mnemonic in ('int3', 'ud2', 'hlt'):
            return ['__builtin_trap();']
        return super().translate(instruction, labels)

    def lift_function(self, code, start, name=None):
        body = super().lift_function(code, start, name)
        insns = list(self.md.disasm(code, start))
        if insns and insns[-1].mnemonic in ('int3', 'ud2', 'hlt'):
            body = re.sub(r'    /\* extent ends mid-function: fall through \*/\n'
                          r'    dispatch\(c, 0x[0-9A-F]+ull\); return;\n', '', body)
        return body


def write_changed(path, text):
    """Preserve source mtimes on an identical replay; write LF."""
    data = text.encode('utf-8')
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def reachable_end(lifter, read_va, start, limit):
    """Trim unreachable trailing data, preserving reachable forward branches.

    Out-of-interval jumps use normal lifter tail dispatch; calls return and
    conditional jumps visit both edges. Register jumps end a block, with
    their targets enumerated separately by the audit. Never cut instructions.
    """
    pending, seen, end = [start], set(), start
    while pending:
        va = pending.pop()
        if va in seen or not start <= va < limit:
            continue
        seen.add(va)
        ins = next(lifter.md.disasm(read_va(va, 15), va, count=1), None)
        if ins is None:
            raise RuntimeError('undecodable reachable instruction at %#x' % va)
        if va + ins.size > limit:
            raise RuntimeError('entry boundary cuts instruction at %#x' % va)
        end = max(end, va + ins.size)
        mn = ins.mnemonic
        if mn in ('ret', 'retn', 'retf', 'int3', 'ud2', 'hlt'):
            continue
        if mn.startswith('j') or mn.startswith('loop'):
            if ins.operands and ins.operands[0].type == X86_OP_IMM:
                pending.append(ins.operands[0].imm)
            if mn == 'jmp':
                continue
        pending.append(va + ins.size)
    return end


def lift_repairs(lifter, read_va, existing):
    """Iterate tail closure and shortened extents to a fixed point."""
    entries = set(AUDIT_ENTRIES) | set(CLOSURE_ENTRIES)
    refs = {va: ref for va, (ref, _) in AUDIT_ENTRIES.items()}
    refs.update(CLOSURE_ENTRIES)
    while True:
        boundaries = sorted(existing | entries)
        bodies, ends = {}, {}
        for va in sorted(entries):
            slot = bisect.bisect_right(boundaries, va)
            if slot == len(boundaries):
                raise RuntimeError('no following entry for %#x' % va)
            limit = boundaries[slot]
            leaf_end = AUDIT_ENTRIES.get(va, (0, 0))[1]
            if leaf_end:
                limit = min(limit, leaf_end)
            end = reachable_end(lifter, read_va, va, limit)
            body = lifter.lift_function(read_va(va, end - va), va)
            if 'RECOMP_TODO' in body or body.startswith('/* ERROR'):
                raise RuntimeError('unsupported repair body at %#x' % va)
            bodies[va], ends[va] = body, end
        added = set()
        for va, body in bodies.items():
            for dest in (int(x, 16) for x in TAIL.findall(body)):
                if dest not in existing and dest not in entries:
                    added.add(dest)
                    refs.setdefault(dest, va)
        if not added:
            return bodies, refs, ends
        entries.update(added)


def update_dispatch(text, entries):
    needle = '#include "recomp_dispatch.h"\n\n'
    if needle not in text:
        raise RuntimeError('dispatch prelude missing')
    decls = ''.join('void L_%012X(CPU *c);\n' % va for va in sorted(entries)
                    if 'void L_%012X(CPU *c);\n' % va not in text)
    text = text.replace(needle, needle + decls, 1)
    vas = {int(x, 16) for x in ROW.findall(text)} | set(entries)
    matches = list(ROW.finditer(text))
    rows = '\n'.join('    { 0x%Xull, L_%012X },' % (va, va) for va in sorted(vas))
    text = text[:matches[0].start()] + rows + text[matches[-1].end():]
    return re.sub(r'const uint32_t recomp_dispatch_count = \d+;',
                  'const uint32_t recomp_dispatch_count = %d;' % len(vas), text)


def repair_instructions(text, lifter, read_va):
    """Same packed-cmp and lock-RMW passes, scoped to replay units."""
    import fix_packed_cmp
    import fix_lock_rmw
    lines = text.split('\n')
    for i, line in enumerate(lines):
        match = fix_packed_cmp.BROKEN.match(line)
        if match:
            va = int(match['va'], 16)
            ins = next(lifter.md.disasm(read_va(va, 16), va))
            body = lifter.sse(ins)
            if ins.mnemonic != match['mn'] or not body or len(body) != 1:
                raise RuntimeError('unexpected packed cmp at %#x' % va)
            lines[i] = match['indent'] + body[0] + ' ' + match['comment'].lstrip()
        line = lines[i]
        if fix_lock_rmw.LOCKED.search(line) and 'lock_' not in line:
            if fix_lock_rmw.canonical_stack_fence(lines, i):
                continue
            new = fix_lock_rmw.rewrite(line)
            if new is None:
                raise RuntimeError('unexpected locked form: ' + line)
            lines[i] = new
    return '\n'.join(lines)


def source_owners(generated):
    """Resolve definitions before changing any source or dispatch metadata."""
    owners, replayed = {}, set()
    for path in sorted(generated.glob('recomp_funcs_*.c')):
        text = path.read_text(encoding='utf-8')
        addresses = [int(x, 16) for x in FUNCTION.findall(text)]
        for va in addresses:
            if va in owners:
                raise RuntimeError('duplicate definition %#x: %s and %s' % (va, owners[va], path))
            owners[va] = path
        if text.startswith('/* generated by tools/lift_one_whiplash.py'):
            replayed.update(addresses)
    return owners, replayed


def plan_sources(generated, owners, functions):
    """Replace repaired bodies in their actual units after any full repack."""
    groups = {}
    missing = {}
    for va, body in functions.items():
        if va in owners:
            groups.setdefault(owners[va], {})[va] = body
        else:
            missing[va] = body
    result = {}
    for path, replacements in groups.items():
        text = path.read_text(encoding='utf-8')
        matches = list(FUNCTION.finditer(text))
        for i in range(len(matches)-1, -1, -1):
            match = matches[i]
            va = int(match[1], 16)
            if va in replacements:
                end = matches[i+1].start() if i+1 < len(matches) else len(text)
                text = text[:match.start()] + replacements[va].rstrip() + '\n\n' + text[end:]
        result[path] = text
    if missing:
        index = max((int(p.stem.rsplit('_', 1)[1]) for p in generated.glob('recomp_funcs_*.c')), default=-1) + 1
        path = generated / ('recomp_funcs_%04d.c' % index)
        result[path] = ('/* generated by tools/lift_one_whiplash.py - orphan entries */\n'
                        '#include "cpu64.h"\n#include "recomp_funcs.h"\n\n' +
                        '\n\n'.join(missing[va] for va in sorted(missing)) + '\n')
    return result


def direct_calls_in(generated, paths):
    """tools/direct_calls.py for these units only. recomp_hosted.h stays: it is part of every object's stamp."""
    import direct_calls
    direct_calls.configure('whiplash')
    header = generated / 'recomp_hosted.h'
    hosted = header.read_bytes()
    direct_calls.transform(paths=paths)
    if header.read_bytes() != hosted:
        header.write_bytes(hosted)
        print('HOSTED_HEADER kept as it was; tools/direct_calls.py --edition whiplash or a full lift renews it (every object is compiled again)')


def main():
    selected = edition('whiplash')
    dll = Path(sys.argv[1]) if len(sys.argv) > 1 else selected['dll']
    if digest(dll) != selected['sha256']:
        raise SystemExit('not the pinned Whiplash DLL: %s' % dll)
    data, base, image_size, _, sections, *_ = generate64.read_pe(dll)
    read_va = generate64.make_reader(data, base, sections)
    lifter = EntryLifter(image_size=image_size, read_va=read_va, image_base=base)
    generated = selected['generated']
    dispatch_path = generated / 'recomp_dispatch.c'
    dispatch = dispatch_path.read_text(encoding='utf-8')
    # Exclude our previous output so closure and extents cannot shrink on replay.
    owners, replayed = source_owners(generated)
    owned = set(LEGACY_ENTRIES) | set(AUDIT_ENTRIES) | set(CLOSURE_ENTRIES) | replayed
    missing_definitions = {int(x, 16) for x in ROW.findall(dispatch)} - owners.keys()
    if missing_definitions:
        raise RuntimeError('dispatch entries without source definitions: %s' % sorted(missing_definitions))
    existing = {int(x, 16) for x in ROW.findall(dispatch)} - owned
    bodies, refs, ends = lift_repairs(lifter, read_va, existing | set(LEGACY_ENTRIES))
    legacy = {va: lifter.lift_function(read_va(va, end - va), va)
              for va, end in LEGACY_ENTRIES.items()}
    all_entries = set(legacy) | set(bodies)
    functions = dict(legacy)
    functions.update(bodies)
    functions = {va: repair_instructions(body, lifter, read_va) for va, body in functions.items()}
    planned = plan_sources(generated, owners, functions)
    write_changed(dispatch_path, update_dispatch(dispatch, all_entries))
    # Shared declarations are needed by direct_calls and both compiled shapes.
    header = generated / 'recomp_funcs.h'
    text = header.read_text(encoding='utf-8')
    decls = ''.join('void L_%012X(CPU *c);\n' % va for va in sorted(all_entries)
                    if 'void L_%012X(CPU *c);' % va not in text)
    if decls:
        pos = text.rfind('#endif')
        if pos < 0:
            if '#pragma once' not in text:
                raise RuntimeError('function header guard missing')
            pos = len(text)
        text = text[:pos] + decls + text[pos:]
    text = re.sub(r'/\* \d+ recompiled functions \*/',
                  '/* %d recompiled functions */' % text.count('(CPU *c);'), text)
    write_changed(header, text)
    paths = []
    for path, text in planned.items():
        write_changed(path, text)
        paths.append(path)
        print('LIFT', path.name)
    orphans = selected['orphans']
    text = orphans.read_text(encoding='utf-8')
    known = {int(line.split()[0], 16) for line in text.splitlines()
             if line.strip() and not line.startswith('#')}
    extra = ''.join('0x%X 0x%X\n' % (va, refs[va]) for va in sorted(set(bodies) - known))
    if extra:
        write_changed(orphans, text.rstrip('\n') + '\n' + extra)
    direct_calls_in(generated, paths)
    import fix_spin_acquire
    fix_spin_acquire.repair_tree(generated, 'whiplash', paths=paths)
    import fix_list_growth
    fix_list_growth.repair_tree(generated, 'whiplash')
    import fix_view_lists
    fix_view_lists.repair_tree(generated, 'whiplash')
    import fix_mesh_list_lock
    fix_mesh_list_lock.repair_tree(generated, 'whiplash')
    import fix_zero_stride_guard
    fix_zero_stride_guard.repair_tree(generated, 'whiplash', paths=paths)
    import fix_pmaddwd
    fix_pmaddwd.repair_tree(generated, paths=paths)
    import localflags
    localflags.configure('whiplash')
    localflags.noescape_header()
    for path in paths:
        name, stats = localflags.one(path, restrict=True)
        print('LOCALFLAGS_RESTRICT', name, stats)
    print('AUDIT_REPAIRS high=10 alternate=108 closure=%d' % (len(bodies) - len(AUDIT_ENTRIES)))


if __name__ == '__main__':
    main()
