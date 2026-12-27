"""Round 4a: execute shipped audio lifecycle and kernel dispatch code offline."""
import ast
from pathlib import Path
import re
import subprocess
import sys

import pytest
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))


def audio_prelude():
    text = (ROOT / 'android/host/prey_aaudio_sink.c').read_text()
    # Keep the actual field declarations, including their atomic qualifiers.
    struct = text[text.index('typedef struct aas_sink {'):text.index('static _Atomic int aas_tee_claimed;')]
    header = (ROOT / 'android/host/prey_aasink_entry.h').read_text()
    return text, r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdatomic.h>
#include <errno.h>
#include <time.h>
typedef int cpu_set_t, AAudioStream, sem_t, pthread_t;
''' + header + struct


def test_audio_end_restores_affinity_and_owns_phase(tmp_path):
    text, source = audio_prelude()
    source += r'''
static int aas_mu, locked, gameplay, placements, restores, restore_tid;
static aas_sink *aas_active;
static int aas_load_active, aas_load_confirmed;
static uint64_t aas_load_generation, aas_world_shown;
static int prey_pt_in_gameplay(void) { return gameplay; }
static void pthread_mutex_lock(int *p) { assert(!locked); locked=1; }
static void pthread_mutex_unlock(int *p) { assert(locked); locked=0; }
static void configure_mixer_affinity(aas_sink *k,int placed) { placements=placed; }
static int sched_setaffinity(int tid,size_t n,const cpu_set_t *mask) {
    assert(!locked && *mask==255); ++restores; restore_tid=tid; return 0;
}
''' + block(text, 'static void aas_entry_update(') + r'''
int main(void) {
    aas_sink old={0}, newer={0}; struct timespec t={31,0};
    old.fpb=1024; old.steady_target=1792; old.target=6144;
    old.entry_generation=1; old.mixer_tid=44; old.mixer_normal=255;
    old.mixer_saved=old.mixer_placed=1;
    aas_entry_begin(&old.entry,1000,0);
    aas_active=&newer; aas_load_generation=2; aas_load_active=1;
    aas_entry_update(&old,&t,1);
    assert(restores==1 && restore_tid==44 && !old.mixer_placed);
    assert(aas_load_active); /* an old waker cannot clear the new load */
    aas_active=&old; aas_load_generation=old.entry_generation;
    aas_entry_begin(&old.entry,1000,0); old.target=6144;
    aas_entry_update(&old,&t,0);
    assert(!old.entry.active && !aas_load_active && old.target==1792 && !placements);
    aas_entry_begin(&old.entry,31000,0); old.target=6144;
    aas_load_confirmed=1; aas_load_active=1; aas_world_shown=40000;
    t.tv_sec=69; aas_entry_update(&old,&t,0); assert(old.entry.active);
    t.tv_sec=70; aas_entry_update(&old,&t,0);
    assert(!old.entry.active && !aas_load_active && old.target==1792 && !placements);
}
'''
    compile_run(tmp_path, source)


def test_audio_close_clears_callback_history_after_join(tmp_path):
    text, source = audio_prelude()
    source += r'''
static int stopped,joined; static aas_sink *owner;
static int AAudioStream_requestStop(AAudioStream *p) { stopped=1; return 0; }
static int AAudioStream_close(AAudioStream *p) {
    assert(stopped); owner->fade.last[0]=1; joined=1; return 0;
}
''' + block(text, 'static void close_stream(') + r'''
int main(void) {
    aas_sink k={0}; AAudioStream stream=1; owner=&k; k.stream=&stream;
    k.fade.last[0]=.8f; k.fade.last[1]=-.8f;
    close_stream(&k); assert(joined && !k.stream);
    float out[256]; aas_gap_apply(&k.fade,out,0,128,48000);
    for (unsigned i=0;i<256;++i) assert(out[i]==0);
}
'''
    compile_run(tmp_path, source)


def test_audio_creation_failure_detaches_before_semaphore_destroy(tmp_path):
    text, source = audio_prelude()
    source += r'''
