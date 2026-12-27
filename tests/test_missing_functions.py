"""Every code address the game can name has a lifted function, a host function or a jump shape the host follows.

A miss ends the game with `STOP missing static target`: Mooncrash 0x181796460, the question "Reset to Defaults" declined
(tools/lift_orphans.py lifts what config/Whiplash.orphan_entries.txt lists, tools/lift_extras.py does it for the base game)."""
import bisect
from pathlib import Path
import re
import struct
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import lift_one_whiplash as one
import lift_orphans
from prey_editions import edition

FOUND = [int(x, 16) for x in '''180AF4334 180AF9E50 180DA0CC0 180E78260 180E7B0CF 180E7CD4E 180ED8210 180EE0340 181121580 181283A70 18135C370 1814AD180
181796460 181822E00 181823850 181823CE0 1818250B0 181D3F820 181D5ED40 181D5F8D0 181D60C20 181D6DD40 181D88C40 181D89100'''.split()]
TAKEN = re.compile(rb'GVA\(0x(18[0-9A-F]{7})\)\);\s*/\* [0-9A-F]+: (?:lea|mov)')
CALLED = re.compile(rb'\bdispatch(?:_jmp)?\(c, 0x(18[0-9A-F]{7})ull\)')
TABLE = re.compile(r'\{ 0x([0-9A-F]+)ull, L_')


def table(path):
    if not path.is_file():
        pytest.skip('no lifted sources')
    return {int(x, 16) for x in TABLE.findall(path.read_text(encoding='utf-8'))}


def host_blocks():
    """Single addresses of the base game with host code: `case` lines of prey_switch_block and branches of dispatch / dispatch_image."""
    host = ROOT / 'android/host'
    text = ''.join((host / n).read_text(encoding='utf-8') for n in ('prey_switch_blocks.c', 'prey_menu_jump.c'))
    cases = {int(x, 16) for x in re.findall(r'case (?:UINT64_C\()?0x(18[0-9A-Fa-f]{7})(?:ull)?\)?: return ', text)}
    boot = (host / 'bootstrap.c').read_text(encoding='utf-8')
    single = {0x181455A88, 0x1813A7C70, 0x1813A7C80, 0x181B52400}
    assert all(re.search(r'target == UINT64_C\(0x%X\)' % a, boot) for a in single)
    return cases | single


def host_answers(code_at, a, known, depth=0):
    """What dispatch_image in bootstrap.c does with an address that has no entry: known shapes, whose target must exist."""
    code = code_at(a)
    if code[:2] == b'\xff\x89' and code[6] == 0xC3 or code[:4] == b'\x48\x8b\x01\xff' and code[4] in (0x60, 0xA0) \
            or code[:5] == b'\x49\x8b\xc8\x49\xff' and code[5] in (0x60, 0xA0):
        return True
    for prefix, n in ((b'', 5), (b'\x48\x83\xc1', 9), (b'\x48\x81\xc1', 12), (b'\x48\x8b\x09', 8), (b'\x48\x8b\x49', 9), (b'\x48\x8b\x89', 12)):
        if code.startswith(prefix) and code[n - 5] == 0xE9:
            to = a + n + struct.unpack_from('<i', code, n - 4)[0]
            return to in known or depth < 3 and prefix[:2] != b'\x48\x83' and prefix[:2] != b'\x48\x81' and host_answers(code_at, to, known, depth + 1)
    return False


@pytest.fixture(scope='module', params=('base', 'whiplash'))
def game(request):
    pefile = pytest.importorskip('pefile')
    selected = edition(request.param)
    if not selected['dll'].exists():
        pytest.skip('game DLL missing')
    pe = pefile.PE(str(selected['dll']), fast_load=True)
    pe.parse_data_directories([5])
    known = table(selected['generated'] / 'recomp_dispatch.c')
    if request.param == 'base':
        known |= table(ROOT / 'generated/host/prey_extra_lifted.c')
    return request.param, selected, pe, bytes(pe.get_memory_mapped_image()), known


def misses(game, addresses):
    name, selected, pe, image, known = game
    base = pe.OPTIONAL_HEADER.ImageBase
    code = [(base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize) for s in pe.sections if s.Characteristics & 0x20000000]
    left = {a for a in addresses if a not in known and any(lo <= a < hi for lo, hi in code)}
    if name == 'base':                  # Mooncrash has no host code for single addresses, so there every one needs an entry
        known = known | host_blocks()
        left = {a for a in left - known if not host_answers(lambda at: image[at - base:at - base + 12], a, known)}
    return sorted(map(hex, left))


def test_every_listed_entry_is_callable(game):
    left = misses(game, lift_orphans.read_orphans(game[1]['orphans']))
    if game[0] == 'base' and left:      # the base list also names switch arms; their own function jumps to them with a goto
        text = ''.join(p.read_text(encoding='utf-8') for p in sorted(game[1]['generated'].glob('recomp_funcs_*.c')))
        left = [a for a in left if 'case 0x%Xull: goto L_%012X;' % (int(a, 16), int(a, 16)) not in text]
    assert left == []


def test_a_jump_shape_needs_a_function_at_its_end():
    code = {0x1000: b'\x48\x8b\x09\xe9\xf8\x0f\x00\x00', 0x2000: b'\xe9\xfb\x0f\x00\x00', 0x3000: b'\x90'}
    code_at = lambda a: code[a].ljust(12, b'\xcc')
    assert host_answers(code_at, 0x1000, {0x2000}) and host_answers(code_at, 0x1000, {0x3000})
    assert not host_answers(code_at, 0x1000, set()) and not host_answers(code_at, 0x3000, {0x1000, 0x2000})


