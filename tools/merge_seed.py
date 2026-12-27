"""Merge recorded pipeline lists into the shipped seed.

    python -X utf8 -B tools/merge_seed.py [--write] LIST.bin [LIST.bin ...]

Each LIST is a files/rdvk-pipeline-warm.bin of a device (tools/shader_seed.py fetches it over adb and calls merge here).
Without --write only the numbers are printed; --out keeps the result in a file.  With --write
build/shader-seed/rdvk-pipeline-warm.bin is replaced (the old one stays beside it as .before).  Order: the old seed, then
the lists as named, each in the order of recording.

A recipe is written in the form that serves every driver:
  * blending: what ARM's driver (blend in the shader) and PanVK (two draws) record is turned back into the game's own
    dual-source state; the renderer makes the driver's form from it.  The game's states are taken from all lists.
  * buffers bound as words (storage alignment 64: ARM's driver only): the plain form and the form with words are both
    written.  A driver skips a form that does not fit it.
Dropped: duplicates, damaged records (everything after one, as the renderer does), recipes with a shader that the library
does not hold, blend forms that cannot be turned back."""
import argparse
import collections
import json
import os
import shutil
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SEED = ROOT / 'build/shader-seed/rdvk-pipeline-warm.bin'
PRIORITY = ROOT / 'config/rdvk-pipeline-priority.bin'
MAGIC, COMPUTE, MARK = 0x4d575052, b'RDCS', 0x4C415544
# words of the dynamic structured buffers with a fixed size: 2048*48, 256*8, 255*112, 64*4, 255*80 bytes
FIXED = {24576, 512, 7140, 64, 5100}
SRC1 = {15: 2, 16: 3, 17: 6, 18: 7}   # VkBlendFactor: SRC1_x -> SRC_x


def fnv(data):
    h = 1469598103934665603
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xffffffffffffffff
    return h


def read(path):
    data, at, out = path.read_bytes(), 0, []
    while at + 16 <= len(data):
        magic, size, total = struct.unpack_from('<IIQ', data, at)
        body = data[at + 16:at + 16 + size]
        if magic != MAGIC or len(body) != size or fnv(body) != total:
            break
        out.append(body)
        at += 16 + size
    return out, len(data) - at


def library():
    """Shader -> [bindings {binding: type}] at storage alignment 4 and 64."""
    data = (ROOT / 'build/shader-offline/rdvk-shaderlib.bin').read_bytes()
    index = {}
    for i in range(struct.unpack_from('<I', data, 12)[0]):
        align, count, offset = struct.unpack_from('<III', data, 16 + 12 * i)
        index[align] = {r[0]: r for r in struct.iter_unpack('<QQIIII', data[offset:offset + 32 * count])}
    cache = {}

    def bindings(key, align):
        row = index[align].get(key) or index[4][key]
        if row[3] not in cache:
            head = zlib.decompressobj().decompress(data[row[3]:row[3] + row[4]], 65536)
            n = struct.unpack_from('<I', head, 28)[0]
            cache[row[3]] = {b: t for t, b, _ in (struct.unpack_from('<3I', head, 32 + 12 * i) for i in range(n))}
        return cache[row[3]]
    return set(index[4]), bindings


def editions():
    """The shaders of the base game and of Mooncrash."""
    inventory = json.loads((ROOT / 'build/shader-offline/shaderlib-inventory.json').read_text())
    return (set(int(k, 16) for k in g['keys']) for g in inventory)