typedef struct { uint64_t rcx,rdx,rax; } CPU;
static aas_sink *aas_active;
static int aas_mu,locked,aas_vt_once,aas_load_active,destroyed;
static uint64_t aas_load_started,aas_load_generation,aas_vt[32];
#define AK_SINK_BASE_VT 1
#define AK_FRAMES 2
#define AK_RATE 3
#define AK_REFILLS 4
#define AK_PROCESS_EVENT 5
#define AK_LAST_API 6
#define AK_STEREO_CONFIG 0x3102
#define AK_DATA_NEEDED 43
#define AAS_CHANNELS 2
#define GVA(x) (x)
static unsigned prop_uint(const char *n,unsigned f,unsigned l) { return f; }
static uint16_t rd16(uint64_t a) { return a==2?1024:4; }
static uint32_t rd32(uint64_t a) { return 48000; }
static uint64_t rd64(uint64_t a) { return 123; }
static void wr32(uint64_t a,uint32_t b) { assert(0); }
static uint64_t win64_alloc(size_t n,int z) { return (uintptr_t)calloc(1,n); }
static void win64_free(uint64_t p) { free((void *)(uintptr_t)p); }
static void build_vtable(void) {}
static void pthread_once(int *p,void (*fn)(void)) { fn(); }
static void pthread_mutex_lock(int *p) { assert(!locked); locked=1; }
static void pthread_mutex_unlock(int *p) { assert(locked); locked=0; }
static int sem_init(sem_t *s,int a,int b) { return 0; }
static int sem_destroy(sem_t *s) {
    /* A concurrent load/pause can only post to the published sink. */
    assert(!aas_active && !locked); ++destroyed; return 0;
}
static void *aas_waker(void *p) { return 0; }
static int pthread_create(pthread_t *t,void *a,void *(*f)(void *),void *k) { return 1; }
static int pthread_setname_np(pthread_t t,const char *s) { return 0; }
static _Atomic int aas_tee_claimed;
static void destroy(aas_sink *k,int f) {
    if(aas_active==k) aas_active=0;
    free(k->ring); free(k->tee_data); win64_free(k->out_data); free(k);
}
''' + block(text, 'int prey_aasink_create(') + r'''
int main(void) { CPU c={0}; assert(!prey_aasink_create(&c)); assert(destroyed==1 && !aas_active); }
'''
    compile_run(tmp_path, source)


def test_audio_stats_execute_atomic_producer_and_reader(tmp_path):
    text, source = audio_prelude()
    silence=text[text.index('    case SLOT_PASS_SILENCE:',text.index('int prey_aasink_dispatch(')):
                 text.index('    case SLOT_WAIT_MS:',text.index('int prey_aasink_dispatch('))]
    source += r'''
static int AAudioStream_getXRunCount(AAudioStream *p) { return 0; }
static uint32_t ring_free(const aas_sink *k) { return k->cap; }
static float ring_write(aas_sink *k,const float *s,uint32_t n) { return .5f; }
static void finish_tee(aas_sink *k) {}
''' + block(text, 'static void pass_data(') + block(text, 'static void log_stats(') + '''
#define SLOT_PASS_SILENCE 14
static void silence(aas_sink *k) { switch(14) {
''' + silence + '''
} }
''' + r'''
int main(void) {
    aas_sink k={0}; k.out_valid=k.fpb=1024; k.out_data=1;
    _Static_assert(_Generic(&k.passes,_Atomic uint64_t *:1,default:0),"passes must be atomic");
    _Static_assert(_Generic(&k.silences,_Atomic uint64_t *:1,default:0),"silences must be atomic");
    for(unsigned i=0;i<10;++i) pass_data(&k);
    for(unsigned i=0;i<10;++i) silence(&k);
    assert(atomic_load(&k.passes)==10 && atomic_load(&k.silences)==10); log_stats(&k,"test");
}
'''
    compile_run(tmp_path, source)


def test_shell_signal_runs_with_diagnostics_disabled(tmp_path):
    text = (ROOT / 'android/host/prey_playtest.c').read_text()
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
static char hitch_world[96]; static uint64_t hitch_world_ns;
static int signals;
static void prey_aasink_load_event(const char *kind,const char *s) { assert(!strcmp(kind,"shell_return")); ++signals; }
static int hitch_files_on(void) { return 0; }
static void hitch_copy_path(char *d,unsigned n,const char *s) {}
static void hitch_acquire(void) {} static void hitch_release(void) {}
static uint64_t prey_pt_now(void) { return 0; }
''' + block(text, 'void prey_pt_world_label(') + r'''
int main(void) {
    prey_pt_world_label("UISoundPlay/Play_Shell_Attract_Open");
    prey_pt_world_label("UISoundPlay/Play_Shell_MainMenu_Open");
    prey_pt_world_label("UISoundPlay/Play_Pause_Menu_Continue_Open");
    assert(signals==2);
}
''')


