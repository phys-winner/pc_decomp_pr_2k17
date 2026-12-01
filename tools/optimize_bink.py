"""Prepare the Bink codec blocks for the Android build, preserving DLL API hooks."""
import re
from pathlib import Path

from localflags import RESTRICT_AFTER, RESTRICT_PRELUDE


def local_leaf(match):
    name, body = match.groups()
    if not 0x1B000FC00 <= int(name[2:], 16) < 0x1B002BE00:
        return match[0]
    # Leaf blocks only. Keep the CPU visible to callbacks, indirect branches,
    # diagnostics and fault handlers everywhere else.
    if 'c->xmm[' not in body or re.search(r'dispatch|RECOMP_TODO|L_[0-9A-F]+\(c\)|guest_unsupported', body):
        return match[0]
    # Materialize just the XMM registers. Arithmetic, flags, memory accesses
    # and every register at the block exit still match the lifted body.
    if re.search(r'\bc\s*[,)]', re.sub(r'(?:flags_\w+|op_\w+|push64|pop64)\(c\b', '(', body)):
        return match[0]
    regs = sorted(set(map(int, re.findall(r'c->xmm\[(\d+)\]', body))))
    init = ''.join(f'    XMM x{i} = c->xmm[{i}];\n' for i in regs)
    store = ' '.join(f'c->xmm[{i}] = x{i};' for i in regs)
    body = re.sub(r'c->xmm\[(\d+)\]', r'x\1', body)
    body = body.replace('return;', '{ ' + store + ' return; }')
    return f'void {name}(CPU *c)\n{{\n' + init + body + '\n}'


# Integer SIMD in the pinned DLL's hot video filters. Inputs come from the
# already-lifted operand expression (including the original memory address).
NEON_HEADER = """
#include <arm_neon.h>
typedef union {
    XMM x;
    uint8x16_t u8;
    uint16x8_t u16;
    int16x8_t s16;
    uint32x4_t u32;
    uint64x2_t u64;
} BinkVec;
extern unsigned prey_bink_neon_mask;
"""

FILTERS = [
    0x101F0, 0x11040, 0x109B0, 0x11910, 0x14620, 0x147C0, 0x11430,
    0x107A0, 0x10F80, 0x14940, 0x14CCE, 0x0F8B0, 0x0FD50, 0x17B80, 0x17E00,
    0x10D10, 0x15690,
]

BINOPS = {
    'paddw': ('u16', 'vaddq_u16'), 'psubw': ('u16', 'vsubq_u16'),
    'pmaxsw': ('s16', 'vmaxq_s16'), 'pminsw': ('s16', 'vminq_s16'),
    'pavgw': ('u16', 'vrhaddq_u16'), 'pavgb': ('u8', 'vrhaddq_u8'),
    'pmullw': ('u16', 'vmulq_u16'), 'pand': ('u8', 'vandq_u8'),
    'por': ('u8', 'vorrq_u8'), 'pxor': ('u8', 'veorq_u8'),
}
for order, part in [('l', '1'), ('h', '2')]:
    for suffix, width in [('bw', '8'), ('wd', '16'), ('dq', '32'), ('qdq', '64')]:
        BINOPS['punpck' + order + suffix] = ('u' + width, 'vzip' + part + 'q_u' + width)


