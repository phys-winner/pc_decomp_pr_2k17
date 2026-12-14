"""Verify complete subtract/merge regions and print scheduler operand evidence."""
import json
import re
from pathlib import Path
from edition_match import Image, DEFAULT_MC

ROOT = Path(__file__).resolve().parents[1]


def main():
    base, moon = Image(ROOT / 'build/ida/PreyDll.dll'), Image(DEFAULT_MC)
    assert base.bytes(0x18036FA20, 182) == moon.bytes(0x1803894D0, 182)
    assert base.instructions(0x18036FA20, 0x18036FAD6)[-1][4] == 'ret'
    a = base.instructions(0x1802413A0, 0x180241460)
    b = moon.instructions(0x18025A8B0, 0x18025A970)
    assert len(a) == len(b) == 46
    assert [i[1] for i in a] == [i[1] for i in b]
    assert [(x[2], y[2]) for x,y in zip(a,b) if x[2] and not x[3]] == [((0x18245AEC0,), (0x1825D4640,))]
    assert next(i for i in b if i[0] == 0x18025A95D)[4] == 'inc esi'
    shaped = (ROOT/'build/whiplash-localflags-r/src/recomp_funcs_0043.c').read_text()
    region = re.split(r'void R_00018025A8B0\(CPU \*(?:restrict )?c\)\n\{',shaped,maxsplit=1)[1].split('\n}',1)[0]
    stores=re.findall(r'c->rip = (0x[0-9A-Fa-f]+)ull;',region)
    expected=stores[-1] if stores else '0x18025A870'
    desc=(ROOT/'android/editions/whiplash.c').read_text()
    actual=re.search(r'\.native_merge_rip=UINT64_C\((0x[0-9A-Fa-f]+)\)',desc)[1]
    assert int(actual,16)==int(expected,16)
    rows=[]
    for old,new in ((0x180FE975E,0x18100CBEE),(0x180FEF6F3,0x181012C03)):
        reg = 'rdi' if old == 0x180FE975E else 'rbx'
        assert base.instructions(old,old+3)[0][4] == moon.instructions(new,new+3)[0][4] == f'mov eax, dword ptr [{reg} + 0x50]'
        if reg == 'rdi':
            for image,pc in ((base,old),(moon,new)):
                assert 'cmp byte ptr [rdi + 0x40], r15b' in [i[4] for i in image.instructions(pc,pc+40)]
        rows.append(dict(base=hex(old), whiplash=hex(new),
                         base_instructions=[i[4] for i in base.instructions(old,old+40)],
                         whiplash_instructions=[i[4] for i in moon.instructions(new,new+40)]))
    (ROOT/'build/whiplash-features/native-extra-proof.json').write_text(json.dumps(rows,indent=2)+'\n')
    print('WHIPLASH_NATIVE_EXTRA_PROOF_OK subtract_bytes=182 merge_bytes=192 merge_instructions=46')
    for row in rows:
        print(json.dumps(row))


if __name__ == '__main__':
    main()
