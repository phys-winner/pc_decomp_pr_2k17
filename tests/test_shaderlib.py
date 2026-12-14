"""Offline library coverage; private integration checks skip on public checkouts."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_shaderlib as shaderlib


def test_container_validation():
    # One minimal SHDR program, then incidental and truncated DXBC signatures.
    program = struct.pack('<II', 0x10050, 2)
    blob = b'DXBC' + bytes(16) + struct.pack('<IIII', 1, 52, 1, 36) + b'SHDR' + struct.pack('<I', 8) + program
    assert list(shaderlib.containers(b'DXBC junk' + blob + blob[:-1])) == [blob]
    assert shaderlib.shader_stage(blob) == 'VS'


def test_collect_merges_and_deduplicates(tmp_path, monkeypatch):
    blob = b'DXBC' + bytes(16) + struct.pack('<IIII', 1, 52, 1, 36) + b'SHDR' + struct.pack('<III', 8, 0x10050, 2)
    games = [tmp_path / 'base', tmp_path / 'whiplash']
    for game in games:
        dll = game / 'Binaries/Danielle/x64/Release/PreyDll.dll'
        dll.parent.mkdir(parents=True)
        dll.write_bytes(blob)
    monkeypatch.setattr(shaderlib, 'SHADER_PAKS', [])
    monkeypatch.setattr(shaderlib, 'pak_blobs', lambda game, dll: iter([blob, blob]))
    out = tmp_path / 'out'
    shaderlib.collect(games, out)
    key = f'{shaderlib.fnv64(blob):016x}'
    assert (out / 'shaderlib-keys.txt').read_text().splitlines() == [key]
    assert (out / 'dxbc' / (key + '.dxbc')).read_bytes() == blob
    inventories = json.loads((out / 'shaderlib-inventory.json').read_text())
    assert [row['keys'] for row in inventories] == [[key], [key]]


def test_pak_container_sources_and_crc(tmp_path, monkeypatch):
    import io
    from types import SimpleNamespace

    blob = b'DXBC' + bytes(16) + struct.pack('<IIII', 1, 52, 1, 36) + b'SHDR' + struct.pack('<III', 8, 0x10050, 2)
    raw = bytes(12) + blob
    # Literal-only Okumura LZSS exercises decoding the cache entry before scanning.
    packed = struct.pack('<I', len(raw)) + b''.join(b'\xff' + raw[i:i+8] for i in range(0, len(raw), 8))
    cache = struct.pack('<4siiI', b'CPCK', 10, 1, 16 + len(packed)) + packed
    cache += struct.pack('<III', 0, len(packed) | (0x80 << 24), 16)
    entries = [SimpleNamespace(name='sample.fxcb', crc=zlib.crc32(cache), data=cache),
               SimpleNamespace(name='embedded.bin', crc=zlib.crc32(blob), data=blob)]

    class FakePak:
        def __init__(self, path, key):
            self.entries = entries
            self.f = io.BytesIO()

        def read(self, entry):
            return entry.data

    monkeypatch.setattr(shaderlib, 'Pak', FakePak)
    monkeypatch.setattr(shaderlib, 'rsa_key', lambda path: None)
    monkeypatch.setattr(shaderlib, 'SHADER_PAKS', ['Engine/test.pak'])
    assert list(shaderlib.pak_blobs(tmp_path, tmp_path / 'unused.dll')) == [blob, blob]
    entries[0].crc ^= 1
    with pytest.raises(ValueError, match='CRC mismatch'):
        list(shaderlib.pak_blobs(tmp_path, tmp_path / 'unused.dll'))


def test_private_shader_library_coverage():
    out = ROOT / 'build/shader-offline'
    required = ['shaderlib-inventory.json', 'rdvk-shaderlib.bin', 'rdvk-shaderlib-base.bin',
                'dxbc', *(f'payload-{a}' for a in shaderlib.ALIGNMENTS)]
    if not all((out / name).exists() for name in required):
        pytest.skip('private merged shader inputs/library absent')
    inventories = json.loads((out / required[0]).read_text())
    assert len(inventories) == 2
    for row in inventories:
        if (not Path(row['game']).exists() or
                any(not (Path(row['game']) / rel).exists() for rel in row['inputs'])):
            pytest.skip('private game installation absent')
    keys = set().union(*(set(row['keys']) for row in inventories))
    assert set((out / 'shaderlib-keys.txt').read_text().splitlines()) == keys
    records = shaderlib.library_records(out / 'rdvk-shaderlib.bin')
    assert {key for alignment, key in records if alignment == 4} == keys
    # Every alignment's exact translation must be stored, or equal to its fallback.
    for row in inventories:
        for rel, digest in row['inputs'].items():
            assert hashlib.sha256((Path(row['game']) / rel).read_bytes()).hexdigest() == digest
    for key in keys:
        dxbc = (out / 'dxbc' / (key + '.dxbc')).read_bytes()
        assert f'{shaderlib.fnv64(dxbc):016x}' == key
    for alignment in shaderlib.ALIGNMENTS:
        for key in keys:
            actual = records.get((alignment, key), records[4, key])[3]
            assert actual == (out / f'payload-{alignment}' / (key + '.rspv')).read_bytes()
    shaderlib.verify_base_records(out / 'rdvk-shaderlib-base.bin', out / 'rdvk-shaderlib.bin')