def neon_line(line):
    ins = re.search(r'/\* [0-9A-F]+: (\w+) xmm(\d+), (.*?) \*/', line)
    if not ins:
        return line
    op, reg, operand = ins.groups()
    dest = f'c->xmm[{reg}]'
    src = re.search(r'\b_s = ([^;]+);', line)
    imm = re.search(r'(?:^|, )(0x[0-9a-f]+|[0-9]+)$', operand)
    n = int(imm[1], 0) if imm else None
    d = f'((BinkVec){{.x={dest}}})'
    s = f'((BinkVec){{.x={src[1]}}})' if src else ''
    if op in BINOPS and src:
        field, fn = BINOPS[op]
        value = f'{fn}({d}.{field}, {s}.{field})'
    elif op == 'pmulhw' and src:
        field = 's16'
        value = (f'vcombine_s16(vshrn_n_s32(vmull_s16(vget_low_s16({d}.s16), '
                 f'vget_low_s16({s}.s16)), 16), vshrn_n_s32(vmull_high_s16({d}.s16, {s}.s16), 16))')
        # Both halves use the same source. Keep a single guest memory load.
        if not (src[1].startswith('c->xmm[') or src[1] == 'input'):
            return line
    elif op == 'packuswb' and src:
        field = 'u8'
        value = f'vcombine_u8(vqmovun_s16({d}.s16), vqmovun_s16({s}.s16))'
    elif op == 'pcmpgtw' and src:
        field, value = 'u16', f'vcgtq_s16({d}.s16, {s}.s16)'
    elif op == 'pandn' and src:
        field, value = 'u8', f'vbicq_u8({s}.u8, {d}.u8)'
    elif op in ('psllw', 'psrlw', 'psraw') and n is not None and 0 < n < 16:
        field = 's16' if op == 'psraw' else 'u16'
        fn = 'vshlq_n' if op == 'psllw' else 'vshrq_n'
        value = f'{fn}_{field}({d}.{field}, {n})'
    elif op == 'psrldq' and n is not None and 0 < n < 16:
        field, value = 'u8', f'vextq_u8({d}.u8, vdupq_n_u8(0), {n})'
    elif op == 'pshufd' and src and n is not None:
        field = 'u32'
        lanes = ', '.join(str((n >> i) & 3) for i in (0, 2, 4, 6))
        # Bind the source once even for a lifted memory operand.
        return f'    {{ BinkVec v = {{.x={src[1]}}}; {dest} = ((BinkVec){{.u32=__builtin_shufflevector(v.u32,v.u32,{lanes})}}).x; }}'
    else:
        return line
    return f'    {dest} = ((BinkVec){{.{field}={value}}}).x;'


def record_test(line, offset, tests):
    # Normalize the *lifted* instruction to two independent test registers.
    # This preserves the lifter's scalar reference including rounding and saturation.
    code, comment = line.split('/*', 1)
    ins = re.search(r': (\w+) xmm(\d+), (.*?) \*/', comment)
    opcode, dst, operands = ins.groups()
    src = re.search(r'\b_s = ([^;]+);', code)
    if src:
        code = code.replace('_s = ' + src[1] + ';', '_s = input;', 1)
    code = code.replace(f'c->xmm[{dst}]', 'c->xmm[0]')
    normal = code + f'/* 0000: {opcode} xmm0, {operands} */'
    fast = neon_line(normal)
    key = (code.strip(), fast)
    tests[key] = tests.get(key, 0) | (1 << FILTERS.index(offset))


def filter_test_source(tests):
    addresses = ', '.join(hex(0x1B0000000 + off) + 'ull' for off in FILTERS)
    lines = ['#include "cpu64.h"', NEON_HEADER,
             'const uint64_t prey_bink_filter_va[] = {' + addresses + ', 0};',
             'unsigned prey_bink_test_filters(void) {', '    CPU cpu = {0}, *c = &cpu;',
             '    uint32_t seed = 0x7183d65bu;', '    unsigned failed = 0;',
             '    for (unsigned i = 0; i < 128; ++i) {', '        XMM left, input, expected;',
             '        for (unsigned j = 0; j < 16; ++j) {',
             '            seed = 1664525u * seed + 1013904223u;',
             '            left.u8[j] = i < 3 ? (i == 0 ? 0 : i == 1 ? 255 : 128) : seed >> 24;',
             '            seed = 1664525u * seed + 1013904223u;',
             '            input.u8[j] = i < 3 ? 255 - left.u8[j] : seed >> 24;', '        }']
    active = 0
    for (reference, fast), mask in tests.items():
        active |= mask
        lines.extend(['        {', '            c->xmm[0] = left;', reference,
                      '            expected = c->xmm[0];', '            c->xmm[0] = left;', fast,
                      f'            if (memcmp(&expected, &c->xmm[0], 16)) failed |= {mask}u;', '        }'])
    lines.extend(['    }', f'    return {active}u & ~failed;', '}'])
    return '\n'.join(lines) + '\n'


