"""Extract owner-supplied Whiplash movies and inventory retail hash/rule coverage.

Writes only private build outputs. No device or PAK mutations.
"""
import json
import zlib
from pathlib import Path
from gfx_mods import fnv1a
from gfx_rules import RULES
from prey_pak import Pak, rsa_key
from prey_editions import edition

ROOT = Path(__file__).resolve().parents[1]


def main():
    dll = edition('whiplash')['dll']
    game = dll.parents[4]
    out = ROOT / 'build/whiplash-features/gfx'
    out.mkdir(parents=True, exist_ok=True)
    key = rsa_key(dll)
    movies, failures = [], []
    # Precache/patch.pak overrides GameData movies on device. Keep patches last.
    paths = sorted((game / 'GameSDK').rglob('*.pak')) + sorted((game / 'Localization').rglob('*.pak'))
    paths.sort(key=lambda p: p.name.lower() == 'patch.pak')
    for path in paths:
        try:
            pak = Pak(path, key)
        except (ValueError, AssertionError) as exc:
            failures.append(dict(pak=str(path.relative_to(game)), error=str(exc)))
            print(f'PAK_UNREADABLE {path.name}: {exc}', flush=True)
            continue
        try:
            for entry in pak.entries:
                if not entry.name.lower().endswith('.gfx'):
                    continue
                data = pak.read(entry)
                assert len(data) == entry.usize and zlib.crc32(data) == entry.crc
                dest = out / path.stem / entry.name.replace('\\', '/')
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(data)
                name = dest.name
                retail = ROOT / 'build/gfx/dump' / name
                same = retail.exists() and retail.read_bytes() == data
                row = dict(pak=str(path.relative_to(game)), movie=entry.name,
                           length=len(data), fnv1a=f'{fnv1a(data):016x}',
                           base_identical=same, base_rules=len(RULES.get(name, [])),
                           extracted=str(dest.relative_to(ROOT)))
                movies.append(row)
                print(f'GFX {name} bytes={len(data)} identical={same}', flush=True)
        finally:
            pak.f.close()
    (out.parent / 'gfx-movies.json').write_text(json.dumps(movies, indent=2)+'\n')
    (out.parent / 'gfx-failures.json').write_text(json.dumps(failures, indent=2)+'\n')
    print(f'GFX_INVENTORY movies={len(movies)} paks={len(paths)} unreadable={len(failures)}', flush=True)


if __name__ == '__main__':
    main()
