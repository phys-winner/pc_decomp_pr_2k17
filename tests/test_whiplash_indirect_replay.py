"""Control-flow regressions for the incremental indirect-target replay, and its place beside tools/lift_orphans.py."""
import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import direct_calls
import discover_prey_orphans
import lift_one_whiplash as replay
from prey_editions import edition


def fixture(code):
    base = 0x180001000

    def read(va, size):
        return code[va - base:va - base + size]

    lifter = replay.EntryLifter(image_size=0x10000, read_va=read, image_base=0x180000000)
    return base, read, lifter


def test_extent_does_not_decode_table_after_tail_jump():
    # jmp entry+0x20, followed by bytes that look like unsupported I/O instructions.
    start, read, lifter = fixture(bytes.fromhex('eb1e e700 e700'))
    end = replay.reachable_end(lifter, read, start, start + 6)
    assert end == start + 2
    body = lifter.lift_function(read(start, end - start), start)
    assert 'dispatch(c, 0x180001020ull); return;' in body
    assert 'RECOMP_TODO' not in body


def test_extent_keeps_forward_conditional_arm_after_return():
    # jz +1; ret; xor eax,eax; ret; padding.
    start, read, lifter = fixture(bytes.fromhex('7401 c3 31c0 c3 cc'))
    assert replay.reachable_end(lifter, read, start, start + 7) == start + 6


def test_extent_fallthrough_uses_existing_entry():
    start, read, lifter = fixture(bytes.fromhex('31c0 c3'))
    end = replay.reachable_end(lifter, read, start, start + 2)
    body = lifter.lift_function(read(start, end - start), start)
    assert 'dispatch(c, 0x180001002ull); return;' in body


def test_noreturn_guard_traps_instead_of_entering_adjacent_arm():
    start, read, lifter = fixture(bytes.fromhex('e81b000000 cc 31c0 c3'))
    end = replay.reachable_end(lifter, read, start, start + 9)
    assert end == start + 6
    body = lifter.lift_function(read(start, end - start), start)
    assert '__builtin_trap();' in body
    assert 'extent ends mid-function' not in body


def test_extent_rejects_split_instruction():
    start, read, lifter = fixture(bytes.fromhex('4889c8 c3'))
    with pytest.raises(RuntimeError, match='cuts instruction'):
        replay.reachable_end(lifter, read, start, start + 2)


def test_tail_closure_adds_backward_continuation(monkeypatch):
    # Entry+8 jumps back to an epilogue before itself, outside its C body.
    start, read, lifter = fixture(bytes.fromhex('31c0 c3 cccccccccc ebf6 cccccccccccc'))
    monkeypatch.setattr(replay, 'AUDIT_ENTRIES', {start + 8: (start + 32, 0)})
    monkeypatch.setattr(replay, 'CLOSURE_ENTRIES', {})
    bodies, refs, ends = replay.lift_repairs(lifter, read, {start + 16})
    assert set(bodies) == {start, start + 8}
    assert refs[start] == start + 8
    assert ends[start] == start + 3
    assert 'dispatch(c, 0x180001000ull); return;' in bodies[start + 8]


def test_dispatch_replay_sorts_deduplicates_and_counts():
    text = ('#include "recomp_dispatch.h"\n\n'
            'const recomp_entry_t recomp_dispatch_table[] = {\n'
            '    { 0x30ull, L_000000000030 },\n'
            '    { 0x10ull, L_000000000010 },\n'
            '    { 0x10ull, L_000000000010 },\n'
            '};\nconst uint32_t recomp_dispatch_count = 3;\n')
    result = replay.update_dispatch(text, {0x20})
    assert replay.ROW.findall(result) == ['10', '20', '30']
    assert 'recomp_dispatch_count = 3;' in result
    assert replay.update_dispatch(result, {0x20}) == result


def test_a_prototype_is_no_definition(tmp_path):
    """A unit of tools/lift_orphans.py starts with its prototypes; the replay took them for a second definition and stopped."""
    unit = tmp_path / 'recomp_funcs_0676.c'
    unit.write_text('void L_000180E78260(CPU *c);\nvoid L_000180E7B0CF(CPU *c);\n\n'
                    'void L_000180E78260(CPU *c)\n{\n    old();\n}\n\nvoid L_000180E7B0CF(CPU *c)\n{\n    keep();\n}\n')
    owners, replayed = replay.source_owners(tmp_path)
    assert owners == {0x180E78260: unit, 0x180E7B0CF: unit} and not replayed
    text = replay.plan_sources(tmp_path, owners, {0x180E78260: 'void L_000180E78260(CPU *c)\n{\n    fixed();\n}'})[unit]
    assert text.startswith('void L_000180E78260(CPU *c);\nvoid L_000180E7B0CF(CPU *c);\n')
    assert 'fixed();' in text and 'keep();' in text and 'old();' not in text


