"""Offline hot job/DSP checks; no device access or production object writes."""
import ast
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))


def prepare_oracle(out, edition, shaped=False, scratch_sources=None, native_dispatch=False):
    from edition_match import Image, DEFAULT_MC
    image = Image(DEFAULT_MC if edition else ROOT / 'build/ida/PreyDll.dll')
    units = ('0130', '0132', '0575') if edition else ('0128', '0130', '0547')
    entries = ([0x18067CCE0, 0x18067CE5E, 0x18067DA6D, 0x181BF0770, 0x181BF10B0, 0x181BF11F7, 0x181BF166F]
               if edition else [0x180661AB0, 0x180661C2E, 0x18066283D, 0x181AC1500, 0x181AC1E40, 0x181AC1F87, 0x181AC23FF])
    lo, hi = (0x1806542F0, 0x180654DE0) if edition else (0x180638F50, 0x180639A40)
    bodies = {}
    for unit in units:
        source_root = scratch_sources or ((ROOT / ('build/whiplash-localflags-r/src' if edition else 'build/localflags-r/src')) if shaped else ROOT / f'generated/{"whiplash" if edition else "preydll"}')
        source = (source_root / f'recomp_funcs_{unit}.c').read_text()
        bodies.update({int(m[1], 16): m[2] for m in re.finditer(
            r'void L_([0-9A-F]{12})\(CPU \*(?:restrict )?c\)\n\{\n(.*?)\n\}', source, re.S)})
        if shaped and 'static void prey_arm_voxel' in source:
            helper = re.search(r'static void prey_arm_voxel\(CPU \*restrict c\)\n\{\n(.*?)\n\}', source, re.S)[1]
    # Derive the exact end fragments from the instruction-checked map.
    pairs = {int(r['whiplash_va'],16): int(r['base_va'],16)
             for r in json.loads((ROOT/'build/edition/function_map.json').read_text())['functions']}
    if not edition:
        entries = [pairs[v] for v in [0x18067CCE0,0x18067CE5E,0x18067DA6D,0x181BF0770,0x181BF10B0,0x181BF11F7,0x181BF166F]]
        lo, hi = pairs[0x1806542F0], pairs[0x180654DE0]
    selected = {a: b for a,b in bodies.items() if a in entries or lo <= a < hi}
    assert set(entries) <= selected.keys()
    calls = {int(m,16) for body in selected.values() for m in re.findall(r'L_([0-9A-F]{12})\(c\)', body)}
    stubs = calls - selected.keys()
    text = '#include "cpu64.h"\n#include <stdio.h>\n#include <inttypes.h>\n'
    text += '\n'.join(f'void L_{a:012X}(CPU *);' for a in sorted(selected.keys() | stubs))
    if shaped:
        import localflags
        text += '\n#include "localflags64.h"\n' + localflags.RESTRICT_AFTER + '\n'
        text += '''
int prey_native_voxel_enabled(void) { return 1; }
static inline float fit_addss(float a,float b) { float r=a+b; return __builtin_isnan(r)?guest_sse_result(a,b,r):r; }
static inline float fit_mulss(float a,float b) { float r=a*b; return __builtin_isnan(r)?guest_sse_result(a,b,r):r; }
'''
        text += 'static void prey_arm_voxel(CPU *restrict c) {\n' + helper + '\n}\n'
    text += '\nstatic void unexpected(uint64_t va) { fprintf(stderr,"UNEXPECTED_ORACLE_CALL %" PRIx64 "\\n",va); abort(); }\n'
    text += '\n'.join(f'void L_{a:012X}(CPU *c) {{ (void)c; unexpected(0x{a:X}ull); }}' for a in sorted(stubs))
    qualifier = 'restrict ' if shaped else ''
    text += '\n'.join(f'void L_{a:012X}(CPU *{qualifier}c) {{\n{b}\n}}' for a,b in selected.items())
    text += '\nvoid (*oracle_lookup(uint64_t va))(CPU *) { switch(va) {\n'
    text += '\n'.join(f'case 0x{a:X}ull: return L_{a:012X};' for a in sorted(selected))
    text += '\ndefault: unexpected(va); return NULL; } }\n'
    text += '''
int64_t g_image_delta;
void dispatch(CPU *c, uint64_t va) { oracle_lookup(va)(c); }
void dispatch_jmp(CPU *c, uint64_t va) { oracle_lookup(va)(c); }
void dispatch_site(CPU *c, uint64_t va, uint64_t *site) { (void)site; oracle_lookup(va)(c); }
void oracle_init(const char *path) {
    FILE *f=fopen(path,"rb"); if(!f) abort();
    fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    void *p=malloc(n); if(!p || fread(p,1,n,f)!=(size_t)n) abort(); fclose(f);
    g_image_delta=(uintptr_t)p-UINT64_C(0x180000000);
}
'''
    if native_dispatch:
        text = text.replace('void dispatch(CPU *c, uint64_t va) { oracle_lookup(va)(c); }', '''
extern void (*prey_native_block(uint64_t))(CPU *);
void dispatch(CPU *c, uint64_t va) {
    void (*fn)(CPU *)=prey_native_block(va);
    (fn ? fn : oracle_lookup(va))(c);
}''').replace('oracle_lookup(va)(c); }\nvoid dispatch_site', 'dispatch(c,va); }\nvoid dispatch_site')
        text = text.replace('(void)site; oracle_lookup(va)(c);', '(void)site; dispatch(c,va);')
    (out / f'oracle{edition}.c').write_text(text)
    (out / f'image{edition}.bin').write_bytes(image.mem)


