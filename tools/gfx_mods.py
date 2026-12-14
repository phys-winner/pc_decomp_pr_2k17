"""Touch adaptations as original-dependent differences against the player's movies.

The retail movies come from the device (debug.prey.gfxdump=1 writes files/gfxdump/<name> with
the bytes the game reads from its encrypted paks; pull them into build/gfx/dump/). The changes are
text rules on the JPEXS-decompiled ActionScript 2 (tools/gfx_rules.py); the decompiled retail
scripts are exported to build/gfx/as/ and never stored in the repository. JPEXS FFDec compiles them into a copy of the movie; this tool then compares the
two movies tag by tag. Only copy/insert/xor operations are published, in the shared,
zlib-compressed prey_gfx_deltas.inc; each edition's movie table holds original/result
lengths and FNV-1a hashes. Copies use the original movie or earlier restored tags.
Regenerate both editions before --check when rules change. No complete game tag is shipped.

    python -X utf8 tools/gfx_mods.py            # all movies with sources
    python -X utf8 tools/gfx_mods.py --check    # verify the .inc matches the sources
"""
import argparse
import base64
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib
from collections import defaultdict
from functools import lru_cache
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DUMP = ROOT / 'build' / 'gfx' / 'dump'
WORK = ROOT / 'build' / 'gfx' / 'mods'
SOURCES = ROOT / 'build' / 'gfx' / 'src'
EXPORT = ROOT / 'build' / 'gfx' / 'as' / 'ffdec-26.5.0'
OUT = ROOT / 'android' / 'host' / 'prey_gfx_mods.inc'
JAVA = os.environ.get('JAVA', shutil.which('java') or 'java')
LOCAL_FFDEC = ROOT / 'build/tools/ffdec-26.5.0/ffdec-cli.jar'
FFDEC = Path(os.environ.get('FFDEC', LOCAL_FFDEC))
FFDEC_LIB_SHA256 = '354e3281e22eedcc5711393ff6255cdd086fddc34412e653dc40f5908f778e06'


@lru_cache(maxsize=1)
def compiler_id():
    # 26.2 emits GetVariable for unqualified AS2 static members such as Attract.Loc.
    lib = FFDEC.parent / 'lib/ffdec_lib.jar'
    if not lib.is_file() or hashlib.sha256(lib.read_bytes()).hexdigest() != FFDEC_LIB_SHA256:
        raise SystemExit('Use the FFDec 26.5.0 release in build/tools/ffdec-26.5.0 '
                         'or point FFDEC at its ffdec-cli.jar')
    return bytes.fromhex(FFDEC_LIB_SHA256)


def fnv1a(data):
    h = 14695981039346656037
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def tags(data):
    """[(offset, length)] of every top-level tag after the header (uncompressed GFX/FWS)."""
    assert data[:3] in (b'GFX', b'FWS'), data[:3]
    nbits = data[8] >> 3
    pos = 8 + (5 + 4 * nbits + 7) // 8 + 4
    out = []
    while pos < len(data):
        code_len = struct.unpack_from('<H', data, pos)[0]
        length, head = code_len & 0x3F, 2
        if length == 0x3F:
            length, head = struct.unpack_from('<I', data, pos + 2)[0], 6
        out.append((pos, head + length, code_len >> 6))
        pos += head + length
    return pos, out


def diff(a, b):
    """Edits turning a into b: the header length word plus whole changed tags, matched in order."""
    ea, ta = tags(a)
    eb, tb = tags(b)
    edits = []
    if a[4:8] != b[4:8]:
        edits.append((4, 4, b[4:8]))
    if a[8:ta[0][0]] != b[8:tb[0][0]]:
        raise SystemExit('header rectangle/frame data changed; not supported')
    # Tags keep their order; JPEXS rewrites changed script tags only. Align by type sequence.
    if [t[2] for t in ta] != [t[2] for t in tb]:
        raise SystemExit('tag sequence changed (%d vs %d tags)' % (len(ta), len(tb)))
    for (oa, la, _), (ob, lb, _) in zip(ta, tb):
        if a[oa:oa + la] != b[ob:ob + lb]:
            edits.append((oa, la, b[ob:ob + lb]))
    # merge adjacent edits
    merged = []
    for e in edits:
        if merged and merged[-1][0] + merged[-1][1] == e[0] and e[0] != 4:
            o, l, d = merged[-1]
            merged[-1] = (o, l + e[1], d + e[2])
        else:
            merged.append(e)
    return merged


