"""List all Whiplash PAKs and CRC-check one decoded sample in each."""
import json
import zlib
from pathlib import Path
from prey_pak import Pak, rsa_key
from prey_editions import edition

ROOT=Path(__file__).resolve().parents[1]


def main():
    dll=edition('whiplash')['dll']
    game=dll.parents[4]
    key=rsa_key(dll)
    rows=[]
    samples=ROOT/'build/whiplash-features/pak-samples'
    samples.mkdir(parents=True,exist_ok=True)
    for path in sorted(game.rglob('*.pak')):
        row={'pak':str(path.relative_to(game))}
        try:
            pak=Pak(path,key)
            try:
                row['entries']=len(pak.entries)
                picks=[e for e in pak.entries if e.usize]
                if picks:
                    e=min(picks,key=lambda e:e.usize)
                    data=pak.read(e)
                    assert len(data)==e.usize and zlib.crc32(data)==e.crc
                    dest=samples/f'{len(rows):02d}-{path.stem}.bin'
                    dest.write_bytes(data)
                    row.update(sample=e.name,sample_bytes=len(data),crc32=f'{e.crc:08x}',extracted=str(dest.relative_to(ROOT)))
                row.update(ok=True,key_index=getattr(pak,'rsa_key_index',None))
            finally:
                pak.f.close()
        except Exception as exc:
            row.update(ok=False,error=str(exc))
        rows.append(row)
        print('PAK_CHECK',row,flush=True)
    out=ROOT/'build/whiplash-features/pak-all-check.json'
    out.write_text(json.dumps(rows,indent=2)+'\n')
    assert len(rows)==65 and all(r['ok'] for r in rows)
    print('WHIPLASH_PAKS_OK paks=65',flush=True)


if __name__=='__main__':
    main()