def run_checks(out, shaped=False, arm=False, regenerated=False):
    out.mkdir(parents=True, exist_ok=True)
    for p in (ROOT/'native/runtime64').glob('*.h'): shutil.copy2(p, out/p.name)
    for p in ('prey_edition.h','prey_native_hot.inc','prey_native_hot_kernels.inc','prey_native_hot_tests.inc'):
        shutil.copy2(ROOT/'android/host'/p, out/p)
    shutil.copy2(ROOT/'tests/test_hot1.c', out/'test_hot1.c')
    runner = ['wsl','--cd','/','--exec'] if os.name == 'nt' else []
    work = subprocess.check_output([*runner,'wslpath','-u',str(out)],text=True).strip() if runner else str(out)
    results=[]
    for edition in (0,1):
        scratch_sources=None
        if regenerated:
            import direct_calls as dc
            dc.configure('whiplash' if edition else 'base')
            production=dc.GEN
            scratch_sources=out/('sources'+str(edition)); scratch_sources.mkdir()
            # Copy the dispatch manifest and only affected production units.
            units=('0130','0132','0575') if edition else ('0128','0130','0547')
            shutil.copy2(production/'recomp_dispatch.c',scratch_sources/'recomp_dispatch.c')
            for unit in units:
                shutil.copy2(production/f'recomp_funcs_{unit}.c',scratch_sources/f'recomp_funcs_{unit}.c')
            try:
                dc.GEN=scratch_sources
                dc.transform()
                hosted=dc.host_addresses()
                rows=re.findall(r'PREY_HOT_ENTRY\(\d+, ([0-9A-F]+), ([0-9A-F]+)\)',
                                (ROOT/'android/editions/native_hot_addresses.inc').read_text())
                assert {int(b if edition else a,16) for a,b in rows} <= hosted
                rewritten='\n'.join(p.read_text() for p in scratch_sources.glob('recomp_funcs_*.c'))
                for va in ((0x1806542F0,0x181BF10B0) if edition else (0x180638F50,0x181AC1E40)):
                    assert f'dispatch(c, 0x{va:X}ull)' in rewritten
            finally:
                dc.configure('base')
        prepare_oracle(out, edition, shaped=shaped, scratch_sources=scratch_sources, native_dispatch=regenerated)
        if regenerated:
            from test_fx2 import block
            native=(ROOT/'android/host/prey_native.c').read_text()
            fixture=(ROOT/'tests/test_hot1.c').read_text()
            enums=native[native.index('enum { K_18036FA20'):native.index('static const uint64_t kernel_va')]
            routing=native[native.index('void prey_native_hot_entry(CPU *, unsigned);'):native.index('/* Direct call sites, fragment')]
            # Only unrelated native kernels and OS placement are stubbed. All
            # hot kernels, self-tests, dispatch guards and lifted calls ship.
            setup='''
#include <pthread.h>
#include <assert.h>
static _Thread_local int native_testing;
static unsigned hot_nav_little_mask;
static int hot_nav_nice; static int hot_nav_nice_allowed(int n) { return n > 0; }
static void hot_nav_job(CPU *c) { hot_raw(HOT_NAV_JOB_ENTRY)(c); }
#define MESH_IDS HOT_VA(0x180642350ull, 0x18065D5C0ull)
#define MESH_CLOSEST HOT_VA(0x1806414E0ull, 0x18065C750ull)
static void mesh_entry(CPU *c, int closest) { abort(); }
#define PATH_WALK HOT_VA(0x1805FA161ull, 0x1806146E1ull)
#define PATH_INSERT HOT_VA(0x1805FC560ull, 0x180616AE0ull)
static void path_walk_entry(CPU *c) { abort(); }
static void path_insert_entry(CPU *c) { abort(); }
#define PAK_CTR HOT_VA(0x181B6EFC0ull, 0x181C9E160ull)
#define PAK_CRC HOT_VA(0x180E65E40ull, 0x180E83C00ull)
#define PAK_RAW HOT_VA(0x180E77120ull, 0x180E95130ull)
enum { PAK_KIND_CTR, PAK_KIND_CRC, PAK_KIND_RAW };
static void pak_entry(CPU *c, unsigned kind) { abort(); }
#define MAT_NAME HOT_VA(0x1810561C0ull, 0x181079920ull)
#define MAT_FIND HOT_VA(0x181044440ull, 0x1810678D0ull)
enum { MAT_KIND_NAME, MAT_KIND_FIND };
static void mat_entry(CPU *c, unsigned kind) { abort(); }
static void unrelated(CPU *c) { abort(); }
#define native_181B68450 unrelated
#define native_18036FA20 unrelated
#define native_1810826D0 unrelated
#define native_180A94700 unrelated
''' + enums + '''
static int kernel_on[K_COUNT];
static pthread_once_t native_once=PTHREAD_ONCE_INIT;
static unsigned tested;
static void native_init(void) {
    native_testing=1;
    tested=hot_self_test();
    native_testing=0;
    kernel_on[K_HOT_DSP]=(tested & 4)!=0; /* jobs disabled, retail default */
}
''' + routing + '\nstatic int native_ready;\n' + block(native,'static inline int native_use(unsigned k) {')
            setup+='\n'+block(native,'void prey_native_hot_entry(CPU *c, unsigned kind) {')+'\n'
            fixture=fixture.replace('static double seconds(void)',setup+'\nstatic double seconds(void)')
            fixture=fixture.replace('if (hot_self_test() != 7) return 1;', '''
    pthread_once(&native_once,native_init);
    if(tested!=7 || kernel_on[K_HOT_VOXEL] || kernel_on[K_HOT_SPAN]) return 1;
    /* A target obtained during testing remains safe after initialization. */
    native_testing=1; PreyGuestFn cached=prey_native_block(HOT_DSP_ENTRY); native_testing=0;
    assert(cached==prey_native_block(HOT_DSP_ENTRY));
    _Alignas(16) uint8_t stack[8192]={0};
    float state[96]={0}, samples[64]={0};
    for(unsigned mode=0;mode<3;++mode) {
        CPU c={0}; c.rsp=(uintptr_t)stack+8000;
        c.rcx=(uintptr_t)state; c.rdx=(uintptr_t)samples;
        c.r8=(uintptr_t)(samples+32); c.r9=32;
        native_testing=mode==0; kernel_on[K_HOT_DSP]=mode!=2;
        cached(&c); assert(c.rsp==(uintptr_t)stack+8008);
    }
    native_testing=0; kernel_on[K_HOT_DSP]=1;
''')
            (out/'test_hot1.c').write_text(fixture)
        exe=f'{work}/hot1-{edition}'
        command=[*runner,'aarch64-linux-gnu-gcc' if arm else 'cc','-D_GNU_SOURCE','-O2','-std=c11','-ffunction-sections','-fdata-sections',
                 '-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno',
                 '-I'+work,f'{work}/test_hot1.c',f'{work}/oracle{edition}.c','-Wl,--gc-sections','-lm','-o',exe]
        if shaped: command += ['-D__ANDROID__']
        if arm: command += ['-static']
        result=subprocess.run(command,capture_output=True,text=True)
        assert result.returncode==0,result.stderr[-10000:]
        result=subprocess.run([*runner,*(['qemu-aarch64'] if arm else []),exe,str(edition),f'{work}/image{edition}.bin'],capture_output=True,text=True,timeout=60)
        results.append(result.stdout+result.stderr)
        (out/f'result{edition}.txt').write_text(results[-1])
        assert result.returncode==0,results[-1][-10000:]
    return results


