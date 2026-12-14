"""Control-flow regressions for the incremental indirect-target replay."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import lift_one_whiplash as replay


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
