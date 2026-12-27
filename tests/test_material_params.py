"""Kernel MATPARAM (android/host/prey_material_params.inc) against the lifted code of both editions: the two leaf functions
alone and inside their caller 0x180EEE400, which fills one register of a material's constant buffer."""
import re
import shutil
import subprocess
import sys

import pytest

from test_pak_fast import BODY, CALLS, EDITIONS, ROOT

sys.path.insert(0, str(ROOT / 'tools'))
PLACES = {
    'base': dict(caller=0x180EEE400, name=0x1810561C0, find=0x181044440, sprintf=0x180159900, strstr=0x181B9AE74,
                 memcpy=0x181B9AE56, alloc=0x1800A8B30, free=0x1800A8B20, expression=0x180EEE620, after=0x181044580),
    'whiplash': dict(caller=0x180F11DF0, name=0x181079920, find=0x1810678D0, sprintf=0x180172AC0, strstr=0x181CCA034,
                     memcpy=0x181CCA016, alloc=0x1800C1C90, free=0x1800C1C80, expression=0x180F12010, after=0x181067A10),
}
STUBS = ('sprintf', 'strstr', 'memcpy', 'alloc', 'free')


class Lifted:
    """Bodies by address; the units are in address order, so a look at the first function of each is enough."""
    def __init__(self, folder):
        self.files = sorted(folder.glob('recomp_funcs_[0-9]*.c'))
        self.first, self.bodies = {}, {}

    def start(self, i):
        if i not in self.first:
            with open(self.files[i], encoding='utf-8') as f:
                self.first[i] = next((int(m[1], 16) for m in (re.match(r'void L_([0-9A-F]{12})\(CPU \*(?:restrict )?c\)$', l) for l in f) if m), 1 << 60)
        return self.first[i]

    def body(self, va):
        low, high = 0, len(self.files)
        while high - low > 1:
            middle = (low + high) // 2
            low, high = (middle, high) if self.start(middle) <= va else (low, middle)
        if low not in self.bodies:
            self.bodies[low] = {int(m[1], 16): m[2] for m in BODY.finditer(self.files[low].read_text(encoding='utf-8'))}
        return self.bodies[low].get(va)


def oracle(edition, places, out):
    import localflags
    lifted, bodies, missing = Lifted(ROOT / edition['src']), {}, {places['expression'], places['after']}  # "(a*b)" defaults; the function behind the jump table
    stubs, todo = {places[n]: n for n in STUBS}, [places['caller'], places['name'], places['find']]
    while todo:
        va = todo.pop()
        if va in bodies or va in stubs or va in missing:
            continue
        body = lifted.body(va)
        if body is None:
            missing.add(va)
            continue
        bodies[va] = body
        todo += [int(a or b, 16) for a, b in CALLS.findall(body)]
    leaves = {places['name']: 0, places['find']: 1}
    text = ['#include "cpu64.h"', '#include <stdio.h>', '#include <inttypes.h>']
    text += [f'void L_{a:012X}(CPU *);' for a in sorted(bodies.keys() | stubs.keys() | missing)]
    text += ['#include "localflags64.h"', localflags.RESTRICT_AFTER,
             'static void unexpected(uint64_t va) { fprintf(stderr, "UNEXPECTED_ORACLE_CALL %" PRIx64 "\\n", va); abort(); }',
             '#include "instructions/cpu64_control.h"', '#include "instructions/cpu64_instructions.h"',
             'void guest_unsupported(uint64_t va, const char *t) { (void)t; unexpected(va); }',
             'void guest_unsupported_cpu(CPU *c, uint64_t va, const char *t) { (void)c; (void)t; unexpected(va); }',
             'void test_leaf(CPU *c, unsigned kind); void oracle_stricmp(CPU *c);']
    text += [f'void oracle_{n}(CPU *c); void L_{a:012X}(CPU *c) {{ oracle_{n}(c); }}' for a, n in stubs.items()]
    text += [f'void L_{a:012X}(CPU *c) {{ (void)c; unexpected(0x{a:X}ull); }}' for a in sorted(missing)]
    text += [f'void {"lifted" if a in leaves else "L"}_{a:012X}(CPU *restrict c) {{\n{b}\n}}' for a, b in sorted(bodies.items())]
    text += [f'void L_{a:012X}(CPU *c) {{ test_leaf(c, {k}); }}' for a, k in leaves.items()]
    text += ['void (*oracle_lookup(uint64_t va))(CPU *) { switch (va) {']
    text += [f'case 0x{a:X}ull: return {"lifted" if a in leaves else "L"}_{a:012X};' for a in sorted(bodies)]
    text += ['case 0x1000: return oracle_stricmp;', 'default: unexpected(va); return NULL; } }', 'int64_t g_image_delta;',
             'void dispatch(CPU *c, uint64_t va) { oracle_lookup(va)(c); }',
             'void dispatch_jmp(CPU *c, uint64_t va) { dispatch(c, va); }',
             'void dispatch_site(CPU *c, uint64_t va, uint64_t *site) { (void)site; dispatch(c, va); }']
    (out / 'oracle.c').write_text('\n'.join(text) + '\n', encoding='utf-8')


@pytest.mark.parametrize('name', list(EDITIONS))
def test_kernel_matches_lifted_code(name, tmp_path, monkeypatch):
    import test_pak_fast
    edition, places, zig = EDITIONS[name], PLACES[name], shutil.which('zig')
    if not zig or not edition['dll'].exists() or not (ROOT / edition['src']).is_dir():
        pytest.skip('zig, game DLL or lifted sources missing')
    monkeypatch.setattr(test_pak_fast, 'IMPORTS', (b'_stricmp',))
    (tmp_path / 'image.bin').write_bytes(test_pak_fast.mapped(edition['dll']))
    oracle(edition, places, tmp_path)
    exe = tmp_path / 'material.exe'
    built = subprocess.run([zig, 'cc', '-std=gnu11', '-O2', '-w', '-fno-strict-aliasing', '-fwrapv', '-fno-sanitize=undefined',
                            f'-DHOT_VA(b,m)={"(m)" if name == "whiplash" else "(b)"}', f'-DCALLER_VA=0x{places["caller"]:X}ull',
                            '-I', str(ROOT / 'native/runtime64'), '-I', str(ROOT / 'android/host'),
                            str(ROOT / 'tests/test_material_params.c'), str(tmp_path / 'oracle.c'), '-o', str(exe)],
                           capture_output=True, text=True)
    assert not built.returncode, built.stderr[-4000:]
    done = subprocess.run([str(exe), str(tmp_path / 'image.bin')], capture_output=True, text=True, timeout=600)
    print(done.stdout[-3000:], done.stderr[-2000:])
    assert not done.returncode and 'MATERIAL_OK' in done.stdout, done.stdout[-2000:] + done.stderr[-2000:]
    assert done.stderr.count('PREY_NATIVE_SELF_TEST kernel=MATPARAM') == 2 and done.stderr.count(' cases=256 PASS') == 2


def test_addresses_are_hooked():
    rows = re.findall(r'PREY_HOT_ENTRY\((\d+), ([0-9A-F]+), ([0-9A-F]+)\)', (ROOT / 'android/editions/native_hot_addresses.inc').read_text())
    for kind, key in (('12', 'name'), ('13', 'find')):
        assert (kind, f'{PLACES["base"][key]:012X}', f'{PLACES["whiplash"][key]:012X}') in rows
