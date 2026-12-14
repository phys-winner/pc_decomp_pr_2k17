"""Collect private shader inputs, verify host payloads against an RDVK cache, or compile all keys.

collect GAME_DIR [GAME_DIR ...] (or --edition all) checks every original occurrence
against its content-addressed dump, reusing existing files. verify CACHE translates its records; compile translates shaderlib-keys.txt. Build the host
executable first with tools/shaderlib_host/build.py. Outputs default to build/shader-offline.
"""
import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path
import struct
import subprocess
import time
import zlib

from shader_cache_inventory import PAKS, Pak, fnv64, lzss, rsa_key, shader_stage

SHADER_PAKS = [*PAKS, "Engine/ShadersBin_D3D11.pak", "Engine/Shaders.pak"]

DEFAULT = Path(__file__).resolve().parents[1] / "build/shader-offline"


def containers(data):
    """Skip incidental DXBC strings in the DLL. Check the header, table and stage chunk."""
    pos = 0
    while (at := data.find(b"DXBC", pos)) >= 0:
        pos = at + 4
        if at + 32 > len(data):
            continue
        version, size, count = struct.unpack_from("<III", data, at + 20)
        if version != 1 or not 0 < count <= 32 or not 32 + 4 * count <= size <= len(data) - at:
            continue
        offsets = struct.unpack_from(f"<{count}I", data, at + 32)
        for off in offsets:
            if not 32 + 4 * count <= off <= size - 8:
                break
            n, = struct.unpack_from("<I", data, at + off + 4)
            if n > size - off - 8 or (data[at+off:at+off+4] in (b"SHEX", b"SHDR") and n < 8):
                break
        else:
            blob = data[at:at + size]
            if shader_stage(blob) != "?":
                yield blob
                pos = at + size


def pak_blobs(game, dll):
    key = rsa_key(dll)
    for rel in SHADER_PAKS:
        pak = Pak(game / rel, key)
        try:
            for e in pak.entries:
                data = pak.read(e)
                if zlib.crc32(data) != e.crc:
                    raise ValueError(f"CRC mismatch {rel}:{e.name}")
                if not e.name.lower().endswith(".fxcb"):
                    yield from containers(data)
                    continue
                magic, version, count, directory = struct.unpack_from("<4siiI", data)
                if (magic != b"CPCK" or version != 10
                        or count < 0 or directory + count * 12 > len(data)):
                    raise ValueError(f"invalid cache {rel}:{e.name}")
                for i in range(count):
                    _, packed, offset = struct.unpack_from("<III", data, directory + 12 * i)
                    size = packed & 0xffffff
                    raw = data[offset:offset + size]
                    if len(raw) != size:
                        raise ValueError(f"truncated entry {e.name}:{i}")
                    if packed >> 24 & 0x80:
                        length, = struct.unpack_from("<I", raw)
                        raw = lzss(raw[4:], length)
                        if len(raw) != length:
                            raise ValueError(f"bad LZSS length {e.name}:{i}")
                    yield from containers(raw)
        finally:
            pak.f.close()
        print(f"scanned {game.name}/{rel}", flush=True)


def collect(games, out):
    if isinstance(games, Path):
        games = [games]
    dump = out / "dxbc"
    dump.mkdir(parents=True, exist_ok=True)
    seen = {}
    stages = Counter()
    inventories = []
    for game in games:
        dll = game / "Binaries/Danielle/x64/Release/PreyDll.dll"
        edition_seen = set()
        for source, blobs in (("DLL", containers(dll.read_bytes())), ("PAK", pak_blobs(game, dll))):
            before = len(seen)
            occurrences = 0
            for blob in blobs:
                key = f"{fnv64(blob):016x}"
                if key in seen:
                    if seen[key] != blob:
                        raise ValueError(f"DXBC key collision {key} in {source}")
                else:
                    path = dump / (key + ".dxbc")
                    if path.exists():
                        if path.read_bytes() != blob:
                            raise ValueError(f"conflicting cached DXBC at {path}")
                    else:
                        with path.open("xb") as f:
                            f.write(blob)
                    seen[key] = blob
                    stages[shader_stage(blob)] += 1
                edition_seen.add(key)
                occurrences += 1
            print(f"{source} occurrences={occurrences} added={len(seen)-before}", flush=True)
        inventories.append({"game": str(game), "keys": sorted(edition_seen),
                            "stages": dict(Counter(shader_stage(seen[k]) for k in edition_seen)),
                            "inputs": {str(p.relative_to(game)): hashlib.sha256(p.read_bytes()).hexdigest()
                                       for p in [dll, *(game / rel for rel in SHADER_PAKS)]}})
    (out / "shaderlib-inventory.json").write_text(json.dumps(inventories, indent=2), encoding="utf-8")
    (out / "shaderlib-keys.txt").write_text("".join(k + "\n" for k in sorted(seen)), encoding="ascii")
    print(f"keys={len(seen)} dxbc_bytes={sum(map(len, seen.values()))} stages={dict(stages)}")