class Recipe:
    def __init__(self, body):
        self.shaders = struct.unpack_from('<5Q', body)
        at = 124
        inputs = struct.unpack_from('<I', body, at + 4)[0]
        at += 8 + 20 * inputs
        at += 4 + 12 * struct.unpack_from('<I', body, at)[0]
        self.head, self.blend = body[:at + 8], body[at + 8:at + 264]
        self.has_blend, self.a2c = struct.unpack_from('<II', body, at)
        self.slots, self.ssdo = [()] * 5, (0, 0)
        at += 264
        if at < len(body):
            version = struct.unpack_from('<I', body, at)[0]
            at += 4
            for stage in range(5):
                n = struct.unpack_from('<I', body, at)[0]
                self.slots[stage] = tuple(struct.unpack_from('<5I', body, at + 4 + 20 * i) for i in range(n))
                at += 4 + 20 * n
            if version == 2:
                self.ssdo = struct.unpack_from('<II', body, at)
                at += 8
        if at != len(body):
            raise ValueError('length')

    def body(self, slots=None, blend=None):
        slots = self.slots if slots is None else slots
        head = self.head
        if blend is not None:   # blend_attachment_key of a driver with dual-source blending
            key = ((fnv(blend) ^ self.a2c) * 1099511628211) & 0xffffffffffffffff
            head = head[:48] + struct.pack('<Q', key) + head[56:]
        out = head + (self.blend if blend is None else blend)
        if any(slots) or any(self.ssdo):
            out += struct.pack('<I', 2 if any(self.ssdo) else 1)
            for s in slots:
                out += struct.pack('<I', len(s)) + b''.join(struct.pack('<5I', *x) for x in s)
            if any(self.ssdo):
                out += struct.pack('<II', *self.ssdo)
        return out

    @property
    def form(self):
        """None: the game's own state, else the pass of dual_source.h."""
        seven = struct.unpack_from('<2I', self.blend, 224)
        return seven[0] if self.has_blend and seven[1] == MARK else None


def driver_forms(state):
    """What dual_source.h makes of one dual-source state: the tile form and the two draws (attachments, 256 bytes each)."""
    on, sc, dc, cop, sa, da, aop, mask = a = struct.unpack('<8I', state)
    forms = []

    def form(slot, kind):
        forms.append(struct.pack('<8I', *slot) + bytes(192) + struct.pack('<8I', kind, MARK, 0, 0, 0, 0, 0, 0))
    if not on or not mask or not any(f in SRC1 for f in (sc, dc, sa, da)):
        return forms
    if cop == 0:
        kind = (4 if aop == 3 else 5 if (aop, sa, da) == (0, 1, 18) else 0) if (sc, dc) == (1, 15) else 6 if (sc, dc, aop) == (17, 18, 3) else 0
        if kind:
            form((0, 0, 0, 0, 0, 0, 0, mask), kind)
    one = lambda f: SRC1.get(f, f)
    color2, alpha2 = sc in SRC1 or dc in SRC1, sa in SRC1 or da in SRC1
    if not alpha2 and {sc, dc} <= {0, 1, 17, 18}:
        form((on, one(sc), one(dc), cop, sa, da, aop, mask & 7), 2)
        form((on, 1, 0, 0, sa, da, aop, mask & 8), 3)
        return forms
    plain = {0, 1, 2, 3, 6, 7}
    if (color2 and (cop or sc not in plain or dc not in SRC1)) or (alpha2 and (aop or sa not in plain or da not in SRC1)):
        return forms
    form((on, 0, one(dc) if color2 else 1, 0, 0, one(da) if alpha2 else 1, 0, mask & ((7 if color2 else 0) | (8 if alpha2 else 0))), 1)
    form((on, sc, 1 if color2 else dc, cop, sa, 1 if alpha2 else da, aop, mask), 0)
    return forms


