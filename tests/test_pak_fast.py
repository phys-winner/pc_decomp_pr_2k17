"""Pack kernels (android/host/prey_pak_fast.inc) against the lifted code of both editions.

The production file is compiled as it is for this PC next to the lifted functions it replaces:
Twofish-CTR, crc32 and CryPak's one-shot inflate, with random, cut and damaged input. Real pack
entries of the installed game join with PREY_PAK_ENTRIES=n (n per pack)."""
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
STEAM = Path(r'C:\Program Files (x86)\Steam\steamapps\common\Prey')
EDITIONS = {
    'base': dict(src='build/localflags-r/src', dll=STEAM / 'Binaries/Danielle/x64/Release/PreyDll.dll', game=STEAM,
                 units='0263 0264 0265 0561 0562 0566', ctr=0x181B6EFC0, block=0x181B68450, key=0x181B67E80,
                 crc=0x180E65E40, raw=0x180E77120, inflate=(0x180E68F10, 0x180E6A330), table=0x182C3A470, stubs={0x181B677F0}),
    'whiplash': dict(src='build/whiplash-localflags-r/src', dll=STEAM / 'Whiplash/Binaries/Danielle/x64/Release/PreyDll.dll',
                     game=STEAM / 'Whiplash', units='0265 0266 0267 0589 0590 0594', ctr=0x181C9E160, block=0x181C97600,
                     key=0x181C97030, crc=0x180E83C00, raw=0x180E95130, inflate=(0x180E86CD0, 0x180E880F0),
                     table=0x182DC01F0, stubs={0x181C969A0}),
}
IMPORTS = (b'memset', b'memcpy', b'memmove', b'memcmp')
BODY = re.compile(r'void L_([0-9A-F]{12})\(CPU \*(?:restrict )?c\)\n\{\n(.*?)\n\}', re.S)
CALLS = re.compile(r'L_([0-9A-F]{12})\(c\)|dispatch\(c, 0x([0-9A-F]+)ull\)')


def callbacks(edition, image):
    """The two allocator callbacks the one-shot inflate puts into its z_stream (lea rax, [rip+x])."""
    at = edition['raw'] - 0x180000000
    code = image[at:at + 0x50]
    found = [m.start() for m in re.finditer(rb'\x48\x8d\x05', code)]
    assert len(found) == 2
    return [edition['raw'] + i + 7 + struct.unpack_from('<i', code, i + 3)[0] for i in found]


def oracle(edition, image, out):
    import localflags
    bodies = {}
    for unit in edition['units'].split():
        bodies.update({int(m[1], 16): m[2] for m in BODY.finditer((ROOT / edition['src'] / f'recomp_funcs_{unit}.c').read_text())})
    zalloc, zfree = callbacks(edition, image)
    selected, stubs, todo = {}, set(), [edition[k] for k in ('ctr', 'block', 'key', 'crc', 'raw')]
    todo += [va for va in bodies if edition['inflate'][0] <= va < edition['inflate'][1]]    # switch arms
    while todo:
        va = todo.pop()
        if va in selected or va in stubs:
            continue
        if va in edition['stubs'] or va in (zalloc, zfree) or va not in bodies:
            stubs.add(va)
            continue
        selected[va] = bodies[va]
        todo += [int(a or b, 16) for a, b in CALLS.findall(bodies[va])]
    stubs -= {zalloc, zfree}
    names = sorted(selected.keys() | stubs)
    text = ['#include "cpu64.h"', '#include <stdio.h>', '#include <inttypes.h>']
    text += [f'void L_{a:012X}(CPU *);' for a in names]
    text += ['#include "localflags64.h"', localflags.RESTRICT_AFTER,
             'static void unexpected(uint64_t va) { fprintf(stderr, "UNEXPECTED_ORACLE_CALL %" PRIx64 "\\n", va); abort(); }',
             'void oracle_zalloc(CPU *c); void oracle_zfree(CPU *c);',
             *[f'void oracle_{n.decode()}(CPU *c);' for n in IMPORTS],
             '#include "instructions/cpu64_control.h"', '#include "instructions/cpu64_instructions.h"',
             'void guest_unsupported(uint64_t va, const char *t) { (void)t; unexpected(va); }',
             'void guest_unsupported_cpu(CPU *c, uint64_t va, const char *t) { (void)c; (void)t; unexpected(va); }']
    text += [f'void L_{a:012X}(CPU *c) {{ (void)c; unexpected(0x{a:X}ull); }}' for a in sorted(stubs)]
    text += [f'void L_{a:012X}(CPU *restrict c) {{\n{b}\n}}' for a, b in sorted(selected.items())]
    text += ['void (*oracle_lookup(uint64_t va))(CPU *) { switch (va) {']
    text += [f'case 0x{a:X}ull: return L_{a:012X};' for a in sorted(selected)]
    text += [f'case 0x{zalloc:X}ull: return oracle_zalloc; case 0x{zfree:X}ull: return oracle_zfree;',
             *[f'case 0x{0x1000 + i:X}ull: return oracle_{n.decode()};' for i, n in enumerate(IMPORTS)],
             'default: unexpected(va); return NULL; } }',
             'int64_t g_image_delta;',
             'void dispatch(CPU *c, uint64_t va) { oracle_lookup(va)(c); }',
             'void dispatch_jmp(CPU *c, uint64_t va) { dispatch(c, va); }',
             'void dispatch_site(CPU *c, uint64_t va, uint64_t *site) { (void)site; dispatch(c, va); }']
    (out / 'oracle.c').write_text('\n'.join(text) + '\n')


