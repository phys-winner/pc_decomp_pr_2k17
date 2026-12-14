"""Side-by-side instruction evidence for live settings and outstanding kernels."""
import difflib
import json
from pathlib import Path
from edition_match import Image, DEFAULT_MC

ROOT=Path(__file__).resolve().parents[1]
SITES=(0x18039FCA5,0x18158B4A4,0x18050ABC0,0x18157C9C0,
       0x181588431,0x181568212,0x1815D8F30,0x1813831C0,
       0x181273F90,0x1817177E0,0x181827F40,0x1818275A7,
       0x180DF2BE0,0x180DF42D0,0x181395FF0,0x181716142,
       0x180FE975E,0x180FEF6F3,0x18036FA20,0x180241360)


def main():
    base,moon=Image(ROOT/'build/ida/PreyDll.dll'),Image(DEFAULT_MC)
    funcs={int(x['base_va'],16):x for x in json.loads((ROOT/'build/edition/function_map.json').read_text())['functions']}
    sites={int(x['base_va'],16):x for x in json.loads((ROOT/'build/edition/whiplash_map.json').read_text())['sites']}
    result=[]
    for pc in SITES:
        owner=base.owner(pc) or pc
        candidate=funcs.get(owner)
        if not candidate:
            s=sites.get(pc,{})
            target=int(s['whiplash_va'],16) if s.get('whiplash_va') else None
            owner=pc
        else:
            target=int(candidate['whiplash_va'],16)
        row=dict(site=hex(pc),base=hex(owner),whiplash=hex(target) if target else None)
        if target:
            a,b=base.instructions(owner),moon.instructions(target)
            row.update(base_instructions=[f'{i[0]:#x} {i[4]}' for i in a],
                       whiplash_instructions=[f'{i[0]:#x} {i[4]}' for i in b],
                       masked_equal=[i[1] for i in a]==[i[1] for i in b])
        result.append(row)
    out=ROOT/'build/whiplash-features'
    (out/'live-audit.json').write_text(json.dumps(result,indent=2)+'\n')
    lines=[]
    for r in result:
        lines += [f'## {r["site"]}: {r["base"]} -> {r["whiplash"]}', '']
        if r['whiplash']:
            lines += ['Base:','```text',*r['base_instructions'],'```','Whiplash:','```text',*r['whiplash_instructions'],'```','']
        print(r['site'],r['whiplash'],r.get('masked_equal'),flush=True)
    (out/'live-disassembly.md').write_text('\n'.join(lines),encoding='utf-8')


if __name__=='__main__':
    main()
