"""Native production decoder: sanitizer fuzzing and optional own-game round trips."""
import base64
import os
from pathlib import Path
import re
import subprocess
import sys
import zlib

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import gfx_mods as gfx


def native(tmp_path, movies):
    runner = ['wsl', '--cd', str(ROOT), '--exec'] if os.name == 'nt' else []
    work = str(tmp_path)
    if runner:
        work = subprocess.check_output([*runner, 'wslpath', '-u', work], text=True).strip()
    exe = work + '/gfx-delta'
    subprocess.run([*runner, 'cc', '-std=c11', '-O2', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-Iandroid/host',
                    'tests/test_gfx_delta.c', '-pthread', '-lz', '-o', exe], cwd=ROOT, check=True)
    args = ['build/gfx/dump', 'build/gfx/mods', 'build/whiplash-features/gfx-build/dump',
            'build/whiplash-features/gfx-build/mods'] if movies else []
    result = subprocess.run([*runner, exe, *args], cwd=ROOT, capture_output=True, text=True, check=True)
    assert 'GFX_DELTA_UNIT_OK' in result.stdout
    if movies:
        assert 'GFX_DELTA_MOVIES_OK count=23' in result.stdout
        assert 'GFX_DELTA_MOVIES_OK count=26' in result.stdout


def test_native_corruption_sanitized(tmp_path):
    native(tmp_path, False)


def test_native_all_movies_sanitized(tmp_path):
    for folder in ('build/gfx/dump', 'build/gfx/mods', 'build/whiplash-features/gfx-build/dump',
                   'build/whiplash-features/gfx-build/mods'):
        if not (ROOT / folder / 'danielle_shell.gfx').exists():
            pytest.skip('local own-game dumps/FFDec outputs absent')
    native(tmp_path, True)


def test_delta_no_retail_literal_matches_and_deterministic(tmp_path):
    original = bytes(range(256)) * 3
    replacement = original[50:130] + b'new touch input strings' + original[100:180]
    edits = [(80, 120, replacement), (400, 40, replacement)]
    stream, literals, _ = gfx.make_delta(original, edits)
    assert gfx.decode_delta(original, stream, len(gfx.apply(original, edits))) == gfx.apply(original, edits)
    assert stream == gfx.make_delta(original, edits)[0]
    for literal in literals:
        assert not any(literal[i:i+16] in original for i in range(len(literal)-15))
    for n in range(len(stream)):
        with pytest.raises(ValueError):
            gfx.decode_delta(original, stream[:n], len(gfx.apply(original, edits)))


def test_combined_stream_descriptors_hashes():
    text = (ROOT / 'android/host/prey_gfx_deltas.inc').read_text()
    encoded = ''.join(re.findall(r'^\s*"([A-Za-z0-9+/=]+)"', text, re.M))
    data = base64.b64decode(encoded)
    dictionary_size = int(re.search(r'gfx_delta_dictionary_compressed_size = (\d+)u', text)[1])
    dictionary = zlib.decompress(data[:dictionary_size])
    for symbol, offset, size, raw_size in re.findall(r'GfxDelta gfx_delta_([a-f0-9]+) = \{(\d+)u, (\d+)u, (\d+)u\}', text):
        decoder = zlib.decompressobj(zdict=dictionary)
        stream = decoder.decompress(data[int(offset):int(offset)+int(size)]) + decoder.flush()
        assert decoder.eof and len(stream) == int(raw_size)
        assert gfx.hashlib.sha256(stream).hexdigest() == symbol
