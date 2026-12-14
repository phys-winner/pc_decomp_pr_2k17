"""Inventory of the shader permutations in Prey's own shader caches (read-only, PC side).

The PAKs are read with the game's cipher (tools/prey_pak.py: RSA key from the player's PreyDll.dll,
Twofish-CTR, CRC-32 checked); every *.fxcb is a CryEngine CResFile ("CPCK", version 10 = LZSS):
  u32 'CPCK' | i32 version | i32 entries | u32 directory offset
  directory: entries x {u32 name CRC, u32 size:24 | flags:8, u32 offset}
  an entry with flag 0x80 is u32 decoded size + Okumura LZSS (N 4096, F 18, threshold 2, ring of
  spaces); its decoded form is a 12-byte SShaderCacheHeaderItem followed by the DXBC container.
The key of rdvk's SPIR-V cache is FNV-1a 64 over the bytes the game hands to Create*Shader
(android/vulkan/lib/shaders.cpp); this tool computes it over the DXBC container (its own size field)
and over the whole remainder after the 12-byte header, and compares both with a pulled runtime cache.

usage: python -X utf8 tools/shader_cache_inventory.py GAME_DIR OUT_DIR [--device-cache rdvk-spirv-cache.bin] [--dump]
  --dump writes OUT_DIR/dxbc/<fnv>.dxbc (input for an offline SPIR-V build; private game data)
"""
import argparse
import collections
import json
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prey_pak import Pak, rsa_key  # noqa: E402

PAKS = ['Engine/ShaderCache_D3D11.pak', 'Engine/ShaderCacheStartup_D3D11.pak']
STAGE = {0xFFFE: 'VS', 0xFFFF: 'PS', 0xFFFD: 'GS', 0xFFFC: 'HS', 0xFFFB: 'DS', 0xFFFA: 'CS'}


def lzss(src, out_size):
    N, F, T = 4096, 18, 2
    ring = bytearray(b' ' * N)
    r = N - F
    out = bytearray()
    i, flags, n = 0, 0, len(src)
    while i < n and len(out) < out_size:
        flags >>= 1
        if not flags & 0x100:
            flags = src[i] | 0xFF00
            i += 1
            if i >= n:
                break
        if flags & 1:
            c = src[i]
            i += 1
            out.append(c)
            ring[r] = c
            r = (r + 1) & 4095
        else:
            if i + 1 >= n:
                break
            a, b = src[i], src[i + 1]
            i += 2
            pos = a | ((b & 0xF0) << 4)
            for k in range((b & 0x0F) + T + 1):
                c = ring[(pos + k) & 4095]
                out.append(c)
                ring[r] = c
                r = (r + 1) & 4095
    return bytes(out)


