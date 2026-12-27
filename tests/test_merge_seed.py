"""tools/merge_seed.py: a recorded pipeline list goes into the shipped seed once, in the form that serves every driver."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import merge_seed

VS, PS, LONE = 0x11, 0x22, 0x33
WORDS = (56, 42, 0, 7140, 0)                    # binding, format, bias, words, page: a buffer of fixed size
PICTURE = (54, 42, 0, 82688, 0)                 # a buffer that follows the size of the picture
OFF = struct.pack('<8I', 0, 0, 0, 0, 0, 0, 0, 15) + bytes(224)
GLASS = struct.pack('<8I', 1, 1, 15, 0, 1, 18, 0, 15) + bytes(224)   # ONE + dst * SRC1_COLOR, alpha ONE + dst * (1 - SRC1_ALPHA)


def recipe(ps=PS, blend=OFF, words=()):
    key = ((merge_seed.fnv(blend) ^ 0) * 1099511628211) & 0xffffffffffffffff
    body = struct.pack('<5Q', VS, 0, 0, 0, ps) + struct.pack('<QQ', 7, key) + bytes(68) + struct.pack('<III', 0, 0, 0) + struct.pack('<II', 1, 0) + blend
    if words:
        body += struct.pack('<I', 1) + bytes(16) + struct.pack('<I', len(words)) + b''.join(struct.pack('<5I', *w) for w in words)
    return body


def packed(*bodies):
    return b''.join(struct.pack('<IIQ', merge_seed.MAGIC, len(b), merge_seed.fnv(b)) + b for b in bodies)


def compute(key, *slots):
    return struct.pack('<IIQI', 0x53434452, 1, key, len(slots)) + b''.join(struct.pack('<5I', *s) for s in slots)


def test_merge(tmp_path, monkeypatch):
    seed, priority, device = tmp_path / 'seed.bin', tmp_path / 'priority.bin', tmp_path / 'device.bin'
    monkeypatch.setattr(merge_seed, 'SEED', seed)
    monkeypatch.setattr(merge_seed, 'PRIORITY', priority)
    # PS reads the buffer of binding 56 as words where a storage buffer starts at multiples of 64 bytes
    monkeypatch.setattr(merge_seed, 'library', lambda: ({VS, PS, LONE}, lambda key, align: {56: 4} if key == PS and align == 64 else {}))
    monkeypatch.setattr(merge_seed, 'editions', lambda: ({VS, PS}, {VS, LONE}))
    first, glass = recipe(LONE), recipe(LONE, GLASS)
    seed.write_bytes(packed(first, glass))
    priority.write_bytes(packed(recipe(PS, words=[WORDS])))
    # what ARM's driver (one draw) and PanVK (two draws) record for the glass is the game's own state again
    passes = merge_seed.driver_forms(GLASS[:32])
    assert len(passes) == 3
    lists = [recipe(PS, words=[PICTURE]), first, *[recipe(LONE, p) for p in passes], recipe(0x99),
             compute(LONE), compute(LONE, WORDS), compute(LONE, WORDS), compute(0x99, WORDS)]
    device.write_bytes(packed(*lists) + b'torn record')
    data = merge_seed.merge([device])
    (tmp_path / 'out.bin').write_bytes(data)
    got, rest = merge_seed.read(tmp_path / 'out.bin')
    # the old seed first; the priority list adds its other form only; the shader 0x99 is in no library
    assert rest == 0 and got == [recipe(PS), first, glass, recipe(PS, words=[PICTURE]), compute(LONE, WORDS)], [len(b) for b in got]
    assert seed.read_bytes() == packed(first, glass)          # numbers only without write
    # a second merge changes nothing, and the seed before it is kept
    merge_seed.merge([device], write=True)
    assert seed.read_bytes() == data and seed.with_suffix('.before').read_bytes() == packed(first, glass)
    assert sorted(merge_seed.read(seed)[0]) == sorted(got)
    merge_seed.merge([device], write=True)
    assert sorted(merge_seed.read(seed)[0]) == sorted(got)
