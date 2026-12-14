"""Reproduce the audited native hot kernels from owner-supplied canonical lifts.

This never relifts or edits generated/ or production objects. Run explicitly with
--write to refresh the checked-in include; the ordinary tests only compare it.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from edition_match import Image, DEFAULT_MC


def generate():
    base, moon = Image(ROOT / 'build/ida/PreyDll.dll'), Image(DEFAULT_MC)
    pairs = {int(r['base_va'], 16): int(r['whiplash_va'], 16)
             for r in json.loads((ROOT / 'build/edition/function_map.json').read_text())['functions']}
    reverse = {b: a for a, b in pairs.items()}
    # Callback is an orphan entry inside padding following a .pdata function.
    pairs[0x180661020] = 0x18067C220
    u, v = base.instructions(0x180661020,0x18066102b), moon.instructions(0x18067C220,0x18067C22b)
    assert [r[1] for r in u] == [r[1] for r in v]
    groups_mc = {
        'span': [0x1806542F0, 0x18065438A, 0x180654796],
        'voxel': [0x18067CCE0, 0x18067CE5E, 0x18067DA6D],
        'dsp': [0x181BF10B0, 0x181BF11F7, 0x181BF166F],
        'dsp_wrapper': [0x181BF0770],
    }
    groups = {k: [reverse[a] for a in v] for k, v in groups_mc.items()}
    bodies = {}
    for unit in ('0128', '0130', '0547'):
        source = (ROOT / f'generated/preydll/recomp_funcs_{unit}.c').read_text()
        bodies.update({int(m[1], 16): m[2] for m in re.finditer(
            r'void L_([0-9A-F]{12})\(CPU \*c\)\n\{\n(.*?)\n\}', source, re.S)})
    address_map = dict(pairs)
    evidence = []
    for name, entries in groups.items():
        for a in entries:
            b = pairs[a]
            x, y = base.instructions(a), moon.instructions(b)
            assert len(x) == len(y), (hex(a), hex(b))
            for u, v in zip(x, y):
                # Mask only relocation operands, then compare every opcode and
                # non-address operand (including structure/frame offsets).
                assert u[1] == v[1], (hex(u[0]), u[4], v[4])
                assert len(u[2]) == len(v[2])
                address_map[u[0]] = v[0]
                for p, q in zip(u[2], v[2]):
                    address_map[p] = q
                    if base.string(p) or moon.string(q):
                        assert base.string(p) == moon.string(q)
                    elif not (base.section(p).Characteristics & 0x20000000):
                        assert base.bytes(p,16) == moon.bytes(q,16), (hex(p),hex(q))
            evidence.append({'name': name, 'base': hex(a), 'whiplash': hex(b), 'instructions': len(x)})
    external = set()
    chunks = []
    for name, entries in groups.items():
        lines = []
        for a in entries:
            lines += [f'L_{a:012X}:;'] + bodies[a].splitlines()
        body = '\n'.join(lines)
        # Drop unreachable padding/fall-through after a real ret. Canonical
        # lifts include padding and the next function at some extent ends.
        for a in entries:
            assert a in bodies
        def tail(m):
            a = int(m[1], 16)
            if a in entries:
                return f'goto L_{a:012X};'
            return m[0]
        body = re.sub(r'L_([0-9A-F]{12})\(c\); return;', tail, body)
        def call(m):
            a = int(m[1], 16)
            if a == groups['span'][0]: return 'hot_span(c)'
            if a == groups['dsp'][0]: return 'hot_dsp(c)'
            external.add(a)
            return f'hot_raw(HOT_EXTERNAL_{a:X})(c)'
        body = re.sub(r'L_([0-9A-F]{12})\(c\)', call, body)
        def address(m):
            a = int(m[1], 16)
            assert a in address_map, hex(a)
            return f'HOT_VA(0x{a:X}ull, 0x{address_map[a]:X}ull)'
        # Only constants that are real guest addresses, not integer masks.
        body = re.sub(r'0x(18[0-9A-Fa-f]{7})ull', address, body)
        body = re.sub(r'GVA\(0x([0-9A-Fa-f]+)\)',
                      lambda m: 'GVA(' + address(m) + ')', body)
        body = re.sub(r'HOT_EXTERNAL_([0-9A-F]+)',
                      lambda m: f'HOT_VA(0x{int(m[1],16):X}ull, 0x{pairs[int(m[1],16)]:X}ull)', body)
        body = body.replace('guest_addss(', 'hot_addss(').replace('guest_mulss(', 'hot_mulss(')
        # The private CPU is unobservable by guest loads/stores. In contrast to
        # restrict-lift units these are ordinary, non-volatile memory accesses.
        body = body.replace('c->rsp += 8; return;', 'c->rsp += 8; goto hot_done;')
        body = body.replace('c->', 'p->').replace('(c,', '(p,').replace('(c)', '(p)')
        # Flags are not Win64 outputs. Keep them private across the flattened
        # .pdata extents, just as localflags does, so dead parity/overflow work
        # disappears instead of escaping through the CPU at every comparison.
        import localflags
        for flag in localflags.FLAGS:
            body = body.replace('p->'+flag, 'lf.'+flag)
        for helper in localflags.FLAG_ONLY:
            body = body.replace(helper+'(p,', 'lf_'+helper+'(&lf,')
        body = re.sub(r'(hot_raw\([^\n]+?\)\(p\);|hot_span\(p\);|hot_dsp\(p\);)', r'\1 LF_RELOAD(p);', body)
        if name == 'voxel':
            label = next(a for a,b in address_map.items() if b == 0x18067D820)
            marker = f'L_{label:012X}:'
            assert body.count(marker) == 1
            body = body.replace(marker, marker + f'\n#ifdef __aarch64__\n    if (hot_reject4(p)) goto L_{label:012X};\n#endif')
        prefix = f'static void hot_{name}(CPU *guest) {{\n    CPU state = *guest;\n    CPU *restrict p = &state;\n    LF_DECL(p);\n'
        suffix = '\nhot_done:\n    *guest = state;\n}\n'
        if name == 'span':
            # Inline the span walk into the voxelizer. Its no-allocation paths
            # then share the caller's scalarized CPU, with no 448-byte copies.
            prefix = 'static inline __attribute__((always_inline)) void hot_span(CPU *restrict p) {\n    LF_DECL(p);\n'
            suffix = '\nhot_done:\n    return;\n}\n'
        if name == 'dsp':
            # The leaf has no calls; isolate its compiler-generated spills so
            # LLVM can promote filter coefficients/history out of the loop.
            prefix += '''    const uint64_t top = guest->rsp;
    const uint64_t low = top - 0x1f8u;
    const uint64_t bytes = (uint64_t)(uint32_t)guest->r9 * 4u;
    if (hot_overlap(low, 0x220u, guest->rcx, 0x158u) ||
        hot_overlap(low, 0x220u, guest->rdx, bytes) ||
        hot_overlap(low, 0x220u, guest->r8, bytes)) {
        hot_raw(HOT_DSP_ENTRY)(guest); return;
    }
    _Alignas(16) unsigned char frame[0x220];
    memcpy(frame, (void *)(uintptr_t)low, sizeof frame);
    p->rsp = (uintptr_t)frame + 0x1f8u;
'''
            suffix = '''
hot_done:
    memcpy((void *)(uintptr_t)low, frame, sizeof frame);
    state.rsp = top + 8u;
    state.r11 = top - 8u;
    *guest = state;
}
'''
        chunks.append(prefix + body + suffix)
    entries = {name: va[0] for name, va in groups.items()}
    external |= set(entries.values())
    external.add(0x180661020)
    header = '''/* Reproduced by tests/hot1_codegen.py --write. Audited opcode-for-opcode
 * in both editions; keep guest operation order, NaN handling and stack writes.
 * Local CPU state removes aliasing with job buffers. DSP additionally promotes
 * its private, call-free spill frame. No work is deferred or discarded. */
'''
    header += '\n'.join(f'#define HOT_{name.upper()}_ENTRY HOT_VA(0x{a:X}ull, 0x{pairs[a]:X}ull)' for name, a in entries.items()) + '\n'
    header += '#define HOT_NAV_JOB_ENTRY HOT_VA(0x180661020ull, 0x18067C220ull)\n'
    header += '#ifdef PREY_NATIVE_BASE\n'
    header += '\n'.join(f'extern void L_{a:012X}(CPU *);' for a in sorted(external)) + '\n'
    wrapped = set(entries.values()) | {0x180661020}
    header += '\n'.join(f'extern void __real_L_{a:012X}(CPU *) __attribute__((weak));' for a in sorted(wrapped)) + '\n'
    header += 'static PreyGuestFn hot_raw(uint64_t va) {\n    switch (va) {\n'
    header += '\n'.join(f'    case 0x{a:X}ull: return ' +
                        (f'__real_L_{a:012X} ? __real_L_{a:012X} : ' if a in wrapped else '') +
                        f'L_{a:012X};' for a in sorted(external))
    header += '\n    default: abort();\n    }\n}\n#else\nstatic PreyGuestFn hot_raw(uint64_t va) { return prey_edition()->lookup_original(va); }\n#endif\n'
    return header + '\n'.join(chunks), evidence


if __name__ == '__main__':
    source, evidence = generate()
    dest = ROOT / 'android/host/prey_native_hot_kernels.inc'
    if '--write' in sys.argv:
        dest.write_text(source, encoding='utf-8', newline='\n')
        (ROOT / 'build/ak/hot1-check/opcode-proof.json').write_text(json.dumps(evidence, indent=2) + '\n')
    else:
        assert dest.read_text() == source
    print('HOT1_CODEGEN_OK', sum(r['instructions'] for r in evidence), 'instructions')
