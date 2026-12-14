"""Exact operand/slot assertions for focus and audio reset-return repairs."""
import json
import struct
from pathlib import Path
import capstone
import pefile
from prey_editions import edition
ROOT=Path(__file__).resolve().parents[1]
PAIRS=[
 (0x1813835EB,0x18146BABB,'lea rcx, [r14 + 0x14b8]','lea rcx, [r14 + 0x1930]'),
 (0x1813832B0,0x18146B64C,'cmp rdx, qword ptr [rcx + 0x8c8]','cmp rcx, qword ptr [rbx + 0x8e0]'),
 (0x181383296,0x18146B632,'cmp rdx, qword ptr [rcx + 0x8d8]','cmp rcx, qword ptr [rbx + 0x8f0]'),
 (0x1813835CB,0x18146BA9B,'movsxd rcx, dword ptr [rbx + 0x84]','movsxd rcx, dword ptr [rdi + 0x84]'),
 (0x181383271,0x18146B615,'cmp byte ptr [rbx + 0x88], 0','cmp byte ptr [rdi + 0x88], 0'),
 (0x181273F98,0x18131E708,'cmp edx, dword ptr [rcx + 0x58]','cmp edx, dword ptr [rcx + 0x58]'),
 (0x181A22ECB,0x181B51F6B,'mov esi, eax','mov esi, eax'),
 (0x181A1AA88,0x181B49C58,'cmp eax, 1','cmp eax, 1'),
]
def main():
    pe=[pefile.PE(str(edition(e)['dll']),fast_load=True) for e in ('base','whiplash')]
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64);md.detail=True
    def ins(e,pc):return next(md.disasm(pe[e].get_data(pc-0x180000000,16),pc))
    for a,b,x,y in PAIRS:
        u,v=ins(0,a),ins(1,b)
        assert u.mnemonic+' '+u.op_str==x,(hex(a),u.op_str)
        assert v.mnemonic+' '+v.op_str==y,(hex(b),v.op_str)
    for e,table,target in ((0,0x181ECAA80,0x181A5A880),(1,0x182025990,0x180C55090)):
        assert struct.unpack('<Q',pe[e].get_data(table+0x10-0x180000000,8))[0]==target
        assert pe[e].get_data(target-0x180000000,6)==bytes.fromhex('B801000000C3')
    for e,pc,target in ((0,0x180D826B0,0x180E29DD0),(1,0x180DA0CC0,0x180E47B50)):
        code=list(md.disasm(pe[e].get_data(pc-0x180000000,10),pc))
        assert [(i.mnemonic,i.op_str) for i in code]==[('mov','edx, 0x10'),('jmp',hex(target))]
    (ROOT/'build/whiplash-features/final-focus-audio-proof.json').write_text(json.dumps(PAIRS,indent=2)+'\n')
    print('FINAL_FOCUS_AUDIO_PROOF_OK instruction_pairs=8 reset_vtables=2 sized_free_thunks=2')
if __name__=='__main__':main()
