"""Assert the precise instructions used to port live graphics/QA object access."""
import json
import struct
from pathlib import Path
import capstone
import pefile
from prey_editions import edition

ROOT=Path(__file__).resolve().parents[1]
PAIRS=[
 (0x18157C9D3,0x1816A93E3,'call qword ptr [rax + 0x70]','call qword ptr [rax + 0x68]'),
 (0x18157C9DC,0x1816A93EC,'call qword ptr [rdx + 0xc0]','call qword ptr [rdx + 0xc0]'),
 (0x18157C9F1,0x1816A9401,'jmp qword ptr [r8 + 0x18]','jmp qword ptr [r8 + 0x18]'),
 (0x181717800,0x181841EA0,'call qword ptr [rdx + 0x228]','call qword ptr [rdx + 0x210]'),
 (0x181717826,0x181841EC6,'call qword ptr [rdx + 0xf0]','call qword ptr [rdx + 0xf0]'),
 (0x181827F9B,0x18195714B,'call qword ptr [r8 + 0x3c0]','call qword ptr [r8 + 0x3a8]'),
 (0x1818275A7,0x181956767,'call qword ptr [rdx + 0xb8]','call qword ptr [rdx + 0xb8]'),
 (0x18039FCB5,0x1803B9745,'call qword ptr [rax + 0x120]','call qword ptr [rax + 0x120]'),
 (0x18158B4B1,0x1816B8B51,'call qword ptr [r8 + 0xb8]','call qword ptr [r8 + 0xb8]'),
 (0x18158B4C7,0x1816B8B67,'jmp qword ptr [rdx + 0x10]','jmp qword ptr [rdx + 0x10]'),
 (0x18050ABCB,0x18052474B,'call qword ptr [rdx + 0x20]','call qword ptr [rdx + 0x20]'),
 (0x18146F2C0,0x18158C490,'mov qword ptr [rsp + 0x18], rbx','mov qword ptr [rsp + 0x18], rbx'),
 (0x1816FDDA0,0x181827D60,'mov rcx, qword ptr [rcx + 0x440]','mov rcx, qword ptr [rcx + 0x460]'),
 (0x18119A3C0,0x1816B4BB0,'mov rax, qword ptr [rcx + 0x148]','mov rax, qword ptr [rcx + 0xe8]'),
 (0x181396002,0x18147F972,'mov r8, qword ptr [rcx + 0x108]','mov r8, qword ptr [rcx + 0x450]'),
 (0x18158F9F8,0x1816BD1C8,'add rcx, 0x678','add rcx, 0x790'),
 (0x181588431,0x1816B55DF,'mov rcx, qword ptr [rsi + 0x118]','mov rcx, qword ptr [rsi + 0x130]'),
]
GLOBALS=[
 (0x18157C9C4,0x1816A93D4,0x18224DA28,0x1823C4A30),
 (0x18039FC9E,0x1803B972E,0x18224DA40,0x1823C4A48),
 (0x18158B494,0x1816B8B34,0x18224DA60,0x1823C4A68),
 (0x18146F32A,0x18158C51C,0x182C16840,0x182D9AD00),
 (0x18146F336,0x18158C528,0x18224DA38,0x1823C4A40),
 (0x181716110,0x1818407B0,0x18224DAA0,0x1823C4AA8),
]


def main():
    pe=[pefile.PE(str(edition(e)['dll']),fast_load=True) for e in ('base','whiplash')]
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64)
    md.detail=True
    def ins(index,pc):
        return next(md.disasm(pe[index].get_data(pc-pe[index].OPTIONAL_HEADER.ImageBase,16),pc))
    proof=[]
    for a,b,old,new in PAIRS:
        x,y=ins(0,a),ins(1,b)
        assert x.mnemonic+' '+x.op_str==old,(hex(a),x.op_str)
        assert y.mnemonic+' '+y.op_str==new,(hex(b),y.op_str)
        proof.append(dict(base=hex(a),whiplash=hex(b),base_instruction=old,whiplash_instruction=new))
    for a,b,old,new in GLOBALS:
        x,y=ins(0,a),ins(1,b)
        assert x.address+x.size+x.operands[1].mem.disp==old
        assert y.address+y.size+y.operands[1].mem.disp==new
        proof.append(dict(base=hex(a),whiplash=hex(b),base_global=hex(old),whiplash_global=hex(new)))
    for index,table,slot,expected in [(0,0x181D9B9C8,0x348,0x180DF2BE0),(1,0x181EDBA88,0x340,0x180E10DC0)]:
        assert struct.unpack('<Q',pe[index].get_data(table+slot-pe[index].OPTIONAL_HEADER.ImageBase,8))[0]==expected
    (ROOT/'build/whiplash-features/live-proof.json').write_text(json.dumps(proof,indent=2)+'\n')
    print('WHIPLASH_LIVE_PROOF_OK instruction_pairs=17 globals=6 IsDevMode_slots=2')


if __name__=='__main__':
    main()