def records(path, alignment):
    data = path.read_bytes()
    fingerprint = 0x24100001 ^ ((alignment * 0x9e3779b1) & 0xffffffff)
    if data[:16] != struct.pack("<8sII", b"RDVKSPV1", fingerprint, 0):
        raise ValueError("cache fingerprint/header mismatch")
    pos = 16
    while pos < len(data):
        magic, size, key, checksum = struct.unpack_from("<4sIQQ", data, pos)
        pos += 24
        payload = data[pos:pos + size]
        if magic != b"RSPV" or len(payload) != size or fnv64(payload) != checksum:
            raise ValueError(f"bad cache record at {pos-24}")
        yield f"{key:016x}", payload
        pos += size


def spirv_size(payload):
    bindings, = struct.unpack_from("<I", payload, 28)
    offset = 32 + 12 * bindings
    icb, = struct.unpack_from("<I", payload, offset)
    offset += 4 + icb
    words, magic = struct.unpack_from("<II", payload, offset)
    if len(payload) != offset + 4 + 4 * words or magic != 0x07230203:
        raise ValueError("invalid SPIR-V in host payload")
    return words * 4


def run(args):
    reference = list(records(args.cache, args.alignment)) if args.command == "verify" else []
    if args.command == "verify":
        keys = [k for k, _ in reference]
    else:
        keys = (args.out / "shaderlib-keys.txt").read_text(encoding="ascii").splitlines()
    if not keys:
        raise ValueError("empty input")
    if args.command == "signatures":
        subprocess.run([args.exe or args.out / "host/shaderlib.exe", "signatures", args.out / "dxbc", "."],
                       input="".join(k + "\n" for k in keys), text=True, check=True)
        return 0
    dest = args.out / f"payload-{args.alignment}"
    exe = args.exe or args.out / "host/shaderlib.exe"
    start = time.perf_counter()
    translated = subprocess.run([exe, str(args.alignment), args.out / "dxbc", dest],
                                input="".join(k + "\n" for k in keys), text=True, capture_output=True)
    log = args.out / f"translation-{args.alignment}.log"
    log.write_text(translated.stdout + translated.stderr, encoding="utf-8")
    if translated.returncode:
        print(translated.stderr)
        translated.check_returncode()
    seconds = time.perf_counter() - start
    total = mismatches = 0
    for i, key in enumerate(keys):
        actual = (dest / (key + ".rspv")).read_bytes()
        total += spirv_size(actual)
        if reference and actual != reference[i][1]:
            expected = reference[i][1]
            off = next((j for j, (a, b) in enumerate(zip(actual, expected)) if a != b),
                       min(len(actual), len(expected)))
            print(f"{key} offset={off} lengths={len(actual)}/{len(expected)} "
                  f"host={actual[off:off+8].hex()} cache={expected[off:off+8].hex()}")
            mismatches += 1
    print(f"compiled={len(keys)} failures=0 seconds={seconds:.3f} spirv_bytes={total}")
    if reference:
        print(f"identical={len(keys)-mismatches}/{len(keys)}")
    return bool(mismatches)


HEADER = struct.Struct("<8sII")
VARIANT = struct.Struct("<III")  # alignment, count, absolute index offset
ENTRY = struct.Struct("<QQIIII")  # key, secondary hash, DXBC bytes, absolute offset, packed and raw bytes
MAGIC = b"RDVKSL01"
TAG = 0x24100001
ALIGNMENTS = (4, 16, 64, 256)