def apply(a, edits):
    out, pos = bytearray(), 0
    for o, l, d in edits:
        out += a[pos:o]
        out += d
        pos = o + l
    out += a[pos:]
    return bytes(out)


def sources_for(name, rules):
    """Export the retail scripts once, apply the rules, return the folder for -importScript."""
    stem = name.rsplit('.', 1)[0]
    export = EXPORT / stem / 'scripts'
    if not export.exists():
        r = subprocess.run([JAVA, '-jar', FFDEC, '-export', 'script', str(EXPORT / stem), str(DUMP / name)],
                           capture_output=True, text=True, timeout=1800)
        if not export.exists():
            raise SystemExit(f'JPEXS export failed for {name}: {r.stdout} {r.stderr}')
    target = SOURCES / name / 'scripts'
    if target.exists():
        import shutil
        shutil.rmtree(target)
    texts = {}
    for path, old, new in rules:
        if path not in texts:
            texts[path] = (export / path).read_text(encoding='utf-8')
        count = texts[path].count(old)
        if count != 1:
            raise SystemExit(f'{name}/{path}: rule text found {count} times: {old[:60]!r}')
        texts[path] = texts[path].replace(old, new)
    for path, text in texts.items():
        (target / path).parent.mkdir(parents=True, exist_ok=True)
        (target / path).write_text(text, encoding='utf-8')
    return target.parent


def build_movie(name, rules):
    compiler = compiler_id()
    movie_dir = sources_for(name, rules)
    retail = DUMP / name
    if not retail.exists():
        raise SystemExit(f'missing retail dump {retail}')
    a = retail.read_bytes()
    WORK.mkdir(parents=True, exist_ok=True)
    out = WORK / name
    stamp = WORK / (name + '.stamp')
    sources = sorted(p for p in (movie_dir / 'scripts').rglob('*.as'))
    key = hashlib.sha256(compiler + a + b''.join(p.read_bytes() + str(p.relative_to(movie_dir)).encode() for p in sources)).hexdigest()
    if not (out.exists() and stamp.exists() and stamp.read_text() == key):
        if out.exists():
            out.unlink()
        r = subprocess.run([JAVA, '-jar', FFDEC, '-importScript', str(retail), str(out), str(movie_dir / 'scripts')],
                           capture_output=True, text=True, timeout=1800)
        if r.returncode or not out.exists():
            raise SystemExit(f'JPEXS failed for {name}:\n{r.stdout}\n{r.stderr}')
        for line in (r.stdout + r.stderr).splitlines():
            if 'error' in line.lower() or 'fail' in line.lower():
                print(f'  {name}: {line}')
        stamp.write_text(key)
    b = out.read_bytes()
    edits = diff(a, b)
    if apply(a, edits) != b:
        raise SystemExit(f'{name}: diff does not reproduce the JPEXS output')
    return name, len(a), fnv1a(a), len(b), edits


def varuint(n):
    out = bytearray()
    while n >= 128:
        out.append((n & 127) | 128)
        n >>= 7
    out.append(n)
    return out


def read_uint(data, pos):
    n = 0
    for shift in range(0, 35, 7):
        if pos >= len(data):
            raise ValueError('truncated integer')
        b = data[pos]
        pos += 1
        if shift == 28 and b > 15:
            raise ValueError('integer overflow')
        n |= (b & 127) << shift
        if b < 128:
            return n, pos
    raise ValueError('integer overflow')


def decode_delta(original, stream, length):
    """Reference decoder. Production decoder is prey_gfx_delta.h; no game inputs shipped."""
    out, pos = bytearray(), 0
    while pos < len(stream):
        word, pos = read_uint(stream, pos)
        size, op = word >> 2, word & 3
        if not size or size > length - len(out):
            raise ValueError('output bounds')
        if op in (1, 2, 3):
            offset, pos = read_uint(stream, pos)
            src = out if op == 2 else original
            if offset > len(src) or size > len(src) - offset:
                raise ValueError('source bounds')
            data = bytes(src[offset:offset + size])
        if op in (0, 3):
            if size > len(stream) - pos:
                raise ValueError('literal bounds')
            literal = stream[pos:pos + size]
            pos += size
            data = bytes(a ^ b for a, b in zip(data, literal)) if op == 3 else literal
        out += data
    if len(out) != length:
        raise ValueError('output length')
    return bytes(out)


