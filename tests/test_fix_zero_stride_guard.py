"""Address-keyed zero-stride guard. Synthetic units only; no production trees."""
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import fix_zero_stride_guard as guard


def _unit(load, div_a, div_b, restrict=False):
    flags = 'lf_flags_sub(&lf, ' if restrict else 'flags_sub(c, '
    close = ')' if restrict else ')'
    # flags_sub(c, X) vs lf_flags_sub(&lf, X): the div/load lines stay plain.
    return (
        '#include "cpu64.h"\n'
        '#include "recomp_funcs.h"\n'
        '\n'
        'void L_000180ECAA90(CPU *%sc)\n'
        '{\n'
        '    SET32(c->r11, rd32((c->rax + c->r8*1 + 0x74ull)));           /* %s: mov r11d, dword ptr [rax + r8 + 0x74] */\n'
        '    guest_divide(c, (uint64_t)(R32(c->r11)), 4, 0, 0x%sull); /* %s: div r11d */\n'
        '    guest_divide(c, (uint64_t)(R32(c->r11)), 4, 0, 0x%sull); /* %s: div r11d */\n'
        '    c->rsp += 8; return;\n'
        '}\n'
    ) % ('restrict ' if restrict else '', load, div_a, div_a, div_b, div_b), flags, close


def test_inserts_once_per_edition():
    for edition, site in guard.SITES.items():
        text, _, _ = _unit(site['load'], *site['divs'])
        out, n = guard.transform(text, edition)
        assert n == 1
        assert out.count('fx20-zero-stride %s' % site['load']) == 1
        assert out.count('rd32_acq(') == 1
        assert 'extern void prey_zero_stride_note(uint64_t site);' in out
        assert 'prey_zero_stride_note(0x%sull)' % site['load'] in out
        assert '#include "spin/cpu64_spin.h"' in out
        assert out.count('guest_divide(') == 2
        again, n2 = guard.transform(out, edition)
        assert n2 == 0
        assert again == out


def _old_guard(addr):
    return (
        '    if (R32(c->r11) == 0) { /* fx20-zero-stride %s */\n'
        '        SET32(c->r11, rd32_acq((c->rax + c->r8*1 + 0x74ull))); /* fx20 re-read acquire; no yield */\n'
        '        if (R32(c->r11) == 0) {\n'
        '            SET64(c->rcx, rd64((c->rsp + 0x28ull)));\n'
        '            SET64(c->rbx, rd64((c->rsp + 0x8ull)));\n'
        '            wr64((c->rcx), (uint64_t)(0ull));\n'
        '            wr32((c->rcx + 0x8ull), (uint32_t)(0u));\n'
        '            wr32((c->rcx + 0xCull), (uint32_t)(0u));\n'
        '            c->rsp += 8; return;\n'
        '        }\n'
        '    }\n'
    ) % addr


def test_upgrades_bd33_guard_both_editions():
    for edition, site in guard.SITES.items():
        text, _, _ = _unit(site['load'], *site['divs'], restrict=(edition == 'base'))
        load_line = [ln for ln in text.splitlines(keepends=True) if site['load'] in ln][0]
        old = text.replace(load_line, load_line + _old_guard(site['load']), 1)
        old = old.replace('#include "cpu64.h"\n', '#include "cpu64.h"\n#include "spin/cpu64_spin.h"\n', 1)
        assert 'prey_zero_stride_note' not in old
        out, n = guard.transform(old, edition)
        assert n == 1
        assert out.count('extern void prey_zero_stride_note(uint64_t site);') == 1
        assert out.count('prey_zero_stride_note(0x%sull)' % site['load']) == 1
        assert out.count('fx20-zero-stride') == 1
        assert out.count('#include "spin/cpu64_spin.h"') == 1
        again, n2 = guard.transform(out, edition)
        assert n2 == 0
        assert again == out


def test_restricted_shape():
    site = guard.SITES['base']
    text, _, _ = _unit(site['load'], *site['divs'], restrict=True)
    out, n = guard.transform(text, 'base')
    assert n == 1
    assert 'CPU *restrict c' in out
    assert 'rd32_acq(' in out


def test_refuses_missing_duplicate_and_mismatch():
    site = guard.SITES['whiplash']
    text, _, _ = _unit(site['load'], *site['divs'])
    with pytest.raises(ValueError, match='found 0 times'):
        guard.transform(text, 'base')
    with pytest.raises(ValueError, match='found 2 times'):
        guard.transform(text + text, 'whiplash')
    broken = text.replace('div r11d', 'div r11d ', 1)
    # asm text after the address must match exactly; a trailing space fails the div? 
    # div check only counts the comment address. Mismatch the load asm instead.
    bad = text.replace('mov r11d, dword ptr [rax + r8 + 0x74]', 'mov r11d, eax')
    with pytest.raises(ValueError, match='instruction mismatch'):
        guard.transform(bad, 'whiplash')
    nodiv = text.replace('/* %s:' % site['divs'][1], '/* %s:' % ('0' * 12), 1)
    with pytest.raises(ValueError, match='div'):
        guard.transform(nodiv, 'whiplash')
    _ = broken


def test_tree_requires_one_site(tmp_path):
    site = guard.SITES['base']
    text, _, _ = _unit(site['load'], *site['divs'])
    path = tmp_path / 'recomp_funcs_0269.c'
    path.write_text(text, encoding='utf-8')
    units, n = guard.repair_tree(tmp_path, 'base', check=True)
    assert (units, n) == (1, 1)
    assert 'fx20-zero-stride' not in path.read_text(encoding='utf-8')
    guard.repair_tree(tmp_path, 'base', check=False)
    units, n = guard.repair_tree(tmp_path, 'base', check=False)
    assert (units, n) == (0, 0)
    (tmp_path / 'recomp_funcs_0270.c').write_text(text, encoding='utf-8')
    with pytest.raises(ValueError, match='found 2 times'):
        guard.repair_tree(tmp_path, 'base')