def test_regenerated_hot_calls_use_reentrant_native_dispatch(tmp_path):
    with tempfile.TemporaryDirectory(prefix='prey-fx4a-dispatch-') as name:
        results=run_checks(Path(name),regenerated=True)
        for result in results: assert 'HOT1_ORACLE_OK' in result


def compile_android(out):
    import build_android as build
    tree=ast.parse((ROOT/'tools/build_android.py').read_text())
    flags=next(ast.literal_eval(n.value) for n in ast.walk(tree) if isinstance(n,ast.Assign)
               and any(isinstance(t,ast.Name) and t.id=='base_c' for t in n.targets))
    flags += ['-I'+str(ROOT/p) for p in ('generated/preydll','android/host','native/runtime64')]
    for name in ('android/host/prey_native.c','android/editions/base_native.c','android/editions/base.c','android/editions/whiplash.c'):
        unit_flags=flags if 'whiplash' not in name else [f for f in flags if f!='-I'+str(ROOT/'generated/preydll')]+['-I'+str(ROOT/'generated/whiplash')]
        result=subprocess.run([str(build.clang_bin()/'clang.exe'),*unit_flags,'-c',str(ROOT/name),
                               '-o',str(out/(Path(name).stem+'.o'))],capture_output=True,text=True)
        assert result.returncode==0,result.stderr[-10000:]