def make_delta(original, edits):
    """One instruction stream: INSERT, COPY original, COPY restored prefix, XOR original.

    Index every 16-byte original substring (including unaligned matches). Thus no
    INSERT run contains a 16-byte substring of the original. Previous replacement
    tags are indexed too, with addresses in the restored movie. XOR runs are used
    when at least half the residual bytes agree with the aligned original run.
    """
    index = defaultdict(list)
    def add_index(data, start, end, kind):
        for p in range(start, end - 15):
            key = data[p:p + 16]
            choices = index[key]
            # Keep the first and most recent candidates; every key stays indexed.
            if len(choices) >= 32:
                del choices[16]
            choices.append((kind, p))
    add_index(original, 0, len(original), 1)
    restored = apply(original, edits)
    stream, literals = bytearray(), []
    xor_bytes = 0
    def emit(op, size, offset=0, data=b''):
        if not size:
            return
        stream.extend(varuint((size << 2) | op))
        if op:
            stream.extend(varuint(offset))
        stream.extend(data)
    from_pos = to_pos = 0
    for offset, removed, new in edits:
        emit(1, offset - from_pos, from_pos)
        to_pos += offset - from_pos
        i, pending, aligned = 0, bytearray(), offset
        def flush():
            nonlocal xor_bytes
            if not pending:
                return
            source = aligned - len(pending)
            diffbytes = bytes(a ^ b for a, b in zip(original[source:aligned], pending)) if source >= 0 else b''
            if len(diffbytes) == len(pending) and diffbytes.count(0) * 2 >= len(pending):
                emit(3, len(pending), source, diffbytes)
                xor_bytes += len(pending)
            else:
                emit(0, len(pending), data=pending)
                literals.append(bytes(pending))
            pending.clear()
        while i < len(new):
            best, chosen = 0, None
            for kind, p in index.get(new[i:i + 16], ()):
                src = original if kind == 1 else restored
                limit = min(len(new) - i, (len(original) if kind == 1 else to_pos) - p)
                n = 16
                # Binary search avoids Python byte loops on large unchanged runs.
                lo, hi = n, limit
                while lo < hi:
                    mid = (lo + hi + 1) // 2
                    if new[i:i + mid] == src[p:p + mid]:
                        lo = mid
                    else:
                        hi = mid - 1
                if lo > best:
                    best, chosen = lo, (kind, p)
            if chosen:
                flush()
                kind, p = chosen
                emit(kind, best, p)
                i += best
                aligned = p + best if kind == 1 else offset + i
            else:
                pending.append(new[i])
                i += 1
                aligned += 1
        flush()
        add_index(restored, to_pos, to_pos + len(new), 2)
        to_pos += len(new)
        from_pos = offset + removed
    emit(1, len(original) - from_pos, from_pos)
    assert decode_delta(original, stream, len(restored)) == restored
    return bytes(stream), literals, xor_bytes


def emit(movies, prefix='gfx_mod', originals=None):
    rows = ['/* generated by tools/gfx_mods.py; original-dependent differences; do not edit */',
            '#include "prey_gfx_deltas.inc"']
    records, streams = [], {}
    for i, (name, length, h, new_length, edits) in enumerate(movies):
        original = originals[name] if originals is not None else (DUMP / name).read_bytes()
        assert len(original) == length and fnv1a(original) == h, name
        result = apply(original, edits)
        assert len(result) == new_length, name
        stream, literals, xor_bytes = make_delta(original, edits)
        compressed = zlib.compress(stream, 9)
        symbol = 'gfx_delta_' + hashlib.sha256(stream).hexdigest()
        records.append((name, length, h, new_length, fnv1a(result), symbol))
        streams[symbol] = stream
        print(f'GFX_DELTA {prefix}/{name} stream={len(stream)} zlib={len(compressed)} '
              f'literals={sum(map(len, literals))} xor={xor_bytes}', flush=True)
    rows.append(f'static const GfxMod {prefix}s[] = {{')
    for name, length, h, new_length, result_hash, symbol in records:
        rows.append(f'    {{"{name}", {length}u, UINT64_C(0x{h:016x}), {new_length}u, '
                    f'UINT64_C(0x{result_hash:016x}), &{symbol}}},')
    rows.extend(['};', ''])
    return '\n'.join(rows), streams