def test_descriptor_generator_emits_linkable_hot_bindings(tmp_path, monkeypatch):
    import whiplash_descriptor as wd
    # Generator writes only to scratch. Preserve all audit/DLL input paths.
    class ScratchRoot:
        def __truediv__(self, path):
            path = str(path)
            if path in ('android/editions/whiplash.c', 'android/editions/address_fields.inc',
                        'android/editions/original_fields.inc', 'build/whiplash-native'):
                target=tmp_path/path
                target.parent.mkdir(parents=True,exist_ok=True)
                return target
            return ROOT/path
    monkeypatch.setattr(wd,'ROOT',ScratchRoot())
    wd.generate()
    generated=(tmp_path/'android/editions/whiplash.c').read_text()
    assert '#include "native_hot_bindings.inc"' in generated
    assert 'PreyGuestFn hot = prey_hot_original(va);' in generated
    # Compile generated descriptor with the real Android compiler, then inspect
    # the emitted wrapper definitions (not just strings in the generator).
    import build_android as build
    out=tmp_path/'descriptor.o'
    llvm=build.clang_bin()
    command=[str(llvm/'clang.exe'),'--target=aarch64-linux-android30','-O2','-fPIC','-std=c11',
             *['-I'+str(ROOT/p) for p in ('android/editions','android/host','native/runtime64','generated/whiplash')],
             '-c',str(tmp_path/'android/editions/whiplash.c'),'-o',str(out)]
    result=subprocess.run(command,capture_output=True,text=True)
    assert result.returncode==0,result.stderr
    symbols=subprocess.check_output([str(llvm/'llvm-nm.exe'),'--defined-only',str(out)],text=True)
    rows=re.findall(r'PREY_HOT_ENTRY\(\d+, [0-9A-F]+, ([0-9A-F]+)\)',
                    (ROOT/'android/editions/native_hot_addresses.inc').read_text())
    for suffix in rows: assert '__wrap_L_'+suffix in symbols


def test_changed_native_files_compile_both_editions(tmp_path):
    import build_android as build
    tree=ast.parse((ROOT/'tools/build_android.py').read_text())
    flags=next(ast.literal_eval(n.value) for n in ast.walk(tree) if isinstance(n,ast.Assign)
               and any(isinstance(t,ast.Name) and t.id=='base_c' for t in n.targets))
    common=['-I'+str(ROOT/p) for p in ('android/host','android/app','android/steam','native/runtime64')]
    common += ['-I'+str(build.launcher_root()/p) for p in ('native','native/replacements')]
    for edition,gen in (('base','preydll'),('whiplash','whiplash')):
        for name in ('prey_aaudio_sink.c','prey_native.c','prey_playtest.c','bootstrap.c'):
            command=[str(build.clang_bin()/'clang.exe'),*flags,*common,'-I'+str(ROOT/'generated'/gen),
                     '-c',str(ROOT/'android/host'/name),'-o',str(tmp_path/(edition+'-'+name+'.o'))]
            result=subprocess.run(command,capture_output=True,text=True)
            assert result.returncode==0,result.stderr
    # Base native has compile-time bindings separate from the shared host copy.
    result=subprocess.run([str(build.clang_bin()/'clang.exe'),*flags,*common,
                           '-I'+str(ROOT/'generated/preydll'),'-c',str(ROOT/'android/editions/base_native.c'),
                           '-o',str(tmp_path/'base_native.o')],capture_output=True,text=True)
    assert result.returncode==0,result.stderr


