"""Offline native-kernel dependency proof for the pinned Whiplash image."""
import json
from pathlib import Path
from edition_match import Image, DEFAULT_MC

ROOT = Path(__file__).resolve().parents[1]


def main():
    out = ROOT / 'build/whiplash-features'
    out.mkdir(parents=True, exist_ok=True)
    base, moon = Image(ROOT / 'build/ida/PreyDll.dll'), Image(DEFAULT_MC)
    audit = json.loads((ROOT / 'build/edition/whiplash_map.json').read_text())
    assert base.sha == audit['base_sha256'] and moon.sha == audit['whiplash_sha256']
    sites = {int(s['base_va'], 16): s for s in audit['sites']}
    functions = {int(f['base_va'], 16): f for f in
                 json.loads((ROOT / 'build/edition/function_map.json').read_text())['functions']}
    lua, extra_lines = {}, []
    for pc in (0x180D36CC3, 0x180D36CFD, 0x180D36D20, 0x180D36FF0):
        owner = base.owner(pc)
        match = functions[owner]
        target = int(match['whiplash_va'], 16)
        a, b = base.instructions(owner), moon.instructions(target)
        assert [i[1] for i in a] == [i[1] for i in b]
        assert pc in {i[0] for i in a}
        lua[hex(pc)] = hex(target + pc - owner)
        extra_lines += [f'### Lua {pc:#x} -> {target + pc - owner:#x}', '', '```text']
        extra_lines += [f'{x[0]:#x} {x[4]:65s} | {y[0]:#x} {y[4]}' for x,y in zip(a,b)]
        extra_lines += ['```', '']
    (out / 'lua-sites.json').write_text(json.dumps(lua, indent=2)+'\n')
    for pc in (0x181A20BEE,0x181A1E6F3,0x181A20D60,0x181A21410):
        owner = base.owner(pc)
        target = int(functions[owner]['whiplash_va'],16)
        a,b = base.instructions(owner),moon.instructions(target)
        assert [i[1] for i in a] == [i[1] for i in b]
        extra_lines += [f'### Bank {owner:#x} -> {target:#x}', '', '```text']
        extra_lines += [f'{x[0]:#x} {x[4]:65s} | {y[0]:#x} {y[4]}' for x,y in zip(a,b)]
        extra_lines += ['```','']
    (out / 'lua-bank-disassembly.md').write_text('\n'.join(extra_lines), encoding='utf-8')
    constants = {0x181C7EB28: 'float_one', 0x181C7EB40: 'float_negative_one',
                 0x181C80790: 'float_two', 0x181C7EB24: 'float_half'}
    found, lines, dependencies = {}, [], []
    def imports(image):
        return {entry.address: (dll.dll.decode(), (entry.name or b'').decode(), entry.ordinal)
                for dll in image.pe.DIRECTORY_ENTRY_IMPORT for entry in dll.imports}
    base_imports, moon_imports = imports(base), imports(moon)
    # These are complete .pdata fragments. Equal masked instructions preserve
    # every non-RIP object/stack displacement and every scalar immediate.
    for va in (0x1810826D0, 0x180A94700, 0x1802423CD, 0x180242615,
               0x1802426E5, 0x180242BA6, 0x181AD10CC, 0x181AD1719,
               0x18023CFC8, 0x18023D154):
        site = sites[va]
        target = int(site['whiplash_va'], 16)
        a, b = base.instructions(va), moon.instructions(target)
        assert [i[1] for i in a] == [i[1] for i in b], hex(va)
        lines += [f'### {va:#x} -> {target:#x}', '',
                  'Complete masked instruction sequences equal; object/stack offsets unchanged.', '', '```text']
        for x, y in zip(a, b):
            lines.append(f'{x[0]:#x} {x[4]:65s} | {y[0]:#x} {y[4]}')
            assert len(x[2]) == len(y[2])
            for old, new in zip(x[2], y[2]):
                if va <= old < base.ends.get(va, va):
                    assert new-target == old-va, 'changed internal branch topology'
                if x[4].startswith('call '):
                    if old in base_imports:
                        assert base_imports[old] == moon_imports[new]
                        proof = 'same named import: '+str(base_imports[old])
                    elif old in functions:
                        assert int(functions[old]['whiplash_va'],16) == new
                        assert functions[old]['confidence'] in ('exact-bytes','masked-equal')
                        proof = 'whole-function '+functions[old]['confidence']
                    else:
                        # Leaf import thunk excluded from the .pdata catalog.
                        p,q = base.instructions(old,old+16),moon.instructions(new,new+16)
                        assert p[0][1] == q[0][1]
                        if p[0][4].startswith('jmp qword ptr [rip'):
                            assert base_imports[p[0][2][0]] == moon_imports[q[0][2][0]]
                            proof = 'same leaf import thunk: '+str(base_imports[p[0][2][0]])
                        else:
                            assert p[0][4].startswith('lea rax, [rip') and p[1][4] == q[1][4] == 'ret'
                            assert base.bytes(p[0][2][0],8) == moon.bytes(q[0][2][0],8)
                            proof = 'masked-equal two-instruction CRT options getter; identical uint64 initial options'
                    dependencies.append(dict(base=hex(old),target=hex(new),proof=proof))
                if old in constants:
                    assert base.bytes(old, 4) == moon.bytes(new, 4)
                    found.setdefault(constants[old], {'base': hex(old), 'target': hex(new),
                        'bytes': moon.bytes(new, 4).hex(), 'base_instruction': hex(x[0]),
                        'target_instruction': hex(y[0])})
        lines += ['```', '']
    (out / 'kernel-disassembly.md').write_text('\n'.join(lines), encoding='utf-8')
    (out / 'constants.json').write_text(json.dumps(found, indent=2)+'\n')
    (out / 'kernel-dependencies.json').write_text(json.dumps(dependencies, indent=2)+'\n')
    print(json.dumps(found, indent=2))


if __name__ == '__main__':
    main()
