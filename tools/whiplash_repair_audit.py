"""Inventory base repair holes already covered by Whiplash's canonical lift."""
import json
import re
from pathlib import Path
from edition_match import Image,DEFAULT_MC,Matcher
ROOT=Path(__file__).resolve().parents[1]

def main():
    a,b=Image(ROOT/'build/ida/PreyDll.dll'),Image(DEFAULT_MC)
    a.analyze(ROOT/'build/edition');b.analyze(ROOT/'build/edition')
    funcs={int(r['base_va'],16):r for r in json.loads((ROOT/'build/edition/function_map.json').read_text())['functions']}
    sites={int(r['base_va'],16):r for r in json.loads((ROOT/'build/edition/whiplash_map.json').read_text())['sites']}
    entries={int(v,16) for v in re.findall(r'\{ 0x([0-9A-Fa-f]+)ull,', (ROOT/'generated/whiplash/recomp_dispatch.c').read_text())}
    source=(ROOT/'android/host/prey_switch_blocks.c').read_text().split('void (*prey_switch_block(uint64_t target))(CPU *)',1)[1].split('static void switch_stop',1)[0]
    pcs=sorted({int(v,16) for v in re.findall(r'case (0x[0-9A-Fa-f]+)ull:',source)})
    matcher=Matcher(a,b)
    for pc,f in funcs.items():matcher.add(pc,int(f['whiplash_va'],16),f['confidence'],f['method'])
    requests=[dict(base_va=hex(pc),kind='code' if a.owner(pc) in (None,pc) else 'mid-function instruction',containing_function=hex(a.owner(pc)) if a.owner(pc) else None,references=[]) for pc in pcs]
    matcher.targeted(requests)
    mapped={int(r['base_va'],16):r for r in matcher.site_map(requests)}
    rows=[]
    for pc in pcs:
        s=mapped.get(pc) or sites.get(pc,{})
        target=int(s.get('whiplash_va') or '0',16)
        reason=s.get('confidence','no site match')
        owner=a.owner(pc)
        f=funcs.get(owner,{})
        if not target and f.get('confidence') in ('exact-bytes','masked-equal'):
            target=int(f['whiplash_va'],16)+(pc-owner)
            reason='whole-owner '+f['confidence']
        rows.append(dict(base=hex(pc),whiplash=hex(target) if target else None,
                         canonical_entry=target in entries,evidence=reason))
    extra=[]
    for global_va in (0x18243A698,0x182B3E8E0):
        for owner,body in a.functions.items():
            refs=[r for r in body['refs'] if r[2]==global_va]
            f=funcs.get(owner,{})
            if not refs or not f:continue
            target=int(f['whiplash_va'],16)
            x,y=a.instructions(owner),b.instructions(target)
            if [r[1] for r in x]!=[r[1] for r in y]:continue
            for i,j in zip(x,y):
                if global_va in i[2]:
                    extra.append(dict(base_global=hex(global_va),whiplash_global=hex(j[2][i[2].index(global_va)]),
                                      base_owner=hex(owner),whiplash_owner=hex(target),base_pc=hex(i[0]),whiplash_pc=hex(j[0]),
                                      base_instructions=[r[4] for r in x],whiplash_instructions=[r[4] for r in y]))
                    break
            if any(r['base_global']==hex(global_va) for r in extra):break
    out=ROOT/'build/whiplash-features'
    (out/'repair-coverage.json').write_text(json.dumps(rows,indent=2)+'\n')
    (out/'scheduler-globals.json').write_text(json.dumps(extra,indent=2)+'\n')
    layouts=[]
    for global_va,member in ((0x18243A698,'0x480'),(0x18243A698,'0x400'),(0x182B3E8E0,'0xd90')):
        for owner,body in a.functions.items():
            if not any(r[2]==global_va for r in body['refs']) or owner not in funcs:continue
            target=int(funcs[owner]['whiplash_va'],16)
            x,y=a.instructions(owner),b.instructions(target)
            if [r[1] for r in x]!=[r[1] for r in y] or not any(member in r[4] for r in x):continue
            layouts.append(dict(global_va=hex(global_va),member=member,base=hex(owner),whiplash=hex(target),
                                base_instructions=[r[4] for r in x],whiplash_instructions=[r[4] for r in y]))
            break
    (out/'scheduler-layouts.json').write_text(json.dumps(layouts,indent=2)+'\n')
    print('REPAIR_COVERAGE total=%d canonical=%d mapped=%d' % (len(rows),sum(r['canonical_entry'] for r in rows),sum(bool(r['whiplash']) for r in rows)))
    for r in extra:print('SCHED_GLOBAL',r['base_global'],r['whiplash_global'],r['base_owner'],r['whiplash_owner'])
    for r in layouts:print('SCHED_LAYOUT',r['member'],r['base'],r['whiplash'])

if __name__=='__main__':main()