def test_replay_accepts_the_lifted_tree():
    """What the replay checks before it writes, on the real tree (read only)."""
    generated = edition('whiplash')['generated']
    if not (generated / 'recomp_dispatch.c').is_file():
        pytest.skip('no lifted sources')
    owners, _ = replay.source_owners(generated)
    rows = replay.ROW.findall((generated / 'recomp_dispatch.c').read_text(encoding='utf-8'))
    assert owners.keys() == {int(va, 16) for va in rows}


def test_direct_calls_only_to_declared_functions(tmp_path, monkeypatch):
    """Without a prototype in recomp_funcs.h the unit does not compile, so such a target stays with dispatch()."""
    monkeypatch.setattr(direct_calls, 'GEN', tmp_path)
    (tmp_path / 'recomp_dispatch.c').write_text('    { 0x180E78095ull, L_000180E78095 },\n    { 0x180E78260ull, L_000180E78260 },\n')
    (tmp_path / 'recomp_funcs.h').write_text('#pragma once\nvoid L_000180E78095(CPU *c);  /* 0x180e78095 sub_180E78095 */\n')
    assert direct_calls.entries() == {0x180E78095}
    declared = direct_calls.entries() | set(range(100000))      # transform() refuses a short table
    monkeypatch.setattr(direct_calls, 'entries', lambda: declared)
    monkeypatch.setattr(direct_calls, 'host_addresses', set)
    unit = tmp_path / 'recomp_funcs_0674.c'
    unit.write_text('    if (c->zf) { dispatch(c, 0x180E78260ull); return; }\n    dispatch(c, 0x180E78095ull); return;\n')
    direct_calls.transform(paths=[unit])
    assert unit.read_text() == '    if (c->zf) { dispatch(c, 0x180E78260ull); return; }\n    L_000180E78095(c); return;\n'


def test_replay_keeps_the_hosted_header(tmp_path, monkeypatch, capsys):
    """recomp_hosted.h is part of every object's stamp: a replay of two units must not make all of them stale."""
    header, seen = tmp_path / 'recomp_hosted.h', []
    header.write_text('old\n')
    monkeypatch.setattr(direct_calls, 'configure', seen.append)
    monkeypatch.setattr(direct_calls, 'transform', lambda paths: (seen.append(paths), header.write_text('new\n')))
    replay.direct_calls_in(tmp_path, ['unit'])
    assert seen == ['whiplash', ['unit']] and header.read_text() == 'old\n' and 'HOSTED_HEADER' in capsys.readouterr().out


@pytest.mark.parametrize('name', ['base', 'whiplash'])
def test_discovery_never_writes_the_lists(tmp_path, monkeypatch, name):
    """The search finds 247 of the listed Mooncrash entries not at all; it used to write its result over the list."""
    listed = tmp_path / 'list.txt'
    listed.write_text('# reviewed\n0x180001000 0x180002000\n0x180001010 0x180002010\n')
    monkeypatch.setattr(discover_prey_orphans, 'ROOT', tmp_path)
    monkeypatch.setattr(discover_prey_orphans, 'edition', lambda which: {'orphans': listed, 'dll': None})
    monkeypatch.setattr(discover_prey_orphans, 'discover', lambda dll: {0x180001000: [0x180002000], 0x180003000: [0x180002020]})
    monkeypatch.setattr(sys, 'argv', ['discover_prey_orphans.py', '--edition', name])
    before = listed.read_bytes()
    discover_prey_orphans.main()
    assert listed.read_bytes() == before
    out = tmp_path / 'build/whiplash-lift'
    assert '0x180003000 0x180002020' in (out / f'{name}-heuristic.orphan_entries.txt').read_text()
    report = json.loads((out / 'orphan-discovery.json').read_text())
    assert (report['not_in_config_list'], report['config_list_only']) == (1, 1)
