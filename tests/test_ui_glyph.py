"""Host policy coverage for scoped GFx raster density and its default override."""
from pathlib import Path
import shutil
import subprocess
import pytest

ROOT = Path(__file__).resolve().parents[1]


def test_ui_glyph_policy(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    source = tmp_path / 'glyph.c'
    source.write_text(r'''
#include "android/host/prey_ui_glyph_policy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(prey_ui_glyph_enabled(NULL));
    assert(prey_ui_glyph_enabled(""));
    assert(prey_ui_glyph_enabled("1"));
    assert(!prey_ui_glyph_enabled("0"));
    assert(!prey_ui_glyph_enabled("false"));
    assert(!prey_ui_glyph_enabled("invalid"));
    PreyUiScope s={3,556,252,2084,946};
    assert(fabsf(prey_ui_glyph_factor(s,1)-946.0f/252)<0.00001f);
    assert(prey_ui_glyph_factor(s,0)==1);
    for (unsigned flags=0;flags<8;++flags) {
        s.flags=flags;
        if (flags!=3) assert(prey_ui_glyph_factor(s,1)==1);
    }
    s.flags=3;s.render_height=0;assert(prey_ui_glyph_factor(s,1)==1);
    s.render_height=252;s.height=252;s.width=556;assert(prey_ui_glyph_factor(s,1)==1);
    s.height=1264;s.width=2780;
    assert(fabsf(prey_ui_glyph_factor(s,1)-1264.0f/252)<0.00001f);
    assert(prey_ui_glyph_factor(s,1)>5.0f);
    s.height=10000;assert(prey_ui_glyph_factor(s,1)==6);
    // 720p render-height override, render20, native 2780x1264.
    s.render_height=144;s.render_width=316;
    float previous=1;
    for (int percent=50;percent<=100;percent+=25) {
        s.width=prey_ui_extent(2780,s.render_width,percent);
        s.height=prey_ui_extent(1264,s.render_height,percent);
        float factor=prey_ui_glyph_factor(s,1);
        assert(factor>=previous && factor<=6);
        if (percent>=75) assert(factor==6);
        previous=factor;
    }
    assert(prey_ui_glyph_size(12,1.5f)==18);
    assert(prey_ui_glyph_size(12,3.75f)==45);
    assert(prey_ui_glyph_size(100,5)==255);
    assert(prey_ui_glyph_size(0,5)==0);
    assert(prey_ui_glyph_size(256,5)==256);
    assert(prey_ui_glyph_size(12,NAN)==12);
    assert(prey_ui_glyph_size(12,0)==12);
    unsigned char params[48]={0};
    assert(prey_ui_glyph_plain(params));
    params[12]=1;assert(!prey_ui_glyph_plain(params));params[12]=0;
    params[13]=1;assert(!prey_ui_glyph_plain(params));params[13]=0;
    params[32]=1;assert(!prey_ui_glyph_plain(params));params[32]=0;
    params[40]=1;assert(!prey_ui_glyph_plain(params));
    assert(!prey_ui_glyph_plain(NULL));
    const unsigned char known[]={'h','e','l','l','o'};
    assert(prey_ui_glyph_signature(known,5)==UINT64_C(0xa430d84680aabd0b));
    unsigned char bytes[]={0x48,0x83,0xec,0x28};
    uint64_t before=prey_ui_glyph_signature(bytes,4);
    bytes[3]^=1;assert(before!=prey_ui_glyph_signature(bytes,4));
    puts("GLYPH_POLICY_OK");
    return 0;
}
''', encoding='utf-8')
    exe = tmp_path / 'glyph.exe'
    subprocess.run([zig, 'cc', '-std=c11', '-O1', '-I'+str(ROOT),
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_colliding_live_packages_drain_once_when_density_is_disabled(tmp_path):
    from test_ui_resolution import function
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig unavailable')
    implementation = (ROOT / 'android/host/prey_ui_glyph.c').read_text()
    records = implementation[implementation.index('typedef struct { uint64_t manager, handle;'):implementation.index('static atomic_uint glyph_rebuilds')]
    batch = next(line for line in implementation.splitlines() if '_Thread_local struct' in line)
    source = tmp_path / 'glyph-records.c'
    source.write_text(r'''
#include "android/host/prey_ui_glyph_policy.h"
#include <assert.h>
#include <stdatomic.h>
#include <stdlib.h>
typedef struct{float f32[4];}XMM;
typedef struct{uint64_t rcx,rdx,rax,rsp;XMM xmm[16];}CPU;
typedef struct{struct{void(*original[3])(CPU*);}glyph;}PreyEditionDesc;
static PreyEditionDesc edition;
static const PreyEditionDesc*prey_edition(void){return &edition;}
static uint64_t rd64(uint64_t a){uint64_t v;memcpy(&v,(void*)(uintptr_t)a,8);return v;}
static float rdss(uint64_t a){float v;memcpy(&v,(void*)(uintptr_t)a,4);return v;}
static int glyph_valid=1,glyph_stats_enabled=0,glyph_lock=0;
static int pthread_mutex_lock(int*p){(void)p;return 0;}
static int pthread_mutex_unlock(int*p){(void)p;return 0;}
static atomic_uint glyph_packages,glyph_guest_rejects,glyph_rebuilds;
static atomic_size_t glyph_touched;
static float desired_factor=3;
static float glyph_factor(void){return desired_factor;}
static int fail_alloc;
static void*test_calloc(size_t n,size_t size){return fail_alloc?NULL:calloc(n,size);}
#define calloc test_calloc
''' + records + '\n' + batch + '\n' +
        implementation[implementation.index('static size_t glyph_hash('):implementation.index('void prey_ui_glyph_init(')] + '\n' +
        function(implementation, 'void prey_ui_glyph_batch(') + '\n' +
        function(implementation, 'void prey_ui_glyph_validate(') + r'''
static uint64_t result_handle;
static int zero_height,resident=1;
static void original_batch(CPU*c){glyph_batch.changed=glyph_batch.factor>1;c->rax=result_handle;c->rsp+=8;}
static void original_validate(CPU*c){zero_height=c->xmm[3].f32[0]==0;c->rax=resident;c->rsp+=8;}
static void create(uint64_t manager,uint64_t handle){
    uint64_t stack[16]={0};unsigned char geometry[128]={0},params[48]={0};float height=1;
    memcpy(geometry+0x48,&height,4);stack[7]=(uintptr_t)geometry;stack[8]=(uintptr_t)params;
    CPU c={0};c.rcx=manager;c.rsp=(uintptr_t)stack;result_handle=handle;
    prey_ui_glyph_batch(&c);assert(c.rax==handle && c.rsp==(uintptr_t)stack+8);
}
static int validate(uint64_t manager,uint64_t handle){
    CPU c={0};c.rcx=manager;c.rdx=handle;c.xmm[3].f32[0]=1;prey_ui_glyph_validate(&c);
    assert(c.xmm[3].f32[0]==1 && c.rsp==8);return c.rax!=0;
}
int main(void){
    edition.glyph.original[1]=original_batch;edition.glyph.original[2]=original_validate;
    const uint64_t manager=0x200000,a=0x100000,b=0x120020;
    assert((((a>>4)^(a>>16))&4095)==(((b>>4)^(b>>16))&4095));
    create(manager,a);create(manager,b);
    assert(glyph_slot(manager,a,0)!=glyph_slot(manager,b,0));
    assert(validate(manager,a) && zero_height);assert(validate(manager,b) && zero_height);
    // Both enlarged records must remain available until EACH package is rebuilt.
    desired_factor=1;assert(!validate(manager,a) && zero_height);create(manager,a);
    assert(validate(manager,a) && !zero_height);
    assert(!validate(manager,b) && zero_height);create(manager,b);
    unsigned rebuilt=atomic_load(&glyph_rebuilds);
    for(unsigned n=0;n<120;++n)assert(validate(manager,n&1?a:b) && !zero_height);
    assert(rebuilt==2 && atomic_load(&glyph_rebuilds)==rebuilt);
    resident=0;assert(!validate(manager,a));resident=1;
    // Reusing the same handle replaces its density record, preserving other keys.
    desired_factor=3;create(manager,a);assert(validate(manager,a) && zero_height);
    assert(!validate(manager,b));
    // More than 4096 distinct packages must remain known and stable.
    desired_factor=3;
    for(unsigned n=1;n<=20000;++n)create(manager,n);
    assert(glyph_capacity>4096 && glyph_count==20001 && atomic_load(&glyph_touched)==glyph_count);
    rebuilt=atomic_load(&glyph_rebuilds);
    for(unsigned n=1;n<=20000;++n)assert(validate(manager,n));
    assert(atomic_load(&glyph_rebuilds)==rebuilt);
    // Delete early keys in collision chains; surviving keys remain reachable.
    desired_factor=1;
    create(manager,a);create(manager,b);
    for(unsigned n=1;n<=20000;n+=2)create(manager,n);
    assert(glyph_count==10000);
    desired_factor=3;
    for(unsigned n=2;n<=20000;n+=2)assert(validate(manager,n));
    desired_factor=1;
    for(unsigned n=2;n<=20000;n+=2)create(manager,n);
    assert(!glyph_count && !atomic_load(&glyph_touched));
    // The disabled fast return must not dereference these guest arguments.
    CPU cold={0};cold.rsp=1;result_handle=999999;
    prey_ui_glyph_batch(&cold);assert(cold.rax==999999 && cold.rsp==9);
    assert(validate(manager,999999));
    assert(!glyph_count && !atomic_load(&glyph_touched));
    // Backward shifts also preserve a cluster wrapping the end of the table.
    const uint64_t edge_manager=(glyph_capacity-2)<<5;
    desired_factor=3;
    for(unsigned n=1;n<=32;++n)create(edge_manager,(uint64_t)n<<32);
    desired_factor=1;create(edge_manager,UINT64_C(1)<<32);
    desired_factor=3;
    for(unsigned n=2;n<=32;++n)assert(validate(edge_manager,(uint64_t)n<<32));
    desired_factor=1;
    for(unsigned n=2;n<=32;++n)create(edge_manager,(uint64_t)n<<32);
    assert(!glyph_count && !atomic_load(&glyph_touched));
    // A cold 1x nested batch must suspend and restore its parent's 3x scope.
    glyph_batch.factor=3;glyph_batch.eligible=1;
    create(manager,7654321);
    assert(glyph_batch.factor==3 && glyph_batch.eligible==1 && !glyph_count);
    glyph_batch.factor=0;glyph_batch.eligible=0;
    // Allocation failure keeps the old conservative rebuild policy.
    desired_factor=3;
    for(size_t n=1;n<=glyph_capacity-glyph_capacity/4;++n)create(manager,n);
    fail_alloc=1;create(manager,99999999);
    assert(glyph_untracked && !validate(manager,99999999));
    desired_factor=1;assert(!validate(manager,99999999));
    return 0;
}
''', encoding='utf-8')
    exe = tmp_path / 'glyph-records.exe'
    subprocess.run([zig, 'cc', '-std=c11', '-O1', '-I'+str(ROOT),
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True, capture_output=True)