def library_records(path):
    """Validated indexed records, keyed by (SSBO alignment, DXBC hash)."""
    data = path.read_bytes()
    magic, tag, count = HEADER.unpack_from(data)
    if (magic, tag) != (MAGIC, TAG) or not 1 <= count <= len(ALIGNMENTS):
        raise ValueError("bad library header")
    dirs = [VARIANT.unpack_from(data, HEADER.size + i * VARIANT.size) for i in range(count)]
    alignments = [a for a, _, _ in dirs]
    if alignments[0] != 4 or alignments != sorted(set(alignments)):
        raise ValueError("bad library variant order")
    payload_start = HEADER.size + count * VARIANT.size + sum(n for _, n, _ in dirs) * ENTRY.size
    expected_index = HEADER.size + count * VARIANT.size
    result = {}
    for alignment, n, index in dirs:
        if index != expected_index:
            raise ValueError("bad library index offset")
        expected_index += n * ENTRY.size
        last_key = -1
        if alignment not in ALIGNMENTS or index + n * ENTRY.size > len(data):
            raise ValueError("bad library index")
        for j in range(n):
            key, second, size, offset, packed, raw = ENTRY.unpack_from(data, index + j * ENTRY.size)
            if key <= last_key or offset < payload_start or offset + packed > len(data):
                raise ValueError("bad library key order/payload range")
            last_key = key
            compressed = data[offset:offset + packed]
            payload = zlib.decompress(compressed)
            if len(compressed) != packed or len(payload) != raw or struct.unpack_from("<IQ", payload) != (size, second):
                raise ValueError("bad library payload")
            spirv_size(payload)
            identity = alignment, f"{key:016x}"
            if identity in result:
                raise ValueError("duplicate library record")
            result[identity] = (second, size, compressed, payload)
    return result


def verify_base_records(base, merged):
    original = library_records(base)
    actual = library_records(merged)
    for identity, record in original.items():
        if actual.get(identity) != record:
            raise ValueError(f"base record changed: {identity}")
    print(f"base_records_identical={len(original)}")


def pack(out, delta_limit):
    keys = (out / "shaderlib-keys.txt").read_text(encoding="ascii").splitlines()
    if not keys or keys != sorted(set(keys)):
        raise ValueError("manifest must be nonempty, unique and sorted")
    variants = {a: [] for a in ALIGNMENTS}
    for key in keys:
        base = (out / "payload-4" / (key + ".rspv")).read_bytes()
        for a, rows in variants.items():
            raw = base if a == 4 else (out / f"payload-{a}" / (key + ".rspv")).read_bytes()
            if a != 4 and raw == base:
                continue
            spirv_size(raw)
            size, second = struct.unpack_from("<IQ", raw)
            if raw[:12] != base[:12]:
                raise ValueError(f"inconsistent shader identity {key}")
            rows.append((int(key, 16), second, size, zlib.compress(raw, 9), len(raw)))
    shipped = {}
    for a, rows in variants.items():
        compressed = sum(len(row[3]) for row in rows)
        cost = VARIANT.size + ENTRY.size * len(rows) + compressed
        ship = a == 4 or delta_limit is None or cost < delta_limit
        print(f"alignment={a} entries={len(rows)} deflate={compressed} indexed_bytes={cost} ship={ship}")
        if ship:
            shipped[a] = rows
    position = HEADER.size + VARIANT.size * len(shipped)
    payload_offset = position + ENTRY.size * sum(map(len, shipped.values()))
    # Keep each index independently searchable by alignment. Equal compressed records
    # share a payload offset; a differing delta always gets its own exact payload.
    offsets = {}
    unique = []
    for a, rows in shipped.items():
        aliases = saved = 0
        for key, _, _, packed, raw_len in rows:
            identity = (key, raw_len, packed)
            if identity in offsets:
                aliases += 1
                saved += len(packed)
            else:
                offsets[identity] = payload_offset
                unique.append(packed)
                payload_offset += len(packed)
        print(f"alignment={a} aliases={aliases} saved_bytes={saved}")
    dest = out / "rdvk-shaderlib.bin"
    tmp = dest.with_suffix(".tmp")
    with tmp.open("wb") as f:
        f.write(HEADER.pack(MAGIC, TAG, len(shipped)))
        for a, rows in shipped.items():
            f.write(VARIANT.pack(a, len(rows), position))
            position += ENTRY.size * len(rows)
        for rows in shipped.values():
            for key, second, size, packed, n in rows:
                f.write(ENTRY.pack(key, second, size, offsets[key, n, packed], len(packed), n))
        for packed in unique:
            f.write(packed)
    verify_library(out, tmp)
    base_library = out / "rdvk-shaderlib-base.bin"
    if base_library.exists():
        verify_base_records(base_library, tmp)
    tmp.replace(dest)


