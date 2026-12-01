"""Texture formats of Prey's data, read from its encrypted PAKs with the game's own cipher
(tools/prey_pak.py; read-only, PC side).

Every *.dds and attached-alpha *.dds.a header is decoded (split mips *.dds.N carry no header).
CryEngine DDS: the standard 128-byte header; dwTextureStage (offset 124) = 'CRYF' marks the engine's
extension, whose image flags are dwReserved1 (offset 36): 0x1 cubemap, 0x2 volume, 0x400 attached
alpha, 0x800 sRGB read (EIF_SRGBRead), 0x200000 split. FourCC DX10 adds the DXGI format (offset 128).
The engine creates the resource from this format and samples it through an sRGB view when the
sRGB flag (or an *_SRGB DXGI format) is set.

usage: python -X utf8 tools/texture_inventory_pak.py GAME_DIR OUT.json
"""
import collections
import json
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prey_pak import Pak, rsa_key  # noqa: E402

FOURCC = {
    b'DXT1': 'BC1', b'DXT2': 'BC2_premul', b'DXT3': 'BC2', b'DXT4': 'BC3_premul', b'DXT5': 'BC3',
    b'ATI1': 'BC4', b'BC4U': 'BC4', b'BC4S': 'BC4_SNORM', b'ATI2': 'BC5', b'BC5U': 'BC5', b'BC5S': 'BC5_SNORM',
    b'ETC2': 'ETC2', b'EAC1': 'EAC_R11',
}
DXGI = {
    70: 'BC1_TYPELESS', 71: 'BC1', 72: 'BC1_SRGB', 73: 'BC2_TYPELESS', 74: 'BC2', 75: 'BC2_SRGB',
    76: 'BC3_TYPELESS', 77: 'BC3', 78: 'BC3_SRGB', 79: 'BC4_TYPELESS', 80: 'BC4', 81: 'BC4_SNORM',
    82: 'BC5_TYPELESS', 83: 'BC5', 84: 'BC5_SNORM', 94: 'BC6H_TYPELESS', 95: 'BC6H_UF16', 96: 'BC6H_SF16',
    97: 'BC7_TYPELESS', 98: 'BC7', 99: 'BC7_SRGB', 28: 'R8G8B8A8_UNORM', 29: 'R8G8B8A8_UNORM_SRGB',
    87: 'B8G8R8A8_UNORM', 88: 'B8G8R8X8_UNORM', 91: 'B8G8R8A8_UNORM_SRGB', 10: 'R16G16B16A16_FLOAT',
    2: 'R32G32B32A32_FLOAT', 61: 'R8_UNORM', 65: 'A8_UNORM', 49: 'R8G8_UNORM', 34: 'R16G16_FLOAT',
    41: 'R32_FLOAT', 54: 'R16_FLOAT', 56: 'R16_UNORM', 11: 'R16G16B16A16_UNORM', 26: 'R11G11B10_FLOAT',
    24: 'R10G10B10A2_UNORM', 67: 'R9G9B9E5_SHAREDEXP', 85: 'B5G6R5_UNORM', 86: 'B5G5R5A1_UNORM', 115: 'B4G4R4A4_UNORM',
}
D3DFMT = {111: 'R16_FLOAT', 112: 'R16G16_FLOAT', 113: 'R16G16B16A16_FLOAT', 114: 'R32_FLOAT', 115: 'R32G32_FLOAT',
          116: 'R32G32B32A32_FLOAT', 36: 'R16G16B16A16_UNORM', 110: 'R16G16B16A16_SNORM?'}


def uncompressed_name(pf_flags, bits, r, g, b, a):
    if pf_flags & 0x40:   # DDPF_RGB
        if bits == 32 and (r, g, b) == (0xFF0000, 0xFF00, 0xFF):
            return 'B8G8R8A8_UNORM' if pf_flags & 1 and a else 'B8G8R8X8_UNORM'
        if bits == 32 and (r, g, b) == (0xFF, 0xFF00, 0xFF0000):
            return 'R8G8B8A8_UNORM'
        if bits == 24:
            return 'B8G8R8 (24-bit, expanded by the engine)'
        if bits == 16 and (r, g, b) == (0xF800, 0x7E0, 0x1F):
            return 'B5G6R5_UNORM'
        return f'RGB{bits} masks {r:x}/{g:x}/{b:x}/{a:x}'
    if pf_flags & 0x20000:  # DDPF_LUMINANCE
        return 'L8 (R8_UNORM)' if bits == 8 else f'L{bits}'
    if pf_flags & 0x2:      # DDPF_ALPHA
        return 'A8_UNORM'
    return f'pf_flags {pf_flags:#x} bits {bits}'