def mapped(dll):
    import pefile
    pe = pefile.PE(str(dll), fast_load=True)
    image = bytearray(pe.OPTIONAL_HEADER.SizeOfImage)
    for s in pe.sections:
        data = s.get_data()[:max(s.Misc_VirtualSize, s.SizeOfRawData)]
        image[s.VirtualAddress:s.VirtualAddress + len(data)] = data[:len(image) - s.VirtualAddress]
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
    for library in pe.DIRECTORY_ENTRY_IMPORT:       # the few C imports these functions use
        for entry in library.imports:
            if entry.name in IMPORTS:
                struct.pack_into('<Q', image, entry.address - pe.OPTIONAL_HEADER.ImageBase, 0x1000 + IMPORTS.index(entry.name))
    return bytes(image)


def real_entries(edition, path, per_pack):
    """key, iv, method, crc, packed and unpacked size, bytes as they lie in the pack (encrypted)."""
    from prey_pak import Pak, rsa_key
    key, count = rsa_key(edition['dll']), 0
    with open(path, 'wb') as f:
        for pack in sorted(edition['game'].glob('GameSDK/**/*.pak')):
            if edition['game'] == STEAM and 'Whiplash' in pack.parts:
                continue
            pak = Pak(pack, key)
            rows = [] if pak.plain else [e for e in pak.entries if e.method in (13, 14) and 0 < e.csize < 8 << 20]
            for e in rows[::max(1, len(rows) // per_pack)][:per_pack]:
                pak.f.seek(pak.data_offset(e)[0])
                f.write(struct.pack('<16s16s4I', pak.keys[~(e.crc >> 2) & 15], pak.iv(e), e.method, e.crc, e.csize, e.usize))
                f.write(pak.f.read(e.csize))
                count += 1
            pak.f.close()
    return count


@pytest.mark.parametrize('name', list(EDITIONS))
def test_kernels_match_lifted_code(name, tmp_path):
    edition = EDITIONS[name]
    zig = shutil.which('zig')
    if not zig or not edition['dll'].exists() or not (ROOT / edition['src']).is_dir():
        pytest.skip('zig, game DLL or lifted sources missing')
    out = Path(os.environ.get('PREY_PAK_TEST_DIR') or tmp_path) / name
    out.mkdir(parents=True, exist_ok=True)
    image = mapped(edition['dll'])
    (out / 'image.bin').write_bytes(image)
    oracle(edition, image, out)
    zlib = ROOT / 'third_party/zlib'
    exe = out / 'pak_fast.exe'
    build = [zig, 'cc', '-std=gnu11', '-O2', '-w', '-fno-strict-aliasing', '-fwrapv', '-fno-sanitize=undefined',
             f'-DHOT_VA(b,m)={"(m)" if name == "whiplash" else "(b)"}', f'-DKEY_VA=0x{edition["key"]:X}ull',
             f'-DBLOCK_VA=0x{edition["block"]:X}ull', f'-DTABLE_VA=0x{edition["table"]:X}ull',
             '-I', str(ROOT / 'native/runtime64'), '-I', str(ROOT / 'android/host'), '-I', str(zlib),
             str(ROOT / 'tests/test_pak_fast.c'), str(out / 'oracle.c'),
             *[str(zlib / f) for f in ('inflate.c', 'inftrees.c', 'inffast.c', 'zutil.c', 'adler32.c', 'crc32.c', 'deflate.c', 'trees.c')],
             '-o', str(exe)]
    done = subprocess.run(build, capture_output=True, text=True)
    assert not done.returncode, done.stderr[-4000:]
    args = [str(exe), str(out / 'image.bin')]
    per_pack = int(os.environ.get('PREY_PAK_ENTRIES', '0'))
    if per_pack:
        assert real_entries(edition, out / 'entries.bin', per_pack)
        args.append(str(out / 'entries.bin'))
    done = subprocess.run(args, capture_output=True, text=True, timeout=600)
    print(done.stdout[-3000:], done.stderr[-2000:])
    assert not done.returncode and 'PAK_FAST_OK' in done.stdout, done.stdout[-2000:] + done.stderr[-2000:]