def merge(lists, write=False, out_file=None):
    """The bytes of the new seed: the old one (if any) and the recorded lists."""
    known, bindings = library()
    base, mooncrash = editions()
    files = [(p, *read(p)) for p in [PRIORITY, *([SEED] if SEED.exists() else []), *map(Path, lists)]]
    recipes = {b: Recipe(b) for _, bodies, _ in files for b in bodies if b[:4] != COMPUTE}
    # the game's dual-source states, and which pixel shader draws with which
    states, by_ps = collections.defaultdict(collections.Counter), collections.defaultdict(set)
    fixed = collections.defaultdict(set)   # (stage, binding) -> slot
    for r in recipes.values():
        if r.form is None and r.has_blend:
            for form in driver_forms(r.blend[:32]):
                states[form][r.blend] += 1
                by_ps[r.shaders[4], form].add(r.blend)
        for stage, slots in enumerate(r.slots):
            for s in slots:
                if s[3] in FIXED:
                    fixed[stage, s[0]].add(s)
    fixed = {k: next(iter(v)) for k, v in fixed.items() if len(v) == 1}
    size = lambda slots: any(s[3] not in FIXED for x in slots for s in x)

    def words(r):
        """The slots of this recipe where a storage buffer must start at a multiple of 64 bytes; None: a buffer of unknown size."""
        out = []
        for stage, key in enumerate(r.shaders):
            if not key:
                out.append(())
                continue
            plain, aligned = bindings(key, 4), bindings(key, 64)
            need = [b for b, t in aligned.items() if t in (4, 5) and plain.get(b) not in (4, 5)]
            if any((stage, b) not in fixed for b in need):
                return None
            out.append(tuple(fixed[stage, b] for b in need))
        return out

    seen, out, unknown_words = set(), [], collections.Counter()
    print(f'{"source":34} read  damaged  new  (base only / both / Mooncrash only)  +other form  duplicate  no shader  blend')
    for path, bodies, rest in files:
        n = collections.Counter()
        for body in bodies:
            if body[:4] == COMPUTE:
                key = struct.unpack_from('<Q', body, 8)[0]
                if key not in known:
                    n['absent'] += 1
                elif body in seen or not struct.unpack_from('<I', body, 16)[0]:   # the plain form comes with the APK (tools/shader_seed.py)
                    n['dup'] += 1
                else:
                    seen.add(body); out.append((path, body)); n['compute'] += 1
                continue
            r = recipes[body]
            if any(k and k not in known for k in r.shaders):
                n['absent'] += 1
                continue
            blends = [None]
            if r.form is not None:
                blends = by_ps.get((r.shaders[4], r.blend)) or list(states.get(r.blend, ()))
                if not blends:
                    n['blend'] += 1
                    continue
            wide = words(r)
            if wide is None:
                unknown_words[path.name] += 1
            fresh = False
            for blend in blends:
                forms = [r.slots]
                if not size(r.slots):
                    forms = [r.slots, [()] * 5] + ([wide] if wide and any(wide) else [])
                for i, slots in enumerate(forms):
                    b = r.body(slots, blend)
                    if b in seen:
                        continue
                    seen.add(b)
                    if path != PRIORITY or i:   # the priority list is an asset of its own
                        out.append((path, b))
                    if i or fresh:
                        n['form'] += 1
                    else:
                        fresh = True
            if not fresh:
                n['dup'] += 1
                continue
            n['new'] += 1
            keys = [k for k in r.shaders if k]
            n['base' if any(k not in mooncrash for k in keys) else 'moon' if any(k not in base for k in keys) else 'both'] += 1
            n['size'] += size(r.slots)
        print(f'{path.parent.name + "/" + path.name:34} {len(bodies):5} {rest:6}B {n["new"]:5}  {n["base"]:5} / {n["both"]:4} / {n["moon"]:4} {n["form"]:26} {n["dup"]:11} {n["absent"]:9} {n["blend"]:7}'
              + (f'   compute {n["compute"]}' if n['compute'] else '') + (f'   {n["size"]} only for one picture size' if n['size'] else ''))
    data = b''.join(struct.pack('<IIQ', MAGIC, len(b), fnv(b)) + b for _, b in out)
    print(f'result: {len(out)} recipes, {len(data)} bytes')
    if unknown_words:
        print('recipes with a word buffer of unknown size (only as recorded):', dict(unknown_words))
    if out_file:
        Path(out_file).write_bytes(data)
    if write:
        SEED.parent.mkdir(parents=True, exist_ok=True)
        if SEED.exists():
            shutil.copyfile(SEED, SEED.with_suffix('.before'))
        part = SEED.with_suffix('.part')
        part.write_bytes(data)
        os.replace(part, SEED)
        print('written to', SEED)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('lists', type=Path, nargs='+')
    parser.add_argument('--write', action='store_true')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    merge(args.lists, args.write, args.out)


if __name__ == '__main__':
    main()