def classify(h):
    if h[:4] == b'\x7c\x00\x00\x00':   # attached alpha (*.dds.a): the header without the magic
        h = b'DDS ' + h
    if len(h) < 128 or h[:4] != b'DDS ':
        return None
    height, width = struct.unpack_from('<II', h, 12)
    depth, mips = struct.unpack_from('<II', h, 24)
    image_flags, = struct.unpack_from('<I', h, 36)
    pf_flags, = struct.unpack_from('<I', h, 80)
    fourcc = h[84:88]
    bits, r, g, b, a = struct.unpack_from('<IIIII', h, 88)
    caps2, = struct.unpack_from('<I', h, 112)
    stage = h[124:128]
    cry = stage in (b'FYRC', b'CRYF')
    flags = image_flags if cry else 0
    dxgi = None
    if pf_flags & 0x4:      # DDPF_FOURCC
        if fourcc == b'DX10' and len(h) >= 148:
            dxgi, = struct.unpack_from('<I', h, 128)
            fmt = DXGI.get(dxgi, f'DXGI_{dxgi}')
        else:
            code = struct.unpack_from('<I', fourcc)[0]
            fmt = FOURCC.get(fourcc) or D3DFMT.get(code) or f'FOURCC_{fourcc!r}'
    else:
        fmt = uncompressed_name(pf_flags, bits, r, g, b, a)
    srgb = bool(flags & 0x800) or fmt.endswith('_SRGB')
    cube = bool(flags & 0x1) or bool(caps2 & 0x200)
    volume = bool(flags & 0x2) or bool(caps2 & 0x200000)
    return {'format': fmt, 'srgb': srgb, 'cube': cube, 'volume': volume, 'cry': cry, 'flags': flags,
            'w': width, 'h': height, 'mips': mips, 'dxgi': dxgi}


def main():
    game, out = Path(sys.argv[1]), Path(sys.argv[2])
    key = rsa_key(game / 'Binaries/Danielle/x64/Release/PreyDll.dll')
    paks = sorted(p for p in game.rglob('*.pak') if 'whiplash' not in str(p).lower())
    totals = collections.Counter()
    per_pak = {}
    examples = {}
    unread = []
    bad_headers = 0
    methods = collections.Counter()
    for path in paks:
        rel = path.relative_to(game).as_posix()
        try:
            pak = Pak(path, key)
        except Exception as error:  # noqa: BLE001 - recorded, not hidden
            unread.append({'pak': rel, 'error': repr(error)})
            print(f'UNREAD {rel}: {error!r}', flush=True)
            continue
        counter = collections.Counter()
        for e in pak.entries:
            methods[e.method] += 1
            name = e.name.lower()
            if not (name.endswith('.dds') or name.endswith('.dds.a')):
                continue
            head = pak.read(e, 164)
            info = classify(head)
            if not info:
                bad_headers += 1
                continue
            kind = 'alpha' if name.endswith('.a') else 'color'
            label = info['format'] + ('+sRGB' if info['srgb'] and not info['format'].endswith('_SRGB') else '')
            label += ' cube' if info['cube'] else ''
            label += ' volume' if info['volume'] else ''
            counter[(label, kind)] += 1
            totals[(label, kind)] += 1
            examples.setdefault(label, e.name)
        per_pak[rel] = {f'{k[0]} [{k[1]}]': v for k, v in sorted(counter.items())}
        print(f'{rel}: entries={len(pak.entries)} dds={sum(counter.values())}', flush=True)
    # The format list the launcher states: BC family by the Vulkan format the engine samples.
    launcher = set()
    for (label, _), n in totals.items():
        base = label.split(' ')[0]
        srgb = '+sRGB' in base or base.endswith('_SRGB')
        base = base.replace('+sRGB', '').replace('_SRGB', '')
        name = {'BC1': 'BC1_RGBA', 'BC2': 'BC2', 'BC3': 'BC3', 'BC4': 'BC4', 'BC4_SNORM': 'BC4_SNORM', 'BC5': 'BC5',
                'BC5_SNORM': 'BC5_SNORM', 'BC6H_UF16': 'BC6H_UFLOAT', 'BC6H_SF16': 'BC6H_SFLOAT', 'BC7': 'BC7'}.get(base)
        if name:
            launcher.add(name + ('_SRGB' if srgb and name in ('BC1_RGBA', 'BC2', 'BC3', 'BC7') else ''))
    result = {
        'paks_read': len(per_pak), 'paks_unread': unread, 'bad_headers': bad_headers,
        'zip_methods': {str(k): v for k, v in methods.items()},
        'totals': {f'{k[0]} [{k[1]}]': v for k, v in sorted(totals.items(), key=lambda kv: -kv[1])},
        'launcher_formats': sorted(launcher), 'examples': examples, 'per_pak': per_pak,
    }
    out.write_text(json.dumps(result, indent=1), encoding='utf-8')
    print(json.dumps({k: result[k] for k in ('paks_read', 'bad_headers', 'zip_methods', 'totals', 'launcher_formats')}, indent=1))


if __name__ == '__main__':
    main()
