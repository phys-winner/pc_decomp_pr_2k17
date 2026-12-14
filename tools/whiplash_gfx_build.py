"""Export Whiplash AS2 and audit shared rule applicability before compilation."""
import argparse
import concurrent.futures
import json
import shutil
import subprocess
from pathlib import Path
import gfx_mods as gfx
from gfx_rules import RULES

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/whiplash-features/gfx-build'


def configure():
    gfx.DUMP=WORK/'dump'
    gfx.EXPORT=WORK/'as'
    gfx.SOURCES=WORK/'src'
    gfx.WORK=WORK/'mods'
    gfx.OUT=ROOT/'android/host/prey_whiplash_gfx_mods.inc'


def export(item):
    name, force = item
    dest=gfx.EXPORT/name[:-4]
    if force or not (dest/'scripts').exists():
        r=subprocess.run([gfx.JAVA,'-jar',str(gfx.FFDEC),'-export','script',str(dest),str(gfx.DUMP/name)],
                         capture_output=True,text=True,timeout=1800)
        assert r.returncode==0 and (dest/'scripts').exists(), (name,r.stdout[-2000:],r.stderr[-2000:])
    print('EXPORTED',name,flush=True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build',action='store_true')
    p.add_argument('--check',action='store_true')
    args=p.parse_args()
    configure()
    gfx.DUMP.mkdir(parents=True,exist_ok=True)
    inventory=json.loads((ROOT/'build/whiplash-features/gfx-movies.json').read_text())
    extra={'danielle_readyroom.gfx','danielle_mtx_store.gfx','danielle_leaderboards.gfx'}
    names=set(RULES)|extra
    canonical={n.casefold():n for n in names}
    changed=set()
    for row in inventory:
        path=ROOT/row['extracted']
        if path.name.casefold() in canonical:
            name=canonical[path.name.casefold()]
            target=gfx.DUMP/name
            if not target.exists() or target.read_bytes()!=path.read_bytes(): changed.add(name)
            shutil.copyfile(path,target)
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        list(pool.map(export,[(name,name in changed) for name in sorted(names)]))
    from whiplash_gfx_rules import rules
    selected,omitted=rules(gfx.EXPORT)
    (WORK/'omitted-rules.json').write_text(json.dumps(omitted,indent=2)+'\n')
    audit=[]
    for name in sorted(selected):
        texts={}
        for i,(path,old,new) in enumerate(selected[name]):
            file=gfx.EXPORT/name[:-4]/'scripts'/path
            if path not in texts:
                texts[path]=file.read_text(encoding='utf-8') if file.exists() else ''
            count=texts[path].count(old)
            audit.append(dict(movie=name,rule=i,script=path,matches=count))
            if count==1:
                texts[path]=texts[path].replace(old,new)
    (WORK/'rule-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
    failed=[x for x in audit if x['matches']!=1]
    print('RULE_AUDIT total',len(audit),'failed',len(failed),flush=True)
    for row in failed:
        print(row,flush=True)
    if args.build or args.check:
        assert not failed, 'adapt differing scripts before building'
        with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
            movies=list(pool.map(lambda item:gfx.build_movie(*item),sorted(selected.items())))
        assert gfx.write_generated(movies, prefix='whiplash_gfx_mod', check=args.check), 'Whiplash GFx include is stale'
        print('WHIPLASH_GFX_BUILT',len(movies),flush=True)


if __name__=='__main__':
    main()
