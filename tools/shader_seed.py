"""Merge portable RDVK recipes captured on one or more devices into the APK seed (tools/merge_seed.py).

Only --driver-cache replaces the opaque, GPU-specific VkPipelineCache.
"""
import argparse
import os
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

import merge_seed

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = 'com.prey.staticrecomp'
WARM = 'rdvk-pipeline-warm.bin'
PRIORITY = 'rdvk-pipeline-priority.bin'


def checksum(data):
    value = 1469598103934665603
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return value


def records(data):
    start = 0
    while start < len(data):
        if len(data) - start < 16:
            raise ValueError(f'torn recipe header at {start}')
        magic, size, expected = struct.unpack_from('<IIQ', data, start)
        end = start + 16 + size
        if magic != 0x4d575052 or size < 20 or end > len(data) or checksum(data[start + 16:end]) != expected:
            raise ValueError(f'invalid recipe at {start}')
        yield data[start:end]
        start = end


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temp:
        temp.write(data)
    os.replace(temp.name, path)


def compute_recipes():
    """One recipe for every compute shader of the library (pipeline.cpp, warm_parse of WarmCompute): the renderer builds
    them before the game dispatches one.  Two dynamic structured buffers are bound as words where a storage buffer must
    start at a multiple of more than their stride allows: t23 of the tiled light shaders (64 * 4 bytes, created at
    0x180F5E1A8) and t0 of the light culling (255 * 80 bytes, 0x180FC08DE).  A GPU that needs no such slot builds the plain
    shader.  Slots that follow the size of the picture (the light lists of the culling on Mali, over 65,536 words: 8 for
    each 8x8 tile) are not known here: the renderer records them on the device."""
    lib = (ROOT / 'build/shader-offline/rdvk-shaderlib.bin').read_bytes()
    if lib[:8] != b'RDVKSL01':
        raise ValueError('invalid shader library')
    out = bytearray()
    for i in range(struct.unpack_from('<I', lib, 12)[0]):
        align, count, offset = struct.unpack_from('<III', lib, 16 + 12 * i)
        if align != 4:
            continue
        for key, _, _, at, packed, _ in struct.iter_unpack('<QQIIII', lib[offset:offset + count * 32]):
            head = zlib.decompressobj().decompress(lib[at:at + packed], 4096)
            stage, _, _, _, n = struct.unpack_from('<5I', head, 12)
            if stage != 0x20:
                continue
            bindings = {struct.unpack_from('<3I', head, 32 + 12 * b)[1] for b in range(n)}
            words = {832 + 23: 64, **({832: 255 * 20} if key == 0x7b24c3da429b10f6 else {})}
            slots = [(b, 42, 0, words[b], 0) for b in sorted(bindings & set(words))]
            payload = struct.pack('<IIQI', 0x53434452, 1, key, len(slots)) + b''.join(struct.pack('<5I', *s) for s in slots)
            out += struct.pack('<IIQ', 0x4d575052, len(payload), checksum(payload)) + payload
    if not out:
        raise ValueError('no compute shader in the library')
    return bytes(out)


def priority_assets(assets):
    (assets / 'rdvk-pipeline-compute.bin').write_bytes(compute_recipes())
    priority = (ROOT / 'config' / PRIORITY).read_bytes()
    shaders = {}
    for record in records(priority):
        for stage, key in enumerate(struct.unpack_from('<5Q', record, 16)):
            if key:
                shaders[key] = stage
    bundle = bytearray()
    # Resolve the hashes against the existing library's alignment-4 base index.
    # Only identities travel in this asset, the selected GPU translation stays in shaderlib.
    with (ROOT / 'build/shader-offline/rdvk-shaderlib.bin').open('rb') as lib:
        header = lib.read(16)
        if header[:8] != b'RDVKSL01':
            raise ValueError('invalid shader library')
        for _ in range(struct.unpack_from('<I', header, 12)[0]):
            align, count, offset = struct.unpack('<III', lib.read(12))
            if align == 4:
                break
        else:
            raise ValueError('missing base shader index')
        lib.seek(offset)
        for key, second, size, _, _, _ in struct.iter_unpack('<QQIIII', lib.read(count * 32)):
            if key in shaders:
                bundle += struct.pack('<QQII', key, second, size, shaders.pop(key))
    if shaders:
        raise ValueError(f'priority shaders missing from library: {shaders}')
    (assets / PRIORITY).write_bytes(priority)
    (assets / 'rdvk-priority-shaders.bin').write_bytes(bundle)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--device', action='append', default=[])
    parser.add_argument('--capture', type=Path, action='append', default=[])
    parser.add_argument('--driver-cache', action='store_true')
    args = parser.parse_args()
    if args.driver_cache and (len(args.device) != 1 or args.capture):
        parser.error('--driver-cache requires exactly one device')
    out = ROOT / 'build/shader-seed'
    out.mkdir(parents=True, exist_ok=True)
    captures = list(args.capture)
    with tempfile.TemporaryDirectory() as folder:
        for number, device in enumerate(args.device or ([] if args.capture else [None])):
            adb = ['adb'] + (['-s', device] if device else []) + ['exec-out', 'run-as', PACKAGE, 'cat']
            captures.append(Path(folder) / f'device-{number}.bin')
            captures[-1].write_bytes(subprocess.check_output(adb + ['files/' + WARM]))
            if args.driver_cache:
                name = 'rdvk-pipeline-cache.bin'
                blob = subprocess.check_output(adb + ['files/' + name])
                if len(blob) < 32:
                    raise ValueError('incomplete driver cache')
                atomic_write(out / name, blob)
        merge_seed.merge(captures, write=True)


if __name__ == '__main__':
    main()
