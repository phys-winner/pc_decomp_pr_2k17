"""Merge portable RDVK recipes captured on one or more devices into the APK seed.

Only --driver-cache replaces the opaque, GPU-specific VkPipelineCache.
"""
import argparse
import os
import struct
import subprocess
import tempfile
from pathlib import Path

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
        if magic != 0x4d575052 or size < 40 or end > len(data) or checksum(data[start + 16:end]) != expected:
            raise ValueError(f'invalid recipe at {start}')
        yield data[start:end]
        start = end


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temp:
        temp.write(data)
    os.replace(temp.name, path)


def priority_assets(assets):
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
    target = out / WARM
    captures = [target.read_bytes()] if target.exists() else []
    captures.extend(p.read_bytes() for p in args.capture)
    for device in args.device or ([] if args.capture else [None]):
        adb = ['adb'] + (['-s', device] if device else []) + ['exec-out', 'run-as', PACKAGE, 'cat']
        captures.append(subprocess.check_output(adb + ['files/' + WARM]))
        if args.driver_cache:
            name = 'rdvk-pipeline-cache.bin'
            blob = subprocess.check_output(adb + ['files/' + name])
            if len(blob) < 32:
                raise ValueError('incomplete driver cache')
            atomic_write(out / name, blob)
    unique = dict.fromkeys(record for data in captures for record in records(data))
    atomic_write(target, b''.join(unique))
    print(f'SEED records={len(unique)} bytes={target.stat().st_size}')


if __name__ == '__main__':
    main()