def write_generated(movies, prefix='gfx_mod', out=None, check=False, originals=None):
    out = Path(out or OUT)
    text, streams = emit(movies, prefix, originals)
    shared = out.with_name('prey_gfx_deltas.inc')
    if shared.exists():
        old = shared.read_text()
        encoded = ''.join(re.findall(r'^\s*"([A-Za-z0-9+/=]+)"', old, re.M))
        packed = base64.b64decode(encoded)
        dictionary_match = re.search(r'gfx_delta_dictionary_compressed_size = (\d+)u', old)
        if dictionary_match:
            dictionary = zlib.decompress(packed[:int(dictionary_match[1])])
            saved = []
            for symbol, offset, size, raw_size in re.findall(r'GfxDelta (gfx_delta_[a-f0-9]+) = \{(\d+)u, (\d+)u, (\d+)u\}', old):
                decoder = zlib.decompressobj(zdict=dictionary)
                stream = decoder.decompress(packed[int(offset):int(offset)+int(size)]) + decoder.flush()
                assert len(stream) == int(raw_size) and decoder.eof
                saved.append((symbol, stream))
        else:  # Upgrade the initial single-frame difference format.
            data = zlib.decompress(packed)
            saved = [(symbol, data[int(offset):int(offset)+int(size)]) for symbol, offset, size in
                     re.findall(r'GfxDelta (gfx_delta_[a-f0-9]+) = \{(\d+)u, (\d+)u\}', old)]
        for symbol, stream in saved:
            assert symbol == 'gfx_delta_' + hashlib.sha256(stream).hexdigest()
            streams.setdefault(symbol, stream)
    needed = set(re.findall(r'gfx_delta_[a-f0-9]{64}', text))
    for sibling in out.parent.glob('prey_*gfx_mods.inc'):
        if sibling != out:
            needed.update(re.findall(r'gfx_delta_[a-f0-9]{64}', sibling.read_text()))
    # One combined stream, independently inflatable movie frames sharing a 32 KiB
    # dictionary of our difference instructions. Boot never inflates other movies.
    dictionary = b''.join(streams[symbol] for symbol in sorted(needed))[-32768:]
    combined, descriptors = bytearray(zlib.compress(dictionary, 9)), []
    dictionary_compressed_size = len(combined)
    for symbol in sorted(needed):
        stream = streams[symbol]
        encoder = zlib.compressobj(9, zdict=dictionary)
        compressed = encoder.compress(stream) + encoder.flush()
        descriptors.append(f'static const GfxDelta {symbol} = {{{len(combined)}u, {len(compressed)}u, {len(stream)}u}};')
        combined.extend(compressed)
    encoded = base64.b64encode(combined).decode('ascii')
    rows = ['/* generated original-dependent differences; tools/gfx_mods.py */', '#pragma once',
            'static const char gfx_delta_encoded[] =']
    rows.extend('"' + encoded[i:i + 200] + '"' for i in range(0, len(encoded), 200))
    rows.extend([';', f'static const size_t gfx_delta_dictionary_size = {len(dictionary)}u;',
                 f'static const size_t gfx_delta_dictionary_compressed_size = {dictionary_compressed_size}u;', *descriptors, ''])
    payload = '\n'.join(rows)
    if check:
        return out.exists() and out.read_text() == text and shared.exists() and shared.read_text() == payload
    shared.write_text(payload, encoding='utf-8', newline='\n')
    out.write_text(text, encoding='utf-8', newline='\n')
    return True


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from gfx_rules import RULES
    movies = [build_movie(name, rules) for name, rules in sorted(RULES.items())]
    for name, length, h, new_length, edits in movies:
        print(f'GFX_MOD {name} {length} -> {new_length} edits={len(edits)} bytes={sum(len(e[2]) for e in edits)}')
    if args.check:
        sys.exit(0 if write_generated(movies, check=True) else 1)
    write_generated(movies)
    print('WROTE', OUT)
