"""Touch adaptations of Prey's Scaleform menus as tag-level diffs against the retail movies.

The retail movies come from the device (debug.prey.gfxdump=1 writes files/gfxdump/<name> with
the bytes the game reads from its encrypted paks; pull them into build/gfx/dump/). The changes are
text rules on the JPEXS-decompiled ActionScript 2 (tools/gfx_rules.py); the decompiled retail
scripts are exported to build/gfx/as/ and never stored in the repository. JPEXS FFDec compiles them into a copy of the movie; this tool then compares the
two movies tag by tag and writes android/host/prey_gfx_mods.inc: per movie the retail length and
FNV-1a hash, and a list of (retail offset, retail length, replacement bytes) edits - only the
changed tags (DoAction/DoInitAction bytecode). No retail bytes outside changed script tags are
stored; the APK carries only the recompiled scripts.

    python -X utf8 tools/gfx_mods.py            # all movies with sources
    python -X utf8 tools/gfx_mods.py --check    # verify the .inc matches the sources
"""
import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
from functools import lru_cache
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DUMP = ROOT / 'build' / 'gfx' / 'dump'
WORK = ROOT / 'build' / 'gfx' / 'mods'
SOURCES = ROOT / 'build' / 'gfx' / 'src'
EXPORT = ROOT / 'build' / 'gfx' / 'as' / 'ffdec-26.5.0'
OUT = ROOT / 'android' / 'host' / 'prey_gfx_mods.inc'
JAVA = os.environ.get('JAVA', r'C:\Portable\jdk-24.0.1\bin\java.exe')
LOCAL_FFDEC = ROOT / 'build/tools/ffdec-26.5.0/ffdec-cli.jar'
FFDEC = Path(os.environ.get('FFDEC', LOCAL_FFDEC if LOCAL_FFDEC.exists()
                            else r'D:\tools_dl\ffdec\app\ffdec-cli.jar'))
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


def emit(movies):
    rows = ['/* generated by tools/gfx_mods.py from android/gfx_mods; do not edit */', '']
    for i, (name, length, h, new_length, edits) in enumerate(movies):
        for j, (_, _, data) in enumerate(edits):
            body = ','.join('0x%02x' % x for x in data)
            rows.append(f'static const uint8_t gfx_mod_{i}_{j}[] = {{{body}}};')
        rows.append(f'static const GfxEdit gfx_mod_{i}_edits[] = {{')
        for j, (o, l, data) in enumerate(edits):
            rows.append(f'    {{{o}u, {l}u, gfx_mod_{i}_{j}, {len(data)}u}},')
        rows.append('};')
    rows.append('static const GfxMod gfx_mods[] = {')
    for i, (name, length, h, new_length, edits) in enumerate(movies):
        rows.append(f'    {{"{name}", {length}u, UINT64_C(0x{h:016x}), {new_length}u, gfx_mod_{i}_edits, {len(edits)}u}},')
    rows.append('};')
    rows.append('')
    return '\n'.join(rows)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from gfx_rules import RULES
    movies = [build_movie(name, rules) for name, rules in sorted(RULES.items())]
    text = emit(movies)
    for name, length, h, new_length, edits in movies:
        print(f'GFX_MOD {name} {length} -> {new_length} edits={len(edits)} bytes={sum(len(e[2]) for e in edits)}')
    if args.check:
        sys.exit(0 if OUT.exists() and OUT.read_text() == text else 1)
    OUT.write_text(text, newline='\n')
    print('WROTE', OUT)
