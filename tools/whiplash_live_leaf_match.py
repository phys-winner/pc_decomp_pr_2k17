"""Find orphan UI hook instruction windows, allowing addresses/field offsets to move."""
import json
import re
from pathlib import Path
import capstone
import pefile
from prey_editions import edition

ROOT=Path(__file__).resolve().parents[1]


def main():
    raw=edition()['dll'].read_bytes()
    target=edition('whiplash')['dll'].read_bytes()
    pe,pw=pefile.PE(data=raw,fast_load=True),pefile.PE(data=target,fast_load=True)
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64)
    md.detail=True
    result=[]
    for pc in (0x181588431,0x1813835C3,0x181568212,0x18027E5C0):
        rows=list(md.disasm(pe.get_data(pc-pe.OPTIONAL_HEADER.ImageBase,80),pc))
        tokens=[]
        for ins in rows:
            wildcard=set(range(ins.disp_offset,ins.disp_offset+ins.disp_size))
            if ins.group(capstone.CS_GRP_CALL) or ins.group(capstone.CS_GRP_JUMP):
                wildcard.update(range(ins.imm_offset,ins.imm_offset+ins.imm_size))
            tokens.extend(b'.' if i in wildcard else re.escape(bytes([v])) for i,v in enumerate(ins.bytes))
        hits=list(re.finditer(b''.join(tokens),target,re.S))
        row=dict(base=hex(pc),candidates=[])
        for hit in hits:
            va=pw.OPTIONAL_HEADER.ImageBase+pw.get_rva_from_offset(hit.start())
            other=list(md.disasm(target[hit.start():hit.end()],va))
            row['candidates'].append(dict(va=hex(va),base_instructions=[f'{i.address:#x} {i.mnemonic} {i.op_str}' for i in rows],
                                         whiplash_instructions=[f'{i.address:#x} {i.mnemonic} {i.op_str}' for i in other]))
        result.append(row)
        print(hex(pc),[c['va'] for c in row['candidates']],flush=True)
    (ROOT/'build/whiplash-features/live-leaves.json').write_text(json.dumps(result,indent=2)+'\n')


if __name__=='__main__':
    main()