def fnv64(data):
    h = 1469598103934665603
    for x in data:
        h = ((h ^ x) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def shader_stage(dxbc):
    """Program type of the SHDR/SHEX chunk (D3D10_SB_TOKENIZED_PROGRAM_TYPE in the version token)."""
    chunks, = struct.unpack_from('<I', dxbc, 28)
    for c in range(min(chunks, 32)):
        at, = struct.unpack_from('<I', dxbc, 32 + 4 * c)
        if dxbc[at:at + 4] in (b'SHEX', b'SHDR'):
            version, = struct.unpack_from('<I', dxbc, at + 8)
            return ['PS', 'VS', 'GS', 'HS', 'DS', 'CS'][(version >> 16) & 0xF] if (version >> 16) & 0xF < 6 else '?'
    return '?'


def device_keys(path):
    data = Path(path).read_bytes()
    keys = {}
    pos = 16
    while pos + 24 <= len(data):
        magic, size, key, _ = struct.unpack_from('<IIQQ', data, pos)
        if magic != 0x56505352:
            break
        dxbc_size, = struct.unpack_from('<I', data, pos + 24)
        keys[key] = dxbc_size
        pos += 24 + size
    return keys


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('game', type=Path, nargs='?')
    ap.add_argument('--edition', choices=('base', 'whiplash', 'all'),
                    help='full DLL + cache + shader PAK inventory; --dump is implicit')
    ap.add_argument('out', type=Path)
    ap.add_argument('--device-cache', type=Path)
    ap.add_argument('--dump', action='store_true')
    args = ap.parse_args()
    if args.edition:
        if args.game is not None or args.device_cache:
            ap.error('--edition cannot be combined with game or --device-cache')
        from build_shaderlib import collect
        from prey_editions import edition
        names = ('base', 'whiplash') if args.edition == 'all' else (args.edition,)
        collect([edition(n)['dll'].parents[4] for n in names], args.out)
        return
    if args.game is None:
        ap.error('game or --edition is required')
    args.out.mkdir(parents=True, exist_ok=True)
    key = rsa_key(args.game / 'Binaries/Danielle/x64/Release/PreyDll.dll')
    blobs = {}            # fnv(dxbc container) -> (size, stage, source)
    tails = {}            # fnv(remainder after the 12-byte header) -> fnv(container)
    flags_seen = collections.Counter()
    per_file = []
    for rel in PAKS:
        pak = Pak(args.game / rel, key)
        for e in pak.entries:
            if not e.name.lower().endswith('.fxcb'):
                continue
            data = pak.read(e)
            if (zlib.crc32(data) & 0xFFFFFFFF) != e.crc:
                raise SystemExit(f'CRC mismatch {rel}:{e.name}')
            hid, version, count, directory = struct.unpack_from('<IiiI', data, 0)
            if hid != 0x4B435043 or version != 10:
                raise SystemExit(f'unexpected CResFile {e.name}: {hid:#x} v{version}')
            found = 0
            for k in range(count):
                _, packed, offset = struct.unpack_from('<III', data, directory + 12 * k)
                size, flags = packed & 0xFFFFFF, packed >> 24
                flags_seen[flags] += 1
                raw = data[offset:offset + size]
                if flags & 0x80 and len(raw) > 4:
                    out_size, = struct.unpack_from('<I', raw, 0)
                    raw = lzss(raw[4:], out_size)
                p = raw.find(b'DXBC')
                if p < 0 or p + 32 > len(raw):
                    continue
                dsize, = struct.unpack_from('<I', raw, p + 24)
                if dsize < 32 or p + dsize > len(raw):
                    continue
                container = raw[p:p + dsize]
                h = fnv64(container)
                if h not in blobs:
                    blobs[h] = (dsize, shader_stage(container), e.name)
                    if args.dump:
                        (args.out / 'dxbc').mkdir(exist_ok=True)
                        (args.out / 'dxbc' / f'{h:016x}.dxbc').write_bytes(container)
                if p + dsize != len(raw):
                    tails[fnv64(raw[p:])] = h
                found += 1
            per_file.append({'pak': rel, 'file': e.name, 'entries': count, 'dxbc': found})
        print(f'{rel}: files={sum(1 for f in per_file if f["pak"] == rel)} unique_dxbc_so_far={len(blobs)}', flush=True)
    stages = collections.Counter(v[1] for v in blobs.values())
    result = {
        'fxcb_files': len(per_file),
        'directory_entries': sum(f['entries'] for f in per_file),
        'entries_with_dxbc': sum(f['dxbc'] for f in per_file),
        'unique_dxbc': len(blobs),
        'unique_dxbc_bytes': sum(v[0] for v in blobs.values()),
        'stages': dict(stages),
        'flags': {hex(k): v for k, v in flags_seen.items()},
        'containers_with_trailing_bytes': len(tails),
    }
    if args.device_cache:
        dev = device_keys(args.device_cache)
        found = [k for k in dev if k in blobs]
        via_tail = [k for k in dev if k not in blobs and k in tails]
        missing = [k for k in dev if k not in blobs and k not in tails]
        result['device_cache'] = {'entries': len(dev), 'found_as_container': len(found), 'found_as_remainder': len(via_tail),
                                  'not_in_pak_caches': len(missing),
                                  'missing_keys': [f'{k:016x}' for k in missing[:200]]}
    (args.out / 'shader-cache-inventory.json').write_text(json.dumps({'summary': result, 'files': per_file}, indent=1), encoding='utf-8')
    (args.out / 'shader-cache-keys.txt').write_text(
        ''.join(f'{h:016x} {v[0]} {v[1]} {v[2]}\n' for h, v in sorted(blobs.items())), encoding='utf-8')
    print(json.dumps(result, indent=1))


if __name__ == '__main__':
    main()
