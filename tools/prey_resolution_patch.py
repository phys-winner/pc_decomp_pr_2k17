"""Reapply the W124 minimum-resolution hand patch after lifting, before localflags.

Only six address-checked constants are changed; original disassembly stays literal.
Run directly to patch the canonical units without relifting any other hand patches.
"""
import re
from pathlib import Path

SITES = {
    '000180F540BB': ('r10', '0x1E0u', '0x48u'),
    '000180F540CC': ('rcx', '0x280u', '0x80u'),
    '000180F772E3': ('r10', '0x200u', '0x80u'),
    '000180F772EC': ('r11', '0x12Cu', '0x48u'),
    '000180F7BD21': ('rcx', '0x200u', '0x80u'),
    '000180F7BD2D': ('r9', '0x12Cu', '0x48u'),
}


def patch_body(text):
    for address, (register, old, new) in SITES.items():
        if address + ':' not in text:
            continue
        pattern = rf'^([ \t]*)SET32\(c->{register}, ({old}|{new})\);([^\n]*?/\* {address}: [^\n]*)$'
        def replace(m):
            comment = m[3].split(' /* PREY_PATCH:')[0].rstrip()
            return (f'{m[1]}SET32(c->{register}, {new});{comment}'
                    ' /* PREY_PATCH: minimum resolution 128x72 for Android render scale. */')
        text, count = re.subn(pattern, replace, text, flags=re.M)
        if count != 1:
            raise RuntimeError(f'Unexpected resolution clamp at {address}: {count} matches')
    return text


def main():
    root = Path(__file__).resolve().parents[1] / 'generated' / 'preydll'
    for unit in ('0282', '0285'):
        path = root / f'recomp_funcs_{unit}.c'
        text = path.read_text(encoding='utf-8')
        expected = 2 if unit == '0282' else 4
        assert sum(address + ':' in text for address in SITES) == expected
        patched = patch_body(text)
        if patched != text:
            path.write_bytes(patched.encode('utf-8'))
        print(f'RESOLUTION_PATCH {path.name} sites={expected}')


if __name__ == '__main__':
    main()