def test_dispatch_hosted_set_accepts_regenerated_hot_addresses(tmp_path):
    import direct_calls as dc
    text=(ROOT/'android/host/bootstrap.c').read_text()
    begin=text.index('#define HOSTED_SLOTS ')
    end=text.index('/* Only the retail shell',begin)
    hosted=text[begin:end]
    for edition in ('base','whiplash'):
        dc.configure(edition)
        try:
            addresses=dc.host_addresses()
        finally:
            dc.configure('base')
        prelude='''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
static void stop(const char *s) { abort(); }
static const uint64_t recomp_hosted[] = {
''' + ','.join(f'UINT64_C(0x{v:X})' for v in sorted(addresses)) + '''
};
#define RECOMP_HOSTED_COUNT (sizeof(recomp_hosted)/sizeof(recomp_hosted[0]))
'''
        compile_run(tmp_path,prelude+hosted+'''
int main(void) {
    hosted_set_init();
    for(unsigned i=0;i<RECOMP_HOSTED_COUNT;++i) assert(hosted_target(recomp_hosted[i]));
    assert(!hosted_target(0) && !hosted_target(0xFFFFFFFFFFFFFFFEull));
}
''')


def test_current_production_objects_link_to_hot_wrappers(tmp_path):
    import build_android as build
    llvm=build.clang_bin()
    rows=re.findall(r'PREY_HOT_ENTRY\(\d+, ([0-9A-F]+), ([0-9A-F]+)\)',
                    (ROOT/'android/editions/native_hot_addresses.inc').read_text())
    for edition,gen,objects,units in (
            ('base','preydll','objects-pgo7',('0128','0130','0547','0129','0132','0123','0263','0265','0561','0275','0298','0299')),
            ('whiplash','whiplash','objects-whiplash',('0130','0132','0575','0131','0134','0125','0265','0267','0589','0278','0301','0302'))):
        suffixes=[a if edition=='base' else b for a,b in rows]
        source=ROOT/f'android/editions/{edition}.c'
        obj=tmp_path/(edition+'.o')
        flags=['--target=aarch64-linux-android30','-O2','-fPIC','-std=c11',
               *['-I'+str(ROOT/p) for p in ('android/editions','android/host','native/runtime64','generated/'+gen)]]
        result=subprocess.run([str(llvm/'clang.exe'),*flags,'-c',str(source),'-o',str(obj)],capture_output=True,text=True)
        assert result.returncode==0,result.stderr
        if not (ROOT/'build/arm64'/objects).is_dir():
            objects += '-acq-tex'
        production=[ROOT/'build/arm64'/objects/('recomp_funcs_'+u+'.o') for u in units]
        if not all(p.is_file() for p in production): pytest.skip('current owner production objects unavailable')
        linked=tmp_path/(edition+'-current.o')
        command=[str(llvm/'clang.exe'),'--target=aarch64-linux-android30','-nostdlib','-no-pie','-Wl,-r',
                 *['-Wl,--wrap=L_'+s for s in suffixes],str(obj),*map(str,production),'-o',str(linked)]
        result=subprocess.run(command,capture_output=True,text=True)
        assert result.returncode==0,result.stderr
        undefined=subprocess.check_output([str(llvm/'llvm-nm.exe'),'--undefined-only',str(linked)],text=True)
        for s in suffixes:
            assert '__wrap_L_'+s not in undefined
            assert '__real_L_'+s not in undefined
        relocs=subprocess.check_output([str(llvm/'llvm-readobj.exe'),'--relocations',str(linked)],text=True)
        # Current voxel's original direct span call resolves through --wrap.
        assert '__wrap_L_'+suffixes[0] in relocs
        # The navigation caller is in 0132/0134, outside the two mesh bodies.
        for suffix in suffixes[5:7]:
            assert '__wrap_L_'+suffix in relocs
        # These two calls stay in one unit. Verify the actual branch relocations.
        assert 'R_AARCH64_JUMP26 __wrap_L_'+suffixes[7] in relocs
        assert 'R_AARCH64_CALL26 __wrap_L_'+suffixes[8] in relocs
        # The pack kernels: ctr_decrypt jumps to the cipher, the unpack wrapper calls the inflate.
        assert 'R_AARCH64_JUMP26 __wrap_L_'+suffixes[9] in relocs
        assert 'R_AARCH64_CALL26 __wrap_L_'+suffixes[11] in relocs
        # Material constants: 0x180EEE400 calls both leaf functions of other units.
        for suffix in suffixes[12:14]:
            assert 'R_AARCH64_CALL26 __wrap_L_'+suffix in relocs
