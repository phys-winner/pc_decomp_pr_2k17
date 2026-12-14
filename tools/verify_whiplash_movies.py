"""Verify GFx File ABI and the Whiplash ICryPak slot delta instruction by instruction."""
import json
import struct
from pathlib import Path
from edition_match import Image, DEFAULT_MC
from capstone.x86 import X86_OP_MEM, X86_REG_RAX

ROOT=Path(__file__).resolve().parents[1]


def main():
    base,moon=Image(ROOT/'build/ida/PreyDll.dll'),Image(DEFAULT_MC)
    def body(image,va):
        rows=image.instructions(va)
        if va not in image.ends:
            cut=next((i for i,r in enumerate(rows) if r[4]=='int3'),len(rows))
            rows=rows[:cut]
        return rows
    result=[]
    for slot in range(0,0x88,8):
        a=struct.unpack('<Q',base.bytes(0x181DB64D8+slot,8))[0]
        b=struct.unpack('<Q',moon.bytes(0x181EF6728+slot,8))[0]
        aa,bb=body(base,a),body(moon,b)
        assert len(aa)==len(bb),(hex(slot),len(aa),len(bb))
        shifts=[]
        for x,y in zip(aa,bb):
            if x[1]==y[1]: continue
            ix=next(base.md.disasm(x[5],x[0]))
            iy=next(moon.md.disasm(y[5],y[0]))
            assert ix.mnemonic==iy.mnemonic and ix.mnemonic in ('call','jmp'),(hex(slot),x[4],y[4])
            ox,oy=ix.operands[0],iy.operands[0]
            assert ox.type==oy.type==X86_OP_MEM and ox.mem.base==oy.mem.base==X86_REG_RAX
            assert ox.mem.disp-oy.mem.disp==8
            xx,yy=bytearray(x[1]),bytearray(y[1])
            xx[ix.disp_offset:ix.disp_offset+ix.disp_size]=bytes(ix.disp_size)
            yy[iy.disp_offset:iy.disp_offset+iy.disp_size]=bytes(iy.disp_size)
            assert xx==yy
            shifts.append([hex(ox.mem.disp),hex(oy.mem.disp)])
        result.append(dict(slot=hex(slot),base=hex(a),whiplash=hex(b),pak_slot_shifts=shifts,other_instructions_equal=True))
    arg=base.bytes(0x181871A20,0x48)
    assert moon.bytes(0x1819A0E80,0x48)==arg
    assert moon.mem.count(arg)==1
    out=ROOT/'build/whiplash-features/movie-abi-proof.json'
    out.write_text(json.dumps(dict(file_methods=result,argument=[hex(0x181871A20),hex(0x1819A0E80)],argument_exact_bytes=72),indent=2)+'\n')
    print('WHIPLASH_MOVIE_ABI_OK methods=17 argument_bytes=72')


if __name__=='__main__':
    main()
