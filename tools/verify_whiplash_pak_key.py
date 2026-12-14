"""Record instruction evidence for the pinned fragmented Whiplash PAK key."""
import json
import hashlib
from pathlib import Path
import capstone
import pefile
from prey_editions import edition
from prey_pak import rsa_key, RSA_DER

ROOT=Path(__file__).resolve().parents[1]


def main():
    raw=edition('whiplash')['dll'].read_bytes()
    recipe=json.loads((ROOT/'config/prey_pak_key_recipes.json').read_text())[0]
    assert hashlib.sha256(raw).hexdigest()==recipe['dll_sha256']
    der=b''.join(raw[o:o+n] for o,n in recipe['fragments'])
    assert len(der)==140 and der[:7]==RSA_DER
    key=rsa_key(edition('whiplash')['dll'])
    assert key.alternatives[0]==(int.from_bytes(der[7:135],'big'),65537)
    pe=pefile.PE(data=raw)
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_64)
    md.detail=True
    base=pe.OPTIONAL_HEADER.ImageBase
    lines=['# Fragmented Whiplash PAK key proof','',
           'The primary clear DER key is the legacy key. Whiplash adds this constructor, which splices five immediate qwords and three strings into a different 140-byte DER public key.', '',
           'The first string is passed at 0x180E1FD91 from 0x181EE0CA0 (38 bytes). The adapter 0x180DBA950 adds strings 0x181ED5088 (11 bytes) and 0x181ED5098 (51 bytes), then calls 0x180E83320. The constructor imports the resulting key via 0x181C96550.', '',
           'No key bytes are compiled into the port: config/prey_pak_key_recipes.json contains source file offsets and the exact DLL SHA256; the readers reconstruct from the owner DLL. All 17 RSA blocks must decode with the same candidate before selecting it.', '']
    for start,size in [(0x180E1FD8D,0x20),(0x180DBA950,0x37),(0x180E83320,0x11a),
                       (0x1818948C0,0xe)]:
        lines += [f'## {start:#x}','','```text']
        for ins in md.disasm(pe.get_data(start-base,size),start):
            lines.append(f'{ins.address:#x} {ins.bytes.hex():24s} {ins.mnemonic} {ins.op_str}')
        lines += ['```','']
    for off,length in recipe['fragments']:
        lines.append(f'- source file offset {off:#x}, VA {base+pe.get_rva_from_offset(off):#x}, length {length}')
    mappings=json.loads((ROOT/'build/edition/function_map.json').read_text())['functions']
    for x in mappings:
        if x['base_va'] in ('0x181B673A0','0x180E65861'):
            lines += ['',str(x)]
    (ROOT/'build/whiplash-features/pak-key-proof.md').write_text('\n'.join(lines)+'\n')
    print('WHIPLASH_KEY_PROOF_OK')


if __name__=='__main__':
    main()
