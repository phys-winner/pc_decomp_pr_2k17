"""Replay reviewed Whiplash correctness patches without regenerating base units."""
import argparse
import re
import json
from pathlib import Path
from prey_editions import edition
from prey_resolution_patch import SITES

MAP = {
    '000180F540BB': '000180F774BB', '000180F540CC': '000180F774CC',
    '000180F772E3': '000180F9A463', '000180F772EC': '000180F9A46C',
    '000180F7BD21': '000180F9EEA1', '000180F7BD2D': '000180F9EEAD',
}
PATCHES = {
    '000180DF568A': ('before', '__atomic_thread_fence(__ATOMIC_ACQUIRE);', 'mov rax, qword ptr [r12 + 0x50]'),
    '00018100CD21': ('after', 'prey_flush_done_wake(0x50ull + c->rdi);', 'mov dword ptr [rdi + 0x50], r15d'),
    '00018100CEF6': ('after', 'prey_flush_done_wake(0x50ull + c->rdi);', 'mov dword ptr [rdi + 0x50], r15d'),
    '000181012D93': ('after', 'prey_flush_wake(0x50ull + c->rbx);', 'mov dword ptr [rbx + 0x50], 1'),
    '0001815E6BCC': ('after', 'if (!c->rax) { extern void prey_audio_restore_missing(void); prey_audio_restore_missing(); goto L_0001815E6C5C; }', 'call 0x1815df1d0'),
}

HTTP_PARSERS = ('000181C733B0', '000181C92170')

def patch_http_bodies(text):
    # Patch the body itself: same-unit calls may be inlined before --wrap linking.
    for pc in HTTP_PARSERS:
        pattern = rf'(void L_{pc}\(CPU \*(?:restrict )?c\)\s*\{{\n)'
        marker = f'/* PREY_HTTP_BODY {pc} */'
        if marker in text or not re.search(pattern, text):
            continue
        text, count = re.subn(pattern, lambda m: m[0] + f'    prey_http_body_guard(c); {marker}\n', text)
        if count != 1: raise RuntimeError(f'HTTP parser {pc}: {count}')
        declaration = 'void prey_http_body_guard(CPU *);\n'
        if declaration not in text:
            text = text.replace('#include "cpu64.h"\n', '#include "cpu64.h"\n' + declaration, 1)
    return text


def patch(text):
    text = patch_http_bodies(text)
    for base, address in MAP.items():
        if address + ':' not in text: continue
        register, old, new = SITES[base]
        pattern = rf'^(.*SET32\(c->{register}, )({old}|{new})(\);[^\n]*?/\* {address}: [^\n]*)$'
        text, count = re.subn(pattern, lambda m: m[1]+new+m[3], text, flags=re.M)
        if count != 1: raise RuntimeError(f'resolution site {address}: {count}')
    for address, (where, code, instruction) in PATCHES.items():
        if address + ':' not in text: continue
        marker = f'/* PREY_WHIPLASH_PATCH {address} */'
        if marker in text: continue
        pattern = rf'^([^\n]*?/\* {address}: {re.escape(instruction)} \*/[^\n]*\n)'
        addition = f'    {code} {marker}\n'
        text, count = re.subn(pattern, lambda m: addition+m[0] if where=='before' else m[0]+addition, text, flags=re.M)
        if count != 1: raise RuntimeError(f'correctness site {address}: {count}')
        if address == '0001815E6BCC' and 'L_0001815E6C5C:' not in text: raise RuntimeError('audio epilogue absent')
        for fn in ('prey_flush_done_wake', 'prey_flush_wake'):
            if fn+'(' in code:
                decl = f'void {fn}(uint64_t address);\n'
                if decl not in text: text=text.replace('#include "cpu64.h"\n','#include "cpu64.h"\n'+decl,1)
    # Earlier norip shapes removed these stores. Restore the three loop PCs
    # consumed by the descriptor-backed Z-buffer guard, before restriction.
    for pc in json.loads((Path(__file__).resolve().parents[1]/'config/prey_native_shapes.json').read_text())['whiplash']['guard_loops']:
        label='L_'+pc+':\n'
        store=f'    c->rip = 0x{pc.lstrip("0")}ull;\n'
        if label in text and label+store not in text:
            text=text.replace(label,label+store)
    return text

def apply(root):
    seen=set()
    for p in sorted(Path(root).glob('recomp_funcs_*.c')):
        text=p.read_text(encoding='utf-8')
        targets=set(MAP.values())|set(PATCHES)|set(HTTP_PARSERS)
        seen.update(a for a in targets if a+':' in text)
        updated=patch(text)
        if updated!=text: p.write_bytes(updated.encode('utf-8'));print('WHIPLASH_PATCH',p.name,flush=True)
    if seen != targets: raise RuntimeError(f'missing patch sites: {targets-seen}')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--restricted',action='store_true')
    args=parser.parse_args()
    apply(edition('whiplash')['restricted' if args.restricted else 'generated'])