def test_nothing_the_code_names_is_missing(game):
    """Pointers in the image, function extents, and every address that lifted code takes, calls or jumps to."""
    name, selected, pe, image, _ = game
    named = {struct.unpack_from('<Q', image, r.rva)[0] for b in pe.DIRECTORY_ENTRY_BASERELOC for r in b.entries if r.type == 10}
    named.update(int(line.split()[0], 16) for line in selected['catalog'].read_text().splitlines() if line.startswith('0x'))
    units = sorted(selected['generated'].glob('recomp_funcs_*.c'))
    for path in units + ([ROOT / 'generated/host/prey_extra_lifted.c'] if name == 'base' else []):
        text = path.read_bytes()
        named.update(int(x, 16) for x in TAKEN.findall(text) + CALLED.findall(text))
    assert len(units) > 600 and len(named) > 100000
    assert misses(game, named) == []


def test_no_lea_in_the_code_bytes_names_a_missing_function(game):
    """The same question without the lifter: every `lea reg, [rip+d]` pattern in the DLL's code. Hits inside a function are labels or data."""
    name, _, pe, image, known = game
    base = pe.OPTIONAL_HEADER.ImageBase
    pe.parse_data_directories([3])
    extents = sorted((base + f.struct.BeginAddress, base + f.struct.EndAddress) for f in pe.DIRECTORY_ENTRY_EXCEPTION)
    starts = [lo for lo, _ in extents]

    def inside(a):
        i = bisect.bisect_right(starts, a) - 1
        return i >= 0 and starts[i] < a < extents[i][1]
    named = set()
    for s in pe.sections:
        if s.Characteristics & 0x20000000:
            lo = s.VirtualAddress
            for m in re.finditer(rb'(?=[\x48-\x4b\x4c-\x4f]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d](....))', image[lo:lo + s.Misc_VirtualSize], re.S):
                named.add(base + lo + m.start() + 7 + struct.unpack('<i', m[1])[0])
    assert len(named) > 10000
    assert misses(game, {a for a in named if not inside(a)}) == []


def test_new_unit_is_what_the_dll_holds():
    selected = edition('whiplash')
    known = table(selected['generated'] / 'recomp_dispatch.c')
    assert set(FOUND) <= known and set(FOUND) <= set(lift_orphans.read_orphans(selected['orphans']))
    unit = next((p for p in sorted(selected['generated'].glob('recomp_funcs_*.c'), reverse=True)
                 if p.read_text(encoding='utf-8').startswith(lift_orphans.MARK)), None)
    if unit is None:
        pytest.skip('a full lift holds the entries in the ordinary units')
    text = unit.read_text(encoding='utf-8')
    own = {int(x, 16) for x in re.findall(r'^void L_([0-9A-F]+)\(CPU \*c\)$', text, re.M)}
    assert own == set(FOUND) and 'RECOMP_TODO' not in text
    assert (selected['restricted'] / unit.name).read_text(encoding='utf-8').count('(CPU *restrict c)\n') == len(own)
    header = (selected['generated'] / 'recomp_funcs.h').read_text(encoding='utf-8')
    assert not any('L_%012X(' % va in header for va in own)           # it is in every object's stamp
    if not selected['dll'].exists():
        pytest.skip('game DLL missing')
    data, base, size, _, sections, *_ = one.generate64.read_pe(selected['dll'])
    read_va = one.generate64.make_reader(data, base, sections)
    lifter = one.EntryLifter(image_size=size, read_va=read_va, image_base=base)
    bodies, more = lift_orphans.lift(lifter, read_va, sorted(own), known - own, lambda a: base <= a < 0x181DB0A1F)
    assert more == {} and set(bodies) == own
    bounds = sorted(known)
    for va, body in bodies.items():
        steps = re.findall(r'/\* ([0-9A-F]{12}): (.*?) \*/', body)
        assert steps and all(row in text for row in ('/* %s: %s */' % s for s in steps))
        assert int(steps[0][0], 16) == va and int(steps[-1][0], 16) < bounds[bisect.bisect_right(bounds, va)]
        last = steps[-1][1].split()[0]
        assert last in ('jmp', 'ret'), (hex(va), steps[-1])


def test_lift_follows_what_a_new_function_needs():
    """A wanted function that jumps to and takes the address of functions nobody has brings them along."""
    code = {0x1000: b'\x48\x8d\x05\x19\x00\x00\x00' + b'\xe9\x34\x00\x00\x00', 0x1020: b'\xc3', 0x1030: b'\xc3', 0x1040: b'\xc3', 0x1050: b'\xc3'}
    memory = bytearray(b'\xcc' * 0x100)
    for va, data in code.items():
        memory[va - 0x1000:va - 0x1000 + len(data)] = data
    read_va = lambda va, n: bytes(memory[va - 0x1000:va - 0x1000 + n])
    lifter = one.EntryLifter(image_size=0x2000, read_va=read_va, image_base=0)
    bodies, refs = lift_orphans.lift(lifter, read_va, [0x1000], {0x1030, 0x1050}, lambda a: 0x1000 <= a < 0x1100)
    assert set(bodies) == {0x1000, 0x1020, 0x1040} and refs == {0x1020: 0x1000, 0x1040: 0x1000}
