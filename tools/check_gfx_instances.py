"""Verify the retail timeline and dynamic clip allocations of the built GFx movies.

Run after gfx_mods.py --check. The latter verifies the generated include against
the very same binaries. FFDec is only needed for reading compiled AVM1 here.
"""
import re
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

import gfx_mods as gfx
from gfx_rules import RULES


def verify_tags(original, patched):
    _, old = gfx.tags(original)
    _, new = gfx.tags(patched)
    if [t[2] for t in old] != [t[2] for t in new]:
        raise ValueError('timeline tag sequence changed')
    if original[:4] + original[8:old[0][0]] != patched[:4] + patched[8:new[0][0]]:
        raise ValueError('movie header changed')
    for (o, length, code), (n, size, _) in zip(old, new):
        a, b = original[o:o + length], patched[n:n + size]
        if a == b:
            continue
        if code == 59:  # DoInitAction must still initialize the same sprite.
            ah = 6 if a[0] & 63 == 63 else 2
            bh = 6 if b[0] & 63 == 63 else 2
            if a[ah:ah + 2] != b[bh:bh + 2]:
                raise ValueError(f'DoInitAction sprite ID changed at {o}')
        elif code != 12:
            # Includes entire DefineSprite subtrees, buttons, linkage, every
            # placement/removal, frame label, depth, matrix and instance name.
            raise ValueError(f'non-script tag {code} changed at {o}')


CLIP_CALL = re.compile(r'\.(?:attachMovie|duplicateMovieClip|createEmptyMovieClip|'
                       r'createTextField|attachBitmap|swapDepths|removeMovieClip)\(')


def allocations(source, class_name):
    calls = Counter()
    method = ''
    for line in source.splitlines():
        definition = re.search(r'\bfunction (\w+)\(', line)
        if definition:
            method = definition[1]
        if CLIP_CALL.search(line):
            # FFDec 26.5 sometimes shortens statics to class-local names.
            line = line.strip().replace(class_name + '.', '') if class_name else line.strip()
            calls[method, line] += 1
    return calls


STATIC_READS = {
    'danielle_shell.gfx': ('Shell/Attract', 'exitPage', 'Loc'),
    'danielle_savegame.gfx': ('Shell/SaveLoad', 'btnSelect', 'iID'),
    'danielle_pausemenu.gfx': ('Shell/PauseMenu', 'btnSelect', 'iID'),
    'danielle_PDA.gfx': ('PDA/WeaponUpgrade', 'openWeaponUpgrade', 'Loc'),
}


def verify_static_read(name, patched, dest):
    if name not in STATIC_READS:
        return
    cls, method, member = STATIC_READS[name]
    subprocess.run([gfx.JAVA, '-jar', gfx.FFDEC, '-format', 'script:pcode',
                    '-export', 'script', dest, patched], check=True, capture_output=True, timeout=1800)
    script = (dest / 'scripts/__Packages/code' / (cls + '.pcode')).read_text(encoding='utf-8')
    body = re.search(r'^Push [^\n]*"' + method + r'"\nDefineFunction2? [^\n]*\{\n(.*?)^\}',
                     script, re.M | re.S)
    owner = cls.split('/')[-1]
    qualified = f'Push "{owner}"\nGetMember\nPush "{member}"\nGetMember'
    if not body or qualified not in body[1] or f'"{member}"\nGetVariable' in body[1]:
        raise ValueError(f'{cls}.{method}: missing class-scoped {member} read')


def verify_movie(name, output):
    original, patched = gfx.DUMP / name, gfx.WORK / name
    verify_tags(original.read_bytes(), patched.read_bytes())
    dest = output / name
    subprocess.run([gfx.JAVA, '-jar', gfx.FFDEC, '-export', 'script', dest, patched],
                   check=True, capture_output=True, timeout=1800)
    retail_dir = gfx.EXPORT / Path(name).stem / 'scripts'
    scripts = sorted(retail_dir.rglob('*.as'))
    if not scripts or {s.relative_to(retail_dir) for s in scripts} != {
        s.relative_to(dest / 'scripts') for s in (dest / 'scripts').rglob('*.as')
    }:
        raise ValueError(f'{name}: missing or different set of exported scripts')
    count = 0
    for script in scripts:
        path = script.relative_to(retail_dir)
        cls = path.as_posix().removeprefix('__Packages/').removesuffix('.as').replace('/', '.')
        retail = allocations(script.read_text(encoding='utf-8'), cls)
        final = allocations((dest / 'scripts' / path).read_text(encoding='utf-8'), cls)
        missing = retail - final
        if missing:
            raise ValueError(f'{path}: changed dynamic name/depth or parent: {list(missing)}')
        count += retail.total()
    verify_static_read(name, patched, output / 'pcode' / name)
    print(f'PASS {name}: retail timeline and {count} retail dynamic clip operations')


if __name__ == '__main__':
    gfx.compiler_id()
    with tempfile.TemporaryDirectory() as work:
        for movie in sorted(RULES):
            verify_movie(movie, Path(work))
