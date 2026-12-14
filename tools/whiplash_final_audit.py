"""Complete-range instruction/dependency evidence for the final feature review."""
import json
import capstone
from pathlib import Path
from edition_match import Image, DEFAULT_MC
ROOT=Path(__file__).resolve().parents[1]

def main():
    a,b=Image(ROOT/'build/ida/PreyDll.dll'),Image(DEFAULT_MC)
    fm={int(r['base_va'],16):int(r['whiplash_va'],16) for r in json.loads((ROOT/'build/edition/function_map.json').read_text())['functions']}
    sites={int(r['base_va'],16):r for r in json.loads((ROOT/'build/edition/whiplash_map.json').read_text())['sites']}
    pairs=[(0x181B67E80,0x181C97030,0x5D0),(0x181B68450,0x181C97600,None),
           (0x180E68F10,0x180E86CD0,0x139F),(0x180E6A570,0x180E88330,None),
           (0x180E68A40,0x180E86800,None),(0x180C4FEE0,0x180C6E210,None),
           (0x180F373B0,0x180F5A760,None),(0x180661AB0,0x18067CCE0,None),
           (0x180661C2E,0x18067CE5E,0xC0F)]
    pairs += [(0x18023BF20,0x180255430,0x90),(0x18023C9F0,0x180255F00,0x90),
              (0x18023CD90,0x1802562A0,0x90),(0x181274820,0x18131F1E0,None)]
    for pc in (0x18023E390,0x180FEF2BE,0x18009C70A,0x1813831C0,0x1815D8F30,0x18023B510,0x18023C080):
        owner=a.owner(pc) or pc
        target=fm.get(owner) or int(sites.get(pc,{}).get('whiplash_va') or '0',16)
        if target:pairs.append((owner,target,None))
    rows=[]
    for old,new,size in pairs:
        x=a.instructions(old,old+size if size else None)
        y=b.instructions(new,new+size if size else None)
        refs=[]
        for i,j in zip(x,y):
            for u,v in zip(i[2],j[2]):
                refs.append(dict(base=hex(u),whiplash=hex(v),bytes16_equal=a.bytes(u,16)==b.bytes(v,16),
                                 string_base=a.string(u),string_whiplash=b.string(v),base_pc=hex(i[0]),whiplash_pc=hex(j[0])))
        rows.append(dict(base=hex(old),whiplash=hex(new),count=[len(x),len(y)],
                         masked_equal=[i[1] for i in x]==[i[1] for i in y],refs=refs,
                         base_instructions=[f'{i[0]:#x} {i[4]}' for i in x],whiplash_instructions=[f'{i[0]:#x} {i[4]}' for i in y]))
        for i,j in zip(x,y):
            if i[1]!=j[1]: print('DIFF',hex(old),i[4],'=>',j[4])
    out=ROOT/'build/whiplash-features'
    (out/'final-audit.json').write_text(json.dumps(rows,indent=2)+'\n')
    for r in rows:print(r['base'],r['whiplash'],r['count'],r['masked_equal'])
    # Non-RIP indexed table relocations are not masked by edition_match.
    for old,new,n in [(0x181FBB140,0x182116000,0x1200),(0x181DB1D20,0x181EF1F80,38)]:
        equal=a.bytes(old,n)==b.bytes(new,n)
        print('TABLE',hex(old),hex(new),n,equal)
        assert equal
    # Capstone reports disp_size=2 for COMISD RIP+disp32 on this installation.
    # RIP addressing is always disp32 in these x64 encodings; do not mask only
    # half the displacement and reject an otherwise identical leaf.
    def normalized(image,pc,size):
        ins=next(image.md.disasm(image.bytes(pc,size),pc))
        raw=bytearray(ins.bytes)
        for op in ins.operands:
            if op.type==capstone.x86.X86_OP_MEM and op.mem.base==capstone.x86.X86_REG_RIP:
                raw[ins.disp_offset:ins.disp_offset+4]=bytes(4)
            elif op.type==capstone.x86.X86_OP_MEM and op.mem.disp>=0x100000:
                raw[ins.disp_offset:ins.disp_offset+4]=bytes(4)
            elif op.type==capstone.x86.X86_OP_IMM and (ins.group(capstone.CS_GRP_JUMP) or ins.group(capstone.CS_GRP_CALL)):
                raw[ins.imm_offset:ins.imm_offset+ins.imm_size]=bytes(ins.imm_size)
        return raw,ins
    accepted=[]
    for old,new,size in pairs[:9]:
        x=a.instructions(old,old+size if size else None)
        y=b.instructions(new,new+size if size else None)
        assert len(x)==len(y)
        for i,j in zip(x,y):
            u,ui=normalized(a,i[0],len(i[5]));v,vi=normalized(b,j[0],len(j[5]))
            assert u==v,(hex(i[0]),ui.op_str,vi.op_str)
            for p,q in zip(ui.operands,vi.operands):
                if p.type==capstone.x86.X86_OP_MEM and p.mem.base!=capstone.x86.X86_REG_RIP and p.mem.disp!=q.mem.disp:
                    # The only non-RIP changes are the already checked tables
                    # and the outer inflater's relocated state jump table.
                    assert (p.mem.disp,q.mem.disp) in [(0x1FBB140,0x2116000),(0x1FBB240,0x2116100),
                        (0x1FBB340,0x2116200),(0x1FBB740,0x2116600),(0x1FBBB40,0x2116A00),(0x1FBBF40,0x2116E00),
                        (0xE6A2B0,0xE88070),(0x1DB1D20,0x1EF1F80)]
        accepted.append(dict(base=hex(old),whiplash=hex(new),instructions=len(x)))
    assert a.bytes(0x182889728,128)==b.bytes(0x182A02CB8,128)
    for r in rows[9:12]:
        assert r['masked_equal']
        expected=['cmp eax, r11d','cmp eax, r10d'] if r['base']=='0x18023cd90' else ['cmp ax, r9w','cmp r8w, bx']
        for text in expected:assert any(i.endswith(text) for i in r['whiplash_instructions'])
    ctor=next(r for r in rows if r['base']=='0x18023e390')
    assert ctor['masked_equal'] and any(v['base']=='0x18245af00' and v['whiplash']=='0x1825d4680' for v in ctor['refs'])
    (out/'final-native-proof.json').write_text(json.dumps(accepted,indent=2)+'\n')
    print('FINAL_NATIVE_PROOF_OK ranges=9 fit_globals_bytes=128')

if __name__=='__main__':main()