def verify_library(out, path):
    data = path.read_bytes()
    magic, tag, variants = HEADER.unpack_from(data)
    if (magic, tag) != (MAGIC, TAG) or not 1 <= variants <= len(ALIGNMENTS):
        raise ValueError("bad library header")
    keys = (out / "shaderlib-keys.txt").read_text(encoding="ascii").splitlines()
    stages = {"VS": 16, "HS": 17, "DS": 18, "GS": 19, "PS": 20, "CS": 21}
    dirs = list(VARIANT.iter_unpack(data[HEADER.size:HEADER.size + variants * VARIANT.size]))
    if dirs[0][0] != 4 or [a for a, _, _ in dirs] != sorted(set(a for a, _, _ in dirs)):
        raise ValueError("bad variant order")
    indices = HEADER.size + variants * VARIANT.size
    payload = indices + ENTRY.size * sum(n for _, n, _ in dirs)
    seen_offsets = {}
    for alignment, n, index in dirs:
        if indices != index or alignment not in ALIGNMENTS:
            raise ValueError("bad index offset/alignment")
        indices += n * ENTRY.size
        rows = iter(ENTRY.iter_unpack(data[index:indices]))
        for hexkey in keys:
            expect = (out / f"payload-{alignment}" / (hexkey + ".rspv")).read_bytes()
            if alignment != 4 and expect == (out / "payload-4" / (hexkey + ".rspv")).read_bytes():
                continue
            key, second, size, offset, compressed, raw = next(rows)
            if alignment == 4:
                dxbc = (out / "dxbc" / (hexkey + ".dxbc")).read_bytes()
                h = 0x84222325cbf29ce4
                for b in dxbc:
                    h = ((h ^ b) * 1099511628211) & 0xffffffffffffffff
                h ^= ((1 + stages[shader_stage(dxbc)]) * 0x9e3779b97f4a7c15) & 0xffffffffffffffff
                if len(dxbc) != size or fnv64(dxbc) != key or h != second:
                    raise ValueError(f"DXBC identity mismatch {hexkey}")
            identity = (key, second, size, compressed, raw)
            if offset == payload:
                seen_offsets[offset] = identity
                payload += compressed
            elif seen_offsets.get(offset) != identity:
                raise ValueError(f"bad alias {alignment}/{hexkey}")
            if (key != int(hexkey, 16) or raw != len(expect)
                    or (size, second) != struct.unpack_from("<IQ", expect)
                    or zlib.decompress(data[offset:offset + compressed]) != expect):
                raise ValueError(f"library mismatch {alignment}/{hexkey}")
        if next(rows, None) is not None:
            raise ValueError("extra index entry")
    if payload != len(data):
        raise ValueError("library length mismatch")
    print(f"verified variants={variants} keys={len(keys)} bytes={len(data)} sha256={hashlib.sha256(data).hexdigest()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=DEFAULT)
    sub = parser.add_subparsers(dest="command", required=True)
    collect_cmd = sub.add_parser("collect")
    collect_cmd.add_argument("game", type=Path, nargs="*")
    collect_cmd.add_argument("--edition", choices=("base", "whiplash", "all"))
    for name in ("verify", "compile", "signatures"):
        cmd = sub.add_parser(name)
        cmd.add_argument("--alignment", type=int, default=4)
        cmd.add_argument("--exe", type=Path)
        if name == "verify":
            cmd.add_argument("cache", type=Path)
    pack_cmd = sub.add_parser("pack", help="pack and verify compiled payloads for alignments 4,16,64,256")
    pack_cmd.add_argument("--delta-limit", type=int, help="optional exclusive byte limit per delta (default: ship all)")
    sub.add_parser("verify-library")
    args = parser.parse_args()
    if args.command == "pack":
        pack(args.out, args.delta_limit)
        return 0
    if args.command == "verify-library":
        verify_library(args.out, args.out / "rdvk-shaderlib.bin")
        return 0
    if args.command == "collect":
        games = args.game
        if args.edition:
            from prey_editions import edition
            games += [edition(n)["dll"].parents[4] for n in
                      (("base", "whiplash") if args.edition == "all" else (args.edition,))]
        if not games:
            parser.error("collect requires game directories or --edition")
        collect(games, args.out)
        return 0
    return run(args)


if __name__ == "__main__":
    raise SystemExit(main())
