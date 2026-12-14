"""Edition isolation and reversible configuration; no game outputs are written."""
import re
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import direct_calls
import fix_lock_rmw
import lift_prey
import localflags
from prey_editions import edition


def test_pdata_catalogs_are_generated_and_name_a_missing_dll(monkeypatch, tmp_path):
    import prey_editions
    assert edition()['catalog'] == prey_editions.GENERATED_CONFIG / 'PreyDll.pdata.functions.txt'
    assert edition('whiplash')['catalog'].parent == prey_editions.GENERATED_CONFIG
    assert edition()['orphans'] == prey_editions.ROOT / 'config' / 'PreyDll.orphan_entries.txt'
    missing = tmp_path / 'PreyDll.dll'
    catalog = tmp_path / 'missing.pdata.functions.txt'

    def fake(name='base'):
        return dict(name=name, dll=missing, catalog=catalog)

    monkeypatch.setattr(prey_editions, 'edition', fake)
    with pytest.raises(SystemExit, match=re.escape(str(missing))):
        prey_editions.ensure_pdata('base')


def test_extra_lift_names_a_missing_dll(monkeypatch, tmp_path):
    import lift_extras
    monkeypatch.setattr(lift_extras, 'OLD_OUT', tmp_path / 'absent.c')
    monkeypatch.setattr(lift_extras, 'OUT', tmp_path / 'prey_extra_lifted.c')
    monkeypatch.setattr(lift_prey, 'DEFAULT_DLL', tmp_path / 'PreyDll.dll')
    with pytest.raises(SystemExit, match='PreyDll.dll absent'):
        lift_extras.ensure()


def test_edition_paths_are_disjoint():
    base, dlc = edition(), edition('whiplash')
    for key in ('dll', 'sha256', 'generated', 'catalog', 'orphans', 'restricted'):
        assert base[key] != dlc[key]
    assert base['generated'].name == 'preydll'
    assert dlc['restricted'].parts[-3:] == ('build', 'whiplash-localflags-r', 'src')


def test_whiplash_rejects_base_hash_before_writing(monkeypatch, tmp_path):
    monkeypatch.setattr(lift_prey, 'digest', lambda _: edition()['sha256'])
    with pytest.raises(SystemExit, match='expected pinned whiplash'):
        lift_prey.lift(tmp_path / 'unused.dll', tmp_path / 'out', 300, edition='whiplash')
    assert not list(tmp_path.iterdir())


def test_base_rejects_whiplash_before_writing(monkeypatch, tmp_path):
    monkeypatch.setattr(lift_prey, 'digest', lambda _: edition('whiplash')['sha256'])
    with pytest.raises(SystemExit, match='expected pinned base'):
        lift_prey.lift(tmp_path / 'unused.dll', tmp_path / 'out', 300)
    assert not list(tmp_path.iterdir())


def test_whiplash_has_only_reviewed_native_substitutions():
    try:
        localflags.configure('whiplash')
        assert set(localflags.NATIVE_CALLS) == {
            'L_0001810A5E00', 'L_000180AB1DE0', 'L_00018025B8DD',
            'L_00018025BBF5', 'L_000181C0033C', 'L_0001802564D8'}
        assert not set(localflags.NATIVE_CALLS) & set(localflags.BASE_NATIVE_CALLS)
        assert localflags.NATIVE_REGIONS == {
            'L_00018025A870': ('00018025A8B0', 'L_00018025A970', 'prey_native_region_1802413A0')}
        assert localflags.HEADER.parent == edition('whiplash')['restricted']
        assert localflags.NO_RESTRICT_MARKERS == ('prey_cpu', 'L_000180255430:', 'L_000180255F00:', 'L_0001802562A0:')
        direct_calls.configure('whiplash')
        assert direct_calls.GEN == edition('whiplash')['generated']
        assert direct_calls.RIP_READERS == ('L_000180255430:', 'L_000180255F00:', 'L_0001802562A0:')
    finally:
        localflags.configure('base')
        direct_calls.configure('base')
    assert localflags.NATIVE_CALLS
    assert localflags.NATIVE_REGIONS
    assert localflags.HEADER == localflags.RUNTIME / 'localflags64.h'
    assert direct_calls.RIP_READERS


def test_whiplash_address_collisions_do_not_inject_base_kernels():
    text = '#include "cpu64.h"\n#include "recomp_funcs.h"\n'
    for va in ('000180C4FEE0', '000180661C2E', '000180F373B0'):
        text += f'void L_{va}(CPU *c)\n{{\n    c->rax = 0;\n    return;\n}}\n'
    stats = dict.fromkeys(('transformed', 'no_flags', 'eh_skipped', 'spills', 'spills_other',
                          'reloads', 'native_calls', 'native_regions', 'restrict_functions',
                          'restrict_skipped_units'), 0)
    try:
        localflags.configure('whiplash')
        transformed = localflags.transform_unit(text, stats)
        assert 'prey_native_' not in transformed
        assert transformed.count('c->rax = 0;') == 3
    finally:
        localflags.configure('base')


def test_lock_pass_accepts_only_complete_existing_stack_fence():
    comment = ' /* 0001800B5764: lock or dword ptr [rsp], 0 */'
    lines = ['__atomic_thread_fence(__ATOMIC_SEQ_CST);' + comment,
             'wr32((c->rsp), (uint32_t)(flags_logicz(c, rd32((c->rsp)) | 0x0u, 4)));' + comment]
    assert fix_lock_rmw.canonical_stack_fence(lines, 0)
    assert fix_lock_rmw.canonical_stack_fence(lines, 1)
    assert not fix_lock_rmw.canonical_stack_fence(lines[1:], 0)
    assert not fix_lock_rmw.canonical_stack_fence([lines[0], lines[1].replace('0B5764', '0B5765')], 1)