def filter_variants(match, tests):
    name, body = match.groups()
    offset = int(name[2:], 16) - 0x1B0000000
    if offset not in FILTERS:
        return match[0]
    lines = []
    for line in body.splitlines():
        translated = neon_line(line)
        if translated != line:
            record_test(line, offset, tests)
        lines.append(translated)
    fast = '\n'.join(lines)
    if fast == body:
        return match[0]
    # The fallback and optimized versions have the same guest register ABI.
    # Restrict no-call leaf XMM state to locals only in the fast version.
    accelerated = local_leaf(re.match(r'void (\w+)\(CPU \*c\)\n\{\n(.*)\n\}', f'void {name}(CPU *c)\n{{\n{fast}\n}}', re.S))
    accelerated = accelerated.replace('void ' + name + '(', 'static void fast_' + name + '(', 1)
    original = match[0].replace('void ' + name + '(', 'static void ref_' + name + '(', 1)
    return (original + '\n' + accelerated + f'\nvoid {name}(CPU *c)\n{{\n'
            f'    if (prey_bink_neon_mask & (1u << {FILTERS.index(offset)})) fast_{name}(c);\n'
            f'    else ref_{name}(c);\n}}')


def prepare_bink(source: Path, output: Path):
    output.mkdir(parents=True, exist_ok=True)
    header = (source / "bink_funcs.h").read_text(encoding="utf-8")
    entries = set(re.findall(r"void (L_[0-9A-F]+)\(", header))
    targets = {int(name[2:], 16): name for name in entries}
    # This interval contains only the pinned DLL's internal codec routines.
    # Bink's exports, decoder completion hook and CRT still use host dispatch.
    def direct(match):
        address = int(match[1], 16)
        if 0x1B000F000 <= address < 0x1B0036000 and address in targets:
            return targets[address] + "(c)"
        return match[0]

    tests = {}
    for src in sorted(source.glob("*.c")):
        if not src.name.startswith("recomp_funcs_"):
            yield src
            continue
        data = src.read_text(encoding="utf-8")
        data = re.sub(r"void (L_[0-9A-F]+)\(CPU \*c\)\n\{\n(.*?)\n\}", lambda m: filter_variants(m, tests), data, flags=re.S)
        data = re.sub(r"dispatch\(c, 0x([0-9A-F]+)ull\)", direct, data)
        data = data.replace('#include "cpu64.h"', RESTRICT_PRELUDE + '\n#include "cpu64.h"')
        data = data.replace("dispatch(c, _ct)", "prey_bink_indirect(c, _ct)")
        declarations = "void prey_bink_indirect(CPU *c CPU_NOESCAPE, uint64_t target);\n" + header.replace('(CPU *c);', '(CPU *c CPU_NOESCAPE);')
        data = data.replace('#include "bink_funcs.h"', declarations.replace('#pragma once', '') + '\n' + NEON_HEADER + RESTRICT_AFTER)
        data = re.sub(r'(void L_[0-9A-F]+)\(CPU \*c\)\n\{', r'\1(CPU *restrict c)\n{', data)
        dst = output / src.name
        content = data.encode("utf-8")
        if not dst.exists() or dst.read_bytes() != content:
            dst.write_bytes(content)
        yield dst
    test_unit = output / 'recomp_filter_test.c'
    test_unit.write_text(filter_test_source(tests), encoding='utf-8')
    yield test_unit