def test_nav_placement_scope(tmp_path):
    runner=['wsl','--cd','/','--exec'] if os.name=='nt' else []
    with tempfile.TemporaryDirectory(prefix='prey-hot1-nav-') as name:
        out=Path(name)
        for p in (ROOT/'native/runtime64').glob('*.h'): shutil.copy2(p,out/p.name)
        for p in ('prey_edition.h','prey_native_nav.inc','win64_priority.inc'): shutil.copy2(ROOT/'android/host'/p,out/p)
        shutil.copy2(ROOT/'tests/test_hot1_nav.c',out/'test.c')
        work=subprocess.check_output([*runner,'wslpath','-u',name],text=True).strip() if runner else name
        result=subprocess.run([*runner,'cc','-std=c11','-O2','-I'+work,work+'/test.c','-o',work+'/nav'],capture_output=True,text=True)
        assert result.returncode==0,result.stderr
        result=subprocess.run([*runner,work+'/nav'],capture_output=True,text=True)
        assert result.returncode==0,result.stdout+result.stderr
        assert 'HOT1_NAV_OK' in result.stdout


def test_edition_wraps_keep_raw_fallbacks(tmp_path):
    runner=['wsl','--cd','/','--exec'] if os.name=='nt' else []
    rows=re.findall(r'PREY_HOT_ENTRY\((\d+), ([0-9A-F]+), ([0-9A-F]+)\)',
                    (ROOT/'android/editions/native_hot_addresses.inc').read_text())
    assert [int(r[0]) for r in rows] == list(range(14))
    with tempfile.TemporaryDirectory(prefix='prey-hot1-wrap-') as name:
        out=Path(name)
        for p in (ROOT/'native/runtime64').glob('*.h'): shutil.copy2(p,out/p.name)
        shutil.copy2(ROOT/'android/host/prey_edition.h',out/'prey_edition.h')
        for p in ('native_hot_addresses.inc','native_hot_bindings.inc'):
            shutil.copy2(ROOT/'android/editions'/p,out/p)
        work=subprocess.check_output([*runner,'wslpath','-u',name],text=True).strip() if runner else name
        for base in (0,1):
            selected=[(int(kind),a if base else b) for kind,a,b in rows]
            raw='#include "prey_edition.h"\n'
            raw+='\n'.join(f'void L_{suffix}(CPU *c) {{ c->rax={kind+100}; c->rsp+=8; }}' for kind,suffix in selected)
            (out/'raw.c').write_text(raw)
            table='#include "prey_edition.h"\n'
            table+='\n'.join(f'extern void L_{suffix}(CPU *);' for _,suffix in selected)
            table+='\nPreyGuestFn lookup(unsigned kind) { switch(kind) {\n'
            table+='\n'.join(f'case {kind}: return L_{suffix};' for kind,suffix in selected)
            table+='\ndefault: return NULL; } }\n'
            (out/'table.c').write_text(table)
            main='#include "prey_edition.h"\n#include <assert.h>\n'
            if base: main+='#define PREY_HOT_BASE 1\n'
            main+='#include "native_hot_bindings.inc"\nextern PreyGuestFn lookup(unsigned);\n'
            main+='static unsigned enabled=1, hits;\nvoid prey_native_hot_entry(CPU *c,unsigned kind) { ++hits; '
            main+='if(enabled) { c->rax=200+kind; c->rsp+=8; } else { const uint64_t va[]={'+','.join('0x'+v+'ull' for _,v in selected)+'}; '
            main+='PreyGuestFn raw=prey_hot_original(va[kind]); assert(raw); raw(c); } }\n'
            main+='int main(void) { const uint64_t va[]={'+','.join('0x'+v+'ull' for _,v in selected)+'};\n'
            main+='for(unsigned k=0;k<sizeof(va)/sizeof(*va);++k) { CPU c={0}; hits=0; enabled=1; lookup(k)(&c); '
            main+='assert(c.rsp==8); if(WRAPPED) { assert(hits==1 && c.rax==200+k); '
            main+='PreyGuestFn raw=prey_hot_original(va[k]); assert(raw); raw(&c); assert(c.rax==100+k && hits==1); '
            main+='enabled=0; lookup(k)(&c); assert(c.rax==100+k && hits==2); '
            main+='} else { assert(!hits && c.rax==100+k && !prey_hot_original(va[k])); } } return 0; }\n'
            (out/'main.c').write_text(main)
            for wrapped in (0,1):
                command=[*runner,'cc','-O2','-std=c11','-I'+work,f'-DWRAPPED={wrapped}',
                         work+'/raw.c',work+'/table.c',work+'/main.c','-o',work+'/wrap']
                if wrapped: command += ['-Wl,--wrap=L_'+suffix for _,suffix in selected]
                result=subprocess.run(command,capture_output=True,text=True)
                assert result.returncode==0,result.stderr
                result=subprocess.run([*runner,work+'/wrap'],capture_output=True,text=True)
                assert result.returncode==0,result.stdout+result.stderr
                if wrapped and os.name=='nt':
                    # Check Android lld's weak __real resolution too, without
                    # linking a game library or constructing an APK.
                    import build_android as build
                    llvm=build.clang_bin()
                    binary=out/f'bindings-{base}.so'
                    command=[str(llvm/'clang.exe'),'--target=aarch64-linux-android30','-shared','-fPIC',
                             '-O2','-std=c11','-DWRAPPED=1','-I'+str(out),str(out/'raw.c'),
                             str(out/'table.c'),str(out/'main.c'),'-o',str(binary)]
                    command += ['-Wl,--wrap=L_'+suffix for _,suffix in selected]
                    result=subprocess.run(command,capture_output=True,text=True)
                    assert result.returncode==0,result.stderr
                    undefined=subprocess.check_output([str(llvm/'llvm-nm.exe'),'--undefined-only',str(binary)],text=True)
                    assert '__real_L_' not in undefined


def test_hot1_oracle_and_native_compile(tmp_path):
    if not (ROOT/'generated/whiplash/recomp_funcs_0130.c').exists():
        pytest.skip('owner-supplied lifted bodies required')
    # Windows WSL cannot access this machine's D: mount; use the writable C:
    # temp directory and copy the small, standalone fixture there.
    with tempfile.TemporaryDirectory(prefix='prey-hot1-') as name:
        out=Path(name)
        results=run_checks(out)
        compile_android(out)
        for result in results: assert 'HOT1_ORACLE_OK' in result


if __name__=='__main__':
    out=Path(tempfile.mkdtemp(prefix='prey-hot1-'))
    print('SCRATCH',out,flush=True)
    shaped,arm = '--shaped' in sys.argv,'--arm' in sys.argv
    results=run_checks(out, shaped=shaped, arm=arm)
    compile_android(out)
    evidence=ROOT/'build/ak/hot1-check'
    for edition,result in enumerate(results):
        suffix=('arm' if arm else 'x86')+('-shaped' if shaped else '-canonical')
        (evidence/f'oracle{edition}-{suffix}-result.txt').write_text(result)
        print(result,flush=True)
    print('HOT1_ANDROID_COMPILE_OK common + base_native + base/whiplash descriptors')
