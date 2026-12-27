"""Exercise production viewport and scope code, including renderer transactions."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import pytest

ROOT = Path(__file__).resolve().parents[1]


def function(source, marker):
    start = source.index(marker)
    begin = source.index("{", start)
    end, depth = begin + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def run_cpp(tmp_path, source):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig unavailable")
    path, exe = tmp_path / "ui.cpp", tmp_path / "ui.exe"
    path.write_text(source, encoding="utf-8")
    subprocess.run([zig, "c++", "-std=c++17", "-O1", "-I" + str(ROOT), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True, capture_output=True)


def test_options_and_gviewport(tmp_path):
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
#include <initializer_list>
int main() {
    static_assert(sizeof(PreyGViewport)==52);
    for (auto option : {"auto","garbage","0","20","101",""}) assert(prey_ui_percent_value(option,"")==0);
    assert(prey_ui_percent_value(nullptr,nullptr)==0);
    for (auto option : {"25","35","50","75","100"}) assert(prey_ui_percent_value(option,"")==atoi(option));
    assert(prey_ui_percent_value("100","0")==0);
    assert(prey_ui_percent_value("25","75")==75);
    assert(prey_ui_percent_value("25","101")==25);
    assert(prey_ui_percent_value("25","35junk")==25);
    for (unsigned render : {20u,35u,50u,75u,100u}) for (int ui : {25,35,50,75,100}) {
        unsigned rw=(2400*render/100)&~1u,rh=(1080*render/100)&~1u;
        assert(prey_ui_extent(2400,rw,ui)>=rw && prey_ui_extent(1080,rh,ui)>=rh);
    }
    assert(prey_ui_extent(2400,480,75)==1800);
    assert(prey_ui_extent(1080,216,75)==810);
    assert(prey_ui_extent(2400,2400,25)==2400);
    PreyGViewport v{480,216,0,0,480,216,1,1,478,214,1.0f,1.0f,4};
    assert(prey_ui_fullscreen(&v,480,216));
    auto hi=prey_ui_viewport(v,1800,810);
    assert(hi.width==1800 && hi.height==810 && hi.scissor_left==3 && hi.scissor_top==3);
    assert(hi.scissor_width==1794 && hi.scissor_height==804);
    assert(hi.flags==4 && hi.scale==1 && hi.aspect==1);
    v.flags|=1; assert(!prey_ui_fullscreen(&v,480,216));
    v.flags=0; v.left=1; assert(!prey_ui_fullscreen(&v,480,216));
    v.left=0; v.width=128; assert(!prey_ui_fullscreen(&v,480,216));
    assert(prey_ui_coord(-1,1800,480,0)==-4);
    assert(prey_ui_coord(-1,1800,480,1)==-4);
    unsigned char commands[128]{};uint32_t reset=1,begin=3,unknown=99;
    memcpy(commands,&reset,4);memcpy(commands+4,&begin,4);memcpy(commands+12,&hi,52);
    PreyGViewport decoded{};
    assert(prey_ui_command_viewport(commands,64,&decoded) && decoded.width==1800);
    assert(!prey_ui_command_viewport(commands,63,&decoded));
    memcpy(commands,&unknown,4);assert(!prey_ui_command_viewport(commands,128,&decoded));
    memcpy(commands,&reset,4);hi.flags|=1;memcpy(commands+12,&hi,52);
    assert(!prey_ui_command_viewport(commands,128,&decoded));
    PreyGViewport boxed{448,252,54,0,448,252,0,0,448,252,1,1,0};
    assert(prey_ui_fullscreen(&boxed,556,252));
    auto scaled=prey_ui_viewport_canvas(boxed,556,252,2780,1264);
    assert(scaled.left==270 && scaled.width==2240 && scaled.buffer_width==2240 && scaled.height==1264);
    assert(prey_ui_canvas_width(&scaled)==2780 && prey_ui_fullscreen(&scaled,2780,1264));
    scaled.flags=1;assert(!prey_ui_fullscreen(&scaled,2780,1264));
    PreyUiScope scope{3,556,252,2780,1264};
    auto logical=prey_ui_coordinate_scope(scope,556,252);
    assert(logical.width==556 && logical.height==252 && logical.flags==3);
    assert(prey_ui_coordinate_scope(scope,2780,1264).width==2780);

}
''')


def test_guest_display_restores_viewport_and_nested_scope(tmp_path):
    source = (ROOT / 'android/host/prey_ui.c').read_text(encoding='utf-8')
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
#include <cstring>
#include <cstddef>
#include <cstdio>
#include <atomic>
using std::atomic_int;using std::atomic_load_explicit;using std::atomic_store_explicit;using std::memory_order_relaxed;
static atomic_int ui_scaled_commands;
struct CPU { uint64_t rcx=0,rdx=0,rsp=0,rax=0,r8=0,r9=0; };
struct PreyEditionDesc { struct {uint64_t vtable;void (*original_display)(CPU*);void (*original_set_viewport)(CPU*);} ui; } edition;
static PreyUiScope ui_scope{};
static int hook_valid=1, percent=75;
static int prey_ui_percent() {return percent;}
static int prey_ui_hook_state() {return hook_valid;}
static int prey_screen_size(int*w,int*h){*w=2400;*h=1080;return 1;}
static int prey_render_scaled(int v){return v/5;}
static const PreyEditionDesc* prey_edition(){return &edition;}
static PreyUiScope ui_capture_movie(uint64_t,const PreyUiScope*scope){return scope?*scope:PreyUiScope{};}
static int setter_calls=0,displays=0; static bool expected_scope=true;
static void setter(CPU*c){++setter_calls;memcpy((void*)(c->rcx+0x78),(void*)c->rdx,52);}
void prey_ui_display(CPU*);
struct Movie {uint64_t vtable;char pad[0x70];PreyGViewport viewport;};
static_assert(offsetof(Movie,viewport)==0x78);
static Movie inner;
static void display(CPU*c){
    ++displays; auto* movie=(Movie*)c->rcx;
    if(expected_scope && movie!=&inner){
        assert(movie->viewport.width==480 && movie->viewport.height==216);
        assert(ui_scope.flags==3 && ui_scope.width==480);
        CPU child=*c;child.rcx=(uint64_t)&inner;child.rsp-=4096;
        prey_ui_display(&child);
        assert(ui_scope.flags==3 && movie->viewport.width==480);
    } else assert(ui_scope.flags==0);
    c->rax=123;c->rsp+=8;
}
''' + function(source, 'void prey_ui_display(') + r'''
int main(){
    alignas(16) char stack[16384]{};
    edition.ui.vtable=77;edition.ui.original_display=display;edition.ui.original_set_viewport=setter;
    Movie movie{77,{}, {480,216,0,0,480,216,0,0,480,216,1,1,0}};
    inner=movie;inner.viewport.flags=1;
    CPU cpu;cpu.rcx=(uint64_t)&movie;cpu.rsp=(uint64_t)(stack+sizeof stack-256);
    uint64_t rsp=cpu.rsp;auto original=movie.viewport;
    prey_ui_display(&cpu);
    assert(cpu.rax==123 && cpu.rsp==rsp+8 && setter_calls==0 && displays==2);
    assert(!memcmp(&movie.viewport,&original,52) && ui_scope.flags==0);
    expected_scope=false;percent=0;prey_ui_display(&cpu);
    assert(setter_calls==0 && ui_scope.flags==0);
    percent=75;hook_valid=0;prey_ui_display(&cpu);assert(setter_calls==0);
}
''')


def test_renderer_transaction_and_deferred_scope(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text(encoding='utf-8')
    constructor = source[source.index('Context::UiOperation::UiOperation('):source.index('bool Context::ui_copy(')]
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <atomic>
static std::atomic<bool> ui_enabled{true};
constexpr int MAX_RT=8,PS=4,GS=3,DS=2;
constexpr uint64_t D_VIEWPORT=1,D_SCISSOR=2,D_PIPELINE=4,D_DEPTH=8,D_ALL=~0ull;
#include "android/vulkan/lib/d3d.h"
namespace d3d = rdvk::d3d;
struct Resource{unsigned aspect=6;int mask=0;unsigned samples=1;};
constexpr unsigned VK_IMAGE_ASPECT_COLOR_BIT=1,VK_IMAGE_ASPECT_DEPTH_BIT=2,VK_IMAGE_ASPECT_STENCIL_BIT=4;
using Tex=Resource;static Tex default_tex;
struct View {Resource*resource;unsigned width,height,dxgi;Tex*texture=&default_tex;bool read_only_depth=false,read_only_stencil=false;};
struct SwapChainObject{Resource*back,*ui_image=nullptr;uint64_t ui_synced=0,ui_back_resolves=0;bool ui_active=false;unsigned width=480,height=216;int ui_percent=75,ui_native_width=2400,ui_native_height=1080;struct Alias{Tex*source,*image;uint64_t frame=5;bool synced=true;};std::vector<Alias>ui_depths;uint64_t ui_flagged=0,ui_redirected=0,ui_scaled=0,ui_revision=0;std::unordered_map<unsigned,View*>ui_views;};
static SwapChainObject* chain_ptr;
static SwapChainObject* ui_chain(Resource*r){return r==chain_ptr->back?chain_ptr:nullptr;}
static SwapChainObject* ui_depth_chain(Resource*r){
    for(auto&a:chain_ptr->ui_depths)if(a.source==r)return chain_ptr;return nullptr;
}
static PreyUiScope tls{};
static unsigned tls_reads=0,recognitions=0;
static PreyUiScope ui_scope_get(){++tls_reads;return tls;}
static PreyUiScope ui_scope_set(PreyUiScope s){auto old=tls;tls=s;return old;}
static bool first_time(const char*){++recognitions;return false;}
static void log(const char*,...){}
struct Context {
    enum{PE_TARGETS};
    struct UiOperation{Context&c;View*rt[MAX_RT];View*ds;d3d::VIEWPORT viewport;d3d::RECT scissor;bool engaged=false,mapped=false,depth_write=false,draw=false,emitted=false;
    explicit UiOperation(Context&,const char*,View** =nullptr,const uint32_t* =nullptr);~UiOperation();};
    struct Shader{uint64_t hash;std::vector<uint32_t>words;const std::vector<uint32_t>&spirv()const{return words;}};Shader*shader_[5]{};
    struct Depth{d3d::DEPTH_STENCIL_DESC desc{0,0,8,0,255,255,{}, {1,1,1,8}, {1,1,1,8}};};Depth*depth_=nullptr;
    struct Raster{d3d::RASTERIZER_DESC desc{};};Raster*raster_=nullptr;unsigned sample_mask_=~0u,topology_=4;
    struct Stage{View*srv[128]{};}stage_[5];
    View*rtv_[MAX_RT]{};View*dsv_=nullptr;unsigned rt_count_=1;
    View*ui_pass_rt_[MAX_RT]{};View*ui_pass_ds_=nullptr;View*uav_gfx_[8]{};
    d3d::VIEWPORT viewport_{0,0,480,216,0,1};d3d::RECT scissor_{1,1,479,215};
    PreyUiScope viewport_scope_{},scissor_scope_{};
    bool viewport_set_=true,scissor_set_=true,in_pass_=false;uint64_t dirty_=0;
    struct Clear {bool color=false,depth=false,stencil=false;} clear_[9];
    unsigned ends=0,begins=0,prepares=0;bool allow_prepare=true;
    void ui_poll(SwapChainObject*){}
    void ui_trace(const char*,Resource*,bool){}
    uint64_t frames=5;unsigned copies=0,stencil_ref_=0;View*mapped_depth=nullptr;
    void ui_read(Resource*);void ui_write(Resource*);bool ui_depth_writes(const View*)const;
    bool ui_blit(Resource*d,Resource*s,unsigned){++copies;d->mask=s->mask;return true;}
    template<typename Command> void with_ui(const char*,View**,Command&&,const uint32_t* =nullptr);
    template<typename Command> void with_ui_draw(const char*,Command&&);
    void ui_fallback(SwapChainObject*s,const char*){s->ui_active=false;allow_prepare=false;}
    bool ui_prepare(SwapChainObject*s,View*v,View*,bool=false){++prepares;if(allow_prepare){s->ui_active=true;if(!s->ui_views.count(v->dxgi))s->ui_views[v->dxgi]=s->ui_views.begin()->second;}return s->ui_active;}
    View*ui_depth_view(SwapChainObject*,View*v){return mapped_depth?mapped_depth:v;}
    void end_pass(int){++ends;in_pass_=false;}
    void begin_pass(bool){++begins;in_pass_=true;std::copy(rtv_,rtv_+8,ui_pass_rt_);ui_pass_ds_=dsv_;for(auto&c:clear_)c={};}
};
''' + function((ROOT / 'android/vulkan/lib/context.h').read_text(), '    template<typename Command>').replace('void with_ui(', 'void Context::with_ui(').replace('const uint32_t* depth_clear = nullptr','const uint32_t* depth_clear') + '\n' + 'template<typename Command>\n' + function((ROOT / 'android/vulkan/lib/context.h').read_text(), '    __attribute__((always_inline)) void with_ui_draw(').replace('void with_ui_draw(', 'void Context::with_ui_draw(') + '\n' + function(source,'void Context::ui_read(') + function(source,'void Context::ui_write(') + function(source,'bool Context::ui_depth_writes(') + constructor + '\n' + function((ROOT / 'android/vulkan/lib/ui_scope.h').read_text(), 'struct UiReplayScope {') + r''';
int main(){
    Resource back,high,other;View low{&back,480,216,28},hi{&high,1800,810,28},offscreen{&other,480,216,28};
    SwapChainObject chain;chain.back=&back;chain.ui_views[28]=&hi;chain_ptr=&chain;
    Context c;c.rtv_[0]=&low;PreyUiScope recorded{3,480,216,1800,810};
    { UiReplayScope replay(recorded);c.with_ui("indexed",nullptr,[&] {
      assert(c.rtv_[0]==&hi && c.viewport_.Width==1800 && c.scissor_.left==4 && c.scissor_.right==1796);
      c.begin_pass(false);
    }); }
    assert(tls.flags==0 && c.rtv_[0]==&low && c.viewport_.Width==480 && c.in_pass_);
    {Context::UiOperation op(c,"posteffect");assert(c.rtv_[0]==&hi && c.viewport_.Width==1800);}
    assert(c.ends==0 && chain.ui_redirected==2 && chain.ui_flagged==1);
    // A clear through another format view must also create the bound RTV alias.
    View srgb{&back,480,216,29};chain.ui_views.erase(28);chain.ui_views[29]=&hi;
    {UiReplayScope replay(recorded);View* clear=&srgb;Context::UiOperation op(c,"clear",&clear);assert(c.rtv_[0]==&hi && clear==&hi);}
    assert(chain.ui_views.count(28));
    c.viewport_={0,0,1800,810,0,1};c.scissor_={3,3,1797,807};c.viewport_scope_=c.scissor_scope_=recorded;
    {Context::UiOperation op(c,"fade");assert(c.viewport_.Width==1800 && c.scissor_.right==1797);}
    chain.ui_active=false;c.allow_prepare=false;c.in_pass_=false;
    {UiReplayScope replay(recorded);Context::UiOperation op(c,"indexed");assert(c.rtv_[0]==&low && c.viewport_.Width==480 && c.scissor_.right==479);}
    c.rtv_[0]=&offscreen;
    {UiReplayScope replay(recorded);Context::UiOperation op(c,"intermediate");assert(c.rtv_[0]==&offscreen && c.viewport_.Width==480);}
    {UiReplayScope a(recorded);{UiReplayScope b({});assert(tls.flags==0);}assert(tls.flags==3);}assert(tls.flags==0);
    // The feature must not materialize clears early inside the 3D part.
    c.in_pass_=false;c.clear_[0].color=true;unsigned passes=c.begins;
    {Context::UiOperation op(c,"scene");}
    assert(c.begins==passes && c.clear_[0].color && !c.in_pass_);
    c.clear_[0].color=false;c.rtv_[0]=&low;c.allow_prepare=true;chain.ui_active=false;
    Context::Depth depth;Context::Shader glyph_vs{0x6b75d1320d0162d9ull},glyph_ps{0xb7ce9a2163ba804eull};
    View atlas{&other,1024,1024,65};c.depth_=&depth;c.shader_[0]=&glyph_vs;c.shader_[PS]=&glyph_ps;c.stage_[PS].srv[0]=&atlas;
    {Context::UiOperation op(c,"hud");assert(c.rtv_[0]==&hi);}
    chain.ui_active=false;depth.desc.DepthEnable=true;
    {Context::UiOperation op(c,"world_glyph");assert(c.rtv_[0]==&low);}
    depth.desc.DepthEnable=false;atlas.dxgi=61;
    {Context::UiOperation op(c,"non_a8");assert(c.rtv_[0]==&low);}

    // The first HUD art must establish composition before a glyph or mask.
    Context::Shader art_vs{0x2c6a40cbfe41ac6cull},art_ps{0x7151c1a791f14ebeull};
    c.shader_[0]=&art_vs;c.shader_[PS]=&art_ps;
    for(unsigned format:{28u,77u}) {
        atlas.dxgi=format;chain.ui_active=false;
        {Context::UiOperation op(c,"first_hud_art");assert(c.rtv_[0]==&hi);}
    }
    chain.ui_active=false;depth.desc.DepthEnable=true;
    {Context::UiOperation op(c,"world_art");assert(c.rtv_[0]==&low);}
    depth.desc.DepthEnable=false;atlas.dxgi=65;
    {Context::UiOperation op(c,"wrong_art_format");assert(c.rtv_[0]==&low);}
    atlas.dxgi=28;c.shader_[0]=&glyph_vs;
    {Context::UiOperation op(c,"wrong_art_vertex");assert(c.rtv_[0]==&low);}
    c.shader_[0]=&art_vs;c.rt_count_=2;
    {Context::UiOperation op(c,"mrt_art");assert(c.rtv_[0]==&low);}
    c.rt_count_=1;c.shader_[0]=&glyph_vs;c.shader_[PS]=&glyph_ps;

    // Neither an unrelated RTV clear nor a depth-only prelude may read the scene.
    atlas.dxgi=65;c.prepares=0;chain.ui_active=false;View* unrelated=&offscreen;
    {UiReplayScope replay(recorded);Context::UiOperation op(c,"clear",&unrelated);}
    assert(!chain.ui_active && c.prepares==0 && unrelated==&offscreen);
    View depth_view{&other,480,216,0};c.dsv_=&depth_view;View* depth_clear=&depth_view;
    {UiReplayScope replay(recorded);Context::UiOperation op(c,"clear_depth",&depth_clear);}
    assert(!chain.ui_active && c.prepares==0 && depth_clear==&depth_view);

    // Disabled commands do not fetch TLS, recognize glyphs, count, or end a pass.

    // H1: sampling the logical depth synchronizes the OLD mask; the new high
    // stencil write must become dirty again when the operation completes.
    Tex logical_depth,high_depth;logical_depth.mask=0;high_depth.mask=3;
    View logical_ds{&logical_depth,480,216,45,&logical_depth,true,false};
    View high_ds{&high_depth,1800,810,45,&high_depth,true,false};
    chain.ui_depths={{&logical_depth,&high_depth,5,true}};
    c.dsv_=&logical_ds;c.mapped_depth=&high_ds;c.rtv_[0]=&low;c.depth_=&depth;
    depth.desc.StencilEnable=1;depth.desc.StencilWriteMask=255;
    depth.desc.FrontFace={1,1,3,8};depth.desc.BackFace=depth.desc.FrontFace;
    c.in_pass_=false;chain.ui_active=true;
    {Context::UiOperation op(c,"indexed");assert(c.dsv_==&high_ds);
        c.ui_read(&logical_depth);assert(chain.ui_depths[0].synced);
        high_depth.mask=7;c.begin_pass(false);op.emitted=true;
    }
    assert(!chain.ui_depths[0].synced);
    c.ui_read(&logical_depth);assert(logical_depth.mask==7 && chain.ui_depths[0].synced);
    // M1: a draw with both tests disabled cannot invalidate the high mask.
    depth.desc.DepthEnable=depth.desc.StencilEnable=0;c.rtv_[0]=&offscreen;
    unsigned copied=c.copies;
    {Context::UiOperation op(c,"indexed");}
    assert(chain.ui_depths[0].frame==5 && c.copies==copied && high_depth.mask==7);
    // An actual low stencil write invalidates high; KEEP and zero masks do not.
    depth.desc.StencilEnable=1;depth.desc.StencilWriteMask=0;
    {Context::UiOperation op(c,"indexed");}assert(chain.ui_depths[0].frame==5);
    depth.desc.StencilWriteMask=255;depth.desc.FrontFace={1,1,1,8};depth.desc.BackFace=depth.desc.FrontFace;
    {Context::UiOperation op(c,"indexed");}assert(chain.ui_depths[0].frame==5);
    depth.desc.FrontFace.StencilPassOp=3;
    // An async pipeline miss must leave the valid high mask available.
    {Context::UiOperation op(c,"indexed");}assert(chain.ui_depths[0].frame==5);
    c.with_ui_draw("indexed",[&](auto emit){});assert(chain.ui_depths[0].frame==5);
    c.with_ui_draw("indexed",[&](auto emit){emit();});assert(chain.ui_depths[0].frame==UINT64_MAX);
    // The same skipped draw on the mapped path must not dirty a synced alias.
    chain.ui_depths[0].frame=5;chain.ui_depths[0].synced=true;c.rtv_[0]=&low;
    c.with_ui_draw("indexed",[&](auto emit){});assert(chain.ui_depths[0].synced);
    c.with_ui_draw("indexed",[&](auto emit){emit();});assert(!chain.ui_depths[0].synced);
    // Clears count their actual aspect flags even with both tests disabled.
    chain.ui_depths[0].frame=5;chain.ui_depths[0].synced=true;c.rtv_[0]=&low;
    depth.desc.StencilEnable=0;View*clearing=&logical_ds;uint32_t clear_flags=2;
    c.with_ui("clear_depth",&clearing,[&]{c.clear_[8].stencil=true;high_depth.mask=9;},&clear_flags);
    assert(!chain.ui_depths[0].synced);
    c.ui_read(&logical_depth);assert(logical_depth.mask==9);
    c.dsv_=nullptr;c.mapped_depth=nullptr;chain.ui_depths.clear();

    ui_enabled=false;c.in_pass_=true;
    auto reads=tls_reads,locks=recognitions,ends=c.ends;auto flags=chain.ui_flagged;
    unsigned commands=0;c.with_ui("hud",nullptr,[&]{++commands;});
    assert(tls_reads==reads && recognitions==locks && chain.ui_flagged==flags && c.ends==ends);
    assert(commands==1 && c.rtv_[0]==&low);

}
''')


def test_launcher_and_edition_wiring():
    options = json.loads((ROOT / 'android/port.json').read_text(encoding='utf-8'))['options']
    index = next(i for i, option in enumerate(options) if option['key'] == 'render_scale')
    ui = options[index + 1]
    assert ui['key'] == 'ui_resolution' and ui['default'] == 'auto'
    assert [c['value'] for c in ui['choices']] == ['auto', '25', '35', '50', '75', '100']
    assert set(ui['title']) == {'en', 'ru', 'de', 'pl'}
    java = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    assert 'setPortEnv("PORT_OPTION_UI_RESOLUTION", Integer.toString(getUiResolutionPercent()))' in java
    assert 'UI scale' in java and 'Interface resolution (restart)' in java
    deferred = (ROOT / 'android/vulkan/lib/deferred.cpp').read_text()
    assert 'PreyUiScope ui;' not in deferred
    assert deferred.count('s->capture_scope();') == 2
    assert 'struct ScopeChange' in deferred and 'ui_enabled.load(std::memory_order_relaxed)' in deferred
    for ed, display in [('base', '1818AB710'), ('whiplash', '1819DAD10')]:
        desc = (ROOT / f'android/editions/{ed}.c').read_text()
        assert f'__wrap_L_000{display}' in desc and f'desc.ui.display = UINT64_C(0x{display})' in desc
    build = (ROOT / 'tools/build_android.py').read_text()
    assert '--wrap=L_0001818AB710' in build and '--wrap=L_0001819DAD10' in build


def test_initial_full_clear_never_reads_undefined_scene(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text(encoding='utf-8')
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
#include <unordered_map>
constexpr int VK_IMAGE_ASPECT_COLOR_BIT=1;
struct Texture{unsigned samples=1,dxgi=28,vk_format=37;};
struct View{struct{unsigned baseMipLevel=0,baseArrayLayer=0,levelCount=1,layerCount=1;}range;unsigned dxgi=28,format=37;};
struct SwapChainObject{
    bool ui_blocked=false,ui_active=false;int ui_percent=75,ui_native_width=2400,ui_native_height=1080,upscaler=0;
    unsigned width=480,height=216,ui_width=0,ui_height=0,ui_trace=0;Texture*back;Texture*ui_image=nullptr;
    std::unordered_map<unsigned,View*>ui_views;uint64_t ui_revision=0,ui_resolves=0;
};
static Texture image;static View view;static bool allocation=true;
static int ui_hook_state(){return 1;}
static Texture*ui_attachment(unsigned,unsigned,unsigned,unsigned,unsigned){return allocation?&image:nullptr;}
static View*ui_attachment_view(Texture*,int,unsigned,unsigned){return &view;}
static bool ui_blit_supported(Texture*,Texture*){return true;}
static void ui_release(SwapChainObject*s){s->ui_image=nullptr;}
static void log(const char*,...){}
static PreyUiScope ui_scope_get(){return {};}
struct Kind{enum{Rtv};};
struct Context{
    enum{PE_TARGETS};uint64_t frames=0;unsigned scene_reads=0;bool scene_available=false;
    bool ui_prepare(SwapChainObject*,View*,View*,bool=false);
    void ui_read(Texture*){}
    void ui_drain_depth(SwapChainObject*){}
    void ui_fallback(SwapChainObject*s,const char*){s->ui_blocked=true;s->ui_active=false;}
    void end_pass(int){}
    View*ui_depth_view(SwapChainObject*,View*v){return v;}
    bool ui_resolve_scene(SwapChainObject*){++scene_reads;return scene_available;}
};
''' + function(source, 'bool Context::ui_prepare(') + r'''
int main(){
    Texture back;SwapChainObject s;s.back=&back;Context c;
    assert(c.ui_prepare(&s,&view,nullptr,true));
    assert(s.ui_active && !s.ui_blocked && c.scene_reads==0 && s.ui_resolves==0);
    s.ui_active=false;c.scene_available=true;
    assert(c.ui_prepare(&s,&view,nullptr,false) && c.scene_reads==1 && s.ui_resolves==1);
    s.ui_active=false;s.ui_image=nullptr;allocation=false;
    assert(!c.ui_prepare(&s,&view,nullptr,true) && s.ui_blocked && c.scene_reads==1);
}
''')


def test_lockless_playback_uses_its_own_buffer_dimensions(tmp_path):
    source = (ROOT / 'android/host/prey_ui.c').read_text(encoding='utf-8')
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
#include <atomic>
#include <cstdio>
using std::atomic_flag;
using std::atomic_int;using std::atomic_load_explicit;using std::memory_order_relaxed;
static atomic_int ui_scaled_commands{1};
struct CPU { uint64_t rcx=0,rdx=0,rsp=0,rax=0; };
struct Edition { const char*id="test";struct {uint64_t vtable=0;void(*original_playback)(CPU*);}ui;} edition;
static Edition*prey_edition(){return &edition;}
static PreyUiScope ui_scope{},capture{3,480,216,2400,1080};
static int prey_ui_hook_state(){return 1;}
static int mock_percent=75;
static int prey_ui_percent(){return mock_percent;}
static PreyUiScope ui_capture_movie(uint64_t,const PreyUiScope*){return capture;}
static int prey_screen_size(int*w,int*h){*w=2400;*h=1080;return 1;}
static int prey_render_scaled(int v){return v/5;}
static unsigned expected_flags=3,expected_width=1800,calls=0;
static void playback(CPU*c){++calls;assert(ui_scope.flags==expected_flags && ui_scope.width==expected_width);c->rax=77;c->rsp+=8;}
''' + function(source, 'void prey_ui_playback(') + r'''
int main(){
    unsigned char player[0x118]{};uint64_t movie=42;
    uint64_t buffers[28]{};
    unsigned char commands[700]{};uint32_t begin=3,reset=1,create=2;
    memcpy(commands,&reset,4);
    for(unsigned n=0;n<15;++n)memcpy(commands+4+36*n,&create,4);
    PreyGViewport view{1800,810,0,0,1800,810,0,0,1800,810,1,1,0};
    memcpy(commands+544,&begin,4);memcpy(commands+552,&view,52);
    buffers[1]=sizeof commands;buffers[4]=(uint64_t)commands;
    *(uint64_t*)(player+0xa8)=(uint64_t)&movie;
    *(uint64_t*)(player+0x110)=(uint64_t)buffers;
    edition.ui.original_playback=playback;
    CPU cpu;cpu.rcx=(uint64_t)player;ui_scope={2,480,216,600,270};
    prey_ui_playback(&cpu);
    assert(calls==1 && cpu.rax==77 && cpu.rsp==8 && ui_scope.width==600 && ui_scope.flags==2);
    mock_percent=0;expected_flags=0;expected_width=0;
    prey_ui_playback(&cpu);assert(calls==2 && ui_scope.width==600);
    mock_percent=75;
    begin=99;memcpy(commands+544,&begin,4);expected_flags=6;expected_width=2400;
    prey_ui_playback(&cpu);assert(calls==3 && ui_scope.width==600);
}
''')


def test_frame_boundary_preserves_depth_once_per_texture(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text(encoding='utf-8')
    run_cpp(tmp_path, r'''
#include <cassert>
#include <cstdint>
#include <ctime>
#include <vector>
#include <atomic>
static std::atomic<bool> ui_enabled{true};
static void log(const char*,...){}
static int mock_clock(int,timespec*t){t->tv_sec=1;t->tv_nsec=0;return 0;}
#define clock_gettime mock_clock
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif
struct Texture{unsigned aspect=6;};
struct SwapChainObject{
    struct Depth{Texture*source;Texture*image;uint64_t frame;bool synced=false;};std::vector<Depth>ui_depths;
    Texture*ui_image=nullptr;
    bool ui_active=true,ui_blocked=true;unsigned ui_trace=1;
    uint64_t ui_log_ns=0,ui_flagged=0,ui_redirected=0,ui_scaled=0,ui_resolves=0,ui_back_resolves=0;
};
struct Context{
    uint64_t frames=8;unsigned copies=0;
    bool ui_blit(Texture*d,Texture*s,unsigned a){assert(d && s && a==6);++copies;return true;}
    void ui_frame_end(SwapChainObject*);
};
''' + function(source, 'void Context::ui_frame_end(') + r'''
int main(){
    Texture low,high,unused;SwapChainObject s;
    s.ui_depths={{&low,&high,7},{&low,&high,7},{&unused,&high,6}};
    Context c;c.ui_frame_end(&s);
    assert(c.copies==1 && s.ui_depths[0].frame==UINT64_MAX && s.ui_depths[1].frame==UINT64_MAX);
    assert(s.ui_depths[2].frame==6 && !s.ui_active && !s.ui_blocked && s.ui_trace==0);
    c.ui_frame_end(&s);assert(c.copies==1);
}
''')



def test_java_option_policy(tmp_path):
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    activity = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    body = function(activity, 'public int getUiResolutionPercent()')
    valid = function(activity, 'private static boolean validUiResolution(')
    code = """public class UiOptionsCheck {
    String launchUiResolution; int saved = -1;
    Object portPrefs() { return this; }
    static int prefInt(Object p, String key, int fallback) { return ((UiOptionsCheck)p).saved; }
    """ + body + '\n' + valid + """
    public static void main(String[] args) {
        UiOptionsCheck options = new UiOptionsCheck();
        for (String value : new String[]{null,"","auto","0","invalid","20","101"}) {
            options.launchUiResolution=value; options.saved=-1;
            assert options.getUiResolutionPercent()==0;
        }
        for (int selected : new int[]{25,35,50,75,100}) {
            options.saved=-1; options.launchUiResolution=Integer.toString(selected);
            assert options.getUiResolutionPercent()==selected;
            options.saved=50; assert options.getUiResolutionPercent()==50;
            options.saved=0; assert options.getUiResolutionPercent()==selected;
        }
        options.saved=99; assert options.getUiResolutionPercent()==0;
    }
    }
    """
    path = tmp_path / 'UiOptionsCheck.java'
    path.write_text(code, encoding='utf-8')
    subprocess.run([str(java/'javac.exe'),'-encoding','UTF-8','-d',str(tmp_path),str(path)],check=True)
    subprocess.run([str(java/'java.exe'),'-ea','-cp',str(tmp_path),'UiOptionsCheck'],check=True)


def test_shared_edges_empty_intervals_all_heights_and_scales(tmp_path):
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
int main() {
    for (unsigned height=252;height<=1264;++height) {
        for (unsigned scale=20;scale<=100;++scale) {
            unsigned from=prey_ui_extent(height,0,scale);
            for (int edge=-1;edge<=int(from)+1;++edge) {
                int lo=prey_ui_coord(edge,height,from,0);
                int hi=prey_ui_coord(edge,height,from,1);
                assert(lo==hi); // an empty interval stays empty; adjacent edges meet
                assert(prey_ui_coord(edge+1,height,from,0)>=lo);
                assert(double(lo)-0.5 < double(edge)*height/from+1e-9);
                assert(double(lo)+0.5 >= double(edge)*height/from-1e-9);
            }
            assert(prey_ui_coord(0,height,from,0)==0);
            assert(prey_ui_coord(from,height,from,1)==int(height));
            unsigned to=prey_ui_extent(1264,height,scale);
            for (int edge=0;edge<=int(height);++edge) {
                assert(prey_ui_coord(edge,to,height,0)==prey_ui_coord(edge,to,height,1));
                assert(prey_ui_coord(edge,to,height,0)<=prey_ui_coord(edge+1,to,height,1));
            }
        }
    }
}
''')


def test_coordinate_tags_do_not_depend_on_setter_order(tmp_path):
    source = (ROOT / 'android/vulkan/lib/context.cpp').read_text()
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <atomic>
#include <cassert>
namespace d3d {struct VIEWPORT{float TopLeftX,TopLeftY,Width,Height,MinDepth,MaxDepth;};struct RECT{int left,top,right,bottom;};}
static std::atomic<bool> ui_enabled{true};
static PreyUiScope tls{3,556,252,556,252};
static PreyUiScope ui_scope_get(){return tls;}
static struct{bool statecache=true;}gpu;
constexpr unsigned D_VIEWPORT=1,D_SCISSOR=2;
struct Context {
    PreyUiScope viewport_scope_{},scissor_scope_{};
    d3d::VIEWPORT viewport_{0,0,1024,1024,0,1};d3d::RECT scissor_{};
    bool viewport_set_=true,scissor_set_=false;unsigned dirty_=0;
    void set_viewport(const d3d::VIEWPORT&);
    void set_scissor(const d3d::RECT&);
};
''' + function(source,'void Context::set_viewport(') + function(source,'void Context::set_scissor(') + r'''
int main(){
    Context c;c.set_scissor({0,0,556,252});
    c.set_viewport({0,0,556,252,0,1});
    assert(c.scissor_scope_.width==556 && c.scissor_scope_.height==252);
    assert(c.viewport_scope_.width==556 && c.viewport_scope_.height==252);
    tls={};c.set_scissor({0,0,556,252});assert(!c.scissor_scope_.flags);
    ui_enabled=false;tls={3,556,252,556,252};c.set_viewport(c.viewport_);
    assert(!c.viewport_scope_.flags);
}
''')


def test_depth_reads_preserve_alias_and_writes_invalidate(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text()
    run_cpp(tmp_path, r'''
#include <cassert>
#include <cstdint>
#include <vector>
struct Resource{};
struct Texture:Resource{unsigned aspect=6;};
struct SwapChainObject {
    struct Depth{Texture*source,*image;uint64_t frame;bool synced=false;};
    std::vector<Depth>ui_depths;
    bool ui_active=true;uint64_t ui_synced=0,ui_revision=0,ui_back_resolves=0;
    Texture *back=nullptr,*ui_image=nullptr;
};
static SwapChainObject* owner;
static SwapChainObject*ui_chain(Resource*){return nullptr;}
static SwapChainObject*ui_depth_chain(Resource*){return owner->ui_active?owner:nullptr;}
constexpr unsigned VK_IMAGE_ASPECT_COLOR_BIT=1;
struct Context{
    unsigned copies=0;uint64_t frames=5;
    bool ui_blit(Texture*d,Texture*s,unsigned a){assert(d && s && a==6);++copies;return true;}
    void ui_trace(const char*,Texture*,bool){}
    void ui_read(Resource*);void ui_write(Resource*);void ui_drain_depth(SwapChainObject*);
};
''' + function(source,'void Context::ui_read(') + function(source,'void Context::ui_write(') + function(source,'void Context::ui_drain_depth(') + r'''
int main(){
    Texture low,high;SwapChainObject s;owner=&s;
    s.ui_depths={{&low,&high,5},{&low,&high,5}};
    Context c;c.ui_read(&low);c.ui_read(&low);
    assert(c.copies==1 && s.ui_depths[0].frame==5 && s.ui_depths[1].frame==5);
    s.ui_depths[0].synced=s.ui_depths[1].synced=false;
    c.ui_write(&low);
    assert(c.copies==2 && s.ui_depths[0].frame==UINT64_MAX && s.ui_depths[1].frame==UINT64_MAX);
    c.ui_drain_depth(&s);assert(c.copies==2); // never overwrite the new low-size write
    s.ui_depths={{&low,&high,5},{&low,&high,5}};
    s.ui_active=false;c.ui_drain_depth(&s);c.ui_drain_depth(&s);
    assert(c.copies==3 && s.ui_depths[0].synced && s.ui_depths[1].synced);
}
''')


@pytest.mark.parametrize('direct', ['true', 'false'])   # execute_list: the frequent methods without a COM frame, or all with one
def test_sparse_deferred_scopes_cached_nested_and_disabled(tmp_path, direct):
    source = (ROOT / 'android/vulkan/lib/deferred.cpp').read_text()
    scope = (ROOT / 'android/vulkan/lib/ui_scope.h').read_text()
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <optional>
#include <vector>
static std::atomic<bool> ui_enabled{true};
static PreyUiScope tls{};
static unsigned reads=0,sets=0;
static PreyUiScope ui_scope_get(){++reads;return tls;}
static PreyUiScope ui_scope_set(PreyUiScope s){++sets;auto old=tls;tls=s;return old;}
''' + function(scope,'struct UiReplayScope {') + ';\n' + function(source,'struct Command {') + r''';
static_assert(sizeof(Command)==120);
struct CommandStream {
    struct ScopeChange {size_t command;PreyUiScope scope;};
    std::vector<ScopeChange> scopes;PreyUiScope last_scope{};std::vector<Command>commands;
''' + function(source,'    void capture_scope(') + r'''
    void add(unsigned slot=12,uint64_t p=0) {Command c{};c.slot=slot;c.args[1]=p;capture_scope();commands.push_back(c);}
};
struct CommandListObject {CommandStream*stream;};
struct SavedState{};
struct {void save_state(SavedState&){}void clear_state(){}void restore_state(SavedState&){};bool direct_lists(){return ''' + direct + r''';}}g_ctx;
struct CPU{uint64_t rcx,rdx,r8,r9,rsp;char xmm[16][16];};
static void* g_context=nullptr;
static uint64_t guest_of(void*){return 0;}
static CommandListObject*object_of(uint64_t p){return (CommandListObject*)p;}
static std::vector<unsigned> seen;
static bool immediate_call(CPU*,unsigned){seen.push_back(tls.flags);return true;}
static void replay_upload(const Command&){seen.push_back(tls.flags);}
static bool replay_direct(const Command&){seen.push_back(tls.flags);return true;}
static void stop(const char*,...){abort();}
constexpr uint16_t UPLOAD=0xffff;
''' + function(source,'void execute_list(') + r'''
int main(){
    CommandStream s;ui_enabled=false;s.add();assert(reads==0);
    ui_enabled=true;s.add();tls={3,556,252,556,252};s.add();s.add();tls={};s.add();
    assert(s.scopes.size()==2 && s.scopes[0].command==2 && s.scopes[1].command==4);
    CommandListObject list{&s};tls.flags=99;execute_list(&list,true);
    assert((seen==std::vector<unsigned>{0,0,3,3,0}) && tls.flags==99);
    CommandStream child;tls={};child.add();CommandListObject nested{&child};
    CommandStream parent;tls.flags=3;parent.add();parent.add(58,(uint64_t)&nested);parent.add(UPLOAD);
    CommandListObject outer{&parent};seen.clear();execute_list(&outer,false);
    assert((seen==std::vector<unsigned>{3,0,3}) && tls.flags==3);

    CommandStream mixed;tls={3,556,252,556,252};mixed.add();
    auto before_reads=reads;ui_enabled=false;tls={};mixed.add();mixed.add();
    assert(reads==before_reads && mixed.scopes.size()==2 && !mixed.scopes[1].scope.flags);
    ui_enabled=true;CommandListObject mixed_list{&mixed};seen.clear();execute_list(&mixed_list,false);
    assert((seen==std::vector<unsigned>{3,0,0}));tls.flags=3;
    ui_enabled=false;seen.clear();auto writes=sets;execute_list(&list,false);
    assert(sets==writes && tls.flags==3 && (seen==std::vector<unsigned>{3,3,3,3,3}));
}
''')


def test_depth_layout_aspects(tmp_path):
    source = (ROOT / 'android/vulkan/lib/context.cpp').read_text()
    run_cpp(tmp_path, r'''
#include <cassert>
using VkImageLayout=int;
enum {VK_IMAGE_ASPECT_STENCIL_BIT=4,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL=10,
VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL=11,VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL=12,
VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL=13};
struct Texture{unsigned aspect=6;bool ui_attachment=true;};struct View{Texture*texture;bool read_only_depth,read_only_stencil;};
''' + function(source,'static VkImageLayout depth_attachment_layout(') + r'''
int main(){
    Texture t;View v{&t,false,false};assert(depth_attachment_layout(&v)==11);
    v.read_only_depth=true;assert(depth_attachment_layout(&v)==12);
    v.read_only_stencil=true;assert(depth_attachment_layout(&v)==10);
    v.read_only_depth=false;assert(depth_attachment_layout(&v)==13);
    t.aspect=2;assert(depth_attachment_layout(&v)==11);
    v.read_only_depth=true;assert(depth_attachment_layout(&v)==10);
    t.aspect=6;t.ui_attachment=false;v.read_only_stencil=false;
    assert(depth_attachment_layout(&v)==10); // composition-off legacy layout is unchanged
}
''')



def test_command_playback_tags_first_command_and_restores_nested_scope(tmp_path):
    source = (ROOT / 'android/host/prey_ui.c').read_text()
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include <atomic>
#include <cassert>
#include <cstdio>
using std::atomic_flag;
struct CPU{uint64_t rcx=0,rax=0,rsp=0;};
struct Edition{const char*id="test";struct{void(*original_command_playback)(CPU*);}ui;}edition;
using PreyEditionDesc=Edition;
static Edition*prey_edition(){return &edition;}
static PreyUiScope ui_scope{3,556,252,556,252};
static int percent=100,render_scale=20;
static int prey_ui_percent(){return percent;}
static int prey_ui_hook_state(){return 1;}
static int prey_screen_size(int*w,int*h){*w=2780;*h=1264;return 1;}
static int prey_render_scaled(int v){return ((v*render_scale+50)/100)&~1;}
static unsigned expected_flags=3,calls=0;
static void playback(CPU*c){
    ++calls;assert(ui_scope.flags==expected_flags);
    if(expected_flags==3)assert(ui_scope.width==556 && ui_scope.height==252);
    c->rax=77;c->rsp+=8;
}
''' + function(source,'void prey_ui_command_playback(') + r'''
int main(){
    uint32_t commands[180]{};commands[0]=1;
    for(unsigned n=0;n<15;++n)commands[1+9*n]=2;
    commands[136]=3;
    PreyGViewport view{448,252,54,0,448,252,54,0,448,252,1,1,0};
    memcpy((char*)commands+552,&view,sizeof view);
    uint64_t buffer[7]{};buffer[1]=sizeof commands;buffer[4]=(uint64_t)commands;
    edition.ui.original_command_playback=playback;
    CPU cpu;cpu.rcx=(uint64_t)buffer;
    prey_ui_command_playback(&cpu);
    assert(calls==1 && cpu.rax==77 && cpu.rsp==8 && ui_scope.flags==3 && buffer[0]==0);
    buffer[0]=4;prey_ui_command_playback(&cpu);assert(calls==2 && buffer[0]==4);
    // Both guest interpreters reset +0 before reading; a replay leaves it at end.
    buffer[0]=buffer[1];prey_ui_command_playback(&cpu);assert(calls==3 && buffer[0]==buffer[1]);
    percent=0;expected_flags=0;prey_ui_command_playback(&cpu);assert(ui_scope.flags==3);
    percent=100;render_scale=100;prey_ui_command_playback(&cpu);assert(ui_scope.flags==3);
    render_scale=20;view.flags=1;memcpy((char*)commands+552,&view,sizeof view);
    expected_flags=6;prey_ui_command_playback(&cpu);assert(ui_scope.flags==3);
    ui_scope={};expected_flags=0;prey_ui_command_playback(&cpu);assert(!ui_scope.flags);
}
''')


def test_depth_clear_only_mirrors_views_covering_alias_subresource(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text()
    run_cpp(tmp_path, r'''
#include <cassert>
#include <cstdint>
#include <vector>
using VkImageAspectFlags=unsigned;
constexpr unsigned VK_IMAGE_ASPECT_DEPTH_BIT=2,VK_IMAGE_ASPECT_STENCIL_BIT=4,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL=1;
struct VkImageSubresourceRange{unsigned aspectMask,baseMipLevel,levelCount,baseArrayLayer,layerCount;};
struct VkClearDepthStencilValue{float depth;unsigned stencil;};
struct Resource{};struct Texture:Resource{unsigned aspect=6,image=1;};
struct View{Resource*resource;Texture*texture;VkImageSubresourceRange range;};
struct SwapChainObject{struct Depth{Texture*source,*image;uint64_t frame;bool synced=true;};std::vector<Depth>ui_depths;Texture*back=nullptr;};
static SwapChainObject*owner;
static SwapChainObject*ui_depth_chain(Resource*){return owner;}
static SwapChainObject*ui_chain(Resource*){return nullptr;}
static struct{unsigned cmd(){return 0;}}gpu;
static unsigned clears=0,last_aspect=0;
static struct{
    void vkCmdClearDepthStencilImage(unsigned,unsigned,unsigned,const VkClearDepthStencilValue*v,unsigned,const VkImageSubresourceRange*r){
        assert(v->stencil==7);++clears;last_aspect=r->aspectMask;
    }
}vk;
struct Context{
    enum{PE_CLEAR_DSV};unsigned cmd_=0,rt_count_=0,ends=0;uint64_t frames=5;View*dsv_=nullptr;View*rtv_[1]{};
    void end_pass(unsigned){++ends;}void settle(Texture*){}void transition(Texture*,VkImageSubresourceRange,unsigned,bool){}
    void flush_barriers(){}void use(Texture*){}void ui_trace(const char*,Texture*,bool){}
    void ui_clear_depth_alias(View*,uint32_t,float,uint8_t);
};
''' + function(source,'void Context::ui_clear_depth_alias(') + r'''
int main(){
    Texture low,high;SwapChainObject s;s.ui_depths={{&low,&high,5}};owner=&s;
    View v{&low,&low,{6,0,1,1,1}};Context c;
    c.ui_clear_depth_alias(&v,2,1.0,7);assert(clears==0 && c.ends==0 && s.ui_depths[0].synced);
    v.range={6,1,1,0,1};c.ui_clear_depth_alias(&v,2,1.0,7);assert(clears==0);
    v.range={6,0,1,0,2};c.ui_clear_depth_alias(&v,2,1.0,7);
    assert(clears==1 && c.ends==1 && last_aspect==4 && !s.ui_depths[0].synced);
}
''')


def test_read_only_depth_pending_stencil_clear_precedes_alias_blit(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text()
    run_cpp(tmp_path, r'''
#include <cassert>
#include <cstdint>
#include <initializer_list>
using VkImageAspectFlags=unsigned;
constexpr unsigned VK_IMAGE_ASPECT_COLOR_BIT=1,VK_IMAGE_ASPECT_DEPTH_BIT=2,VK_IMAGE_ASPECT_STENCIL_BIT=4;
constexpr unsigned VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL=1,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL=2;
constexpr unsigned VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT=1,VK_FILTER_LINEAR=1,VK_FILTER_NEAREST=0;
using VkFilter=unsigned;
struct VkFormatProperties{unsigned optimalTilingFeatures=0;};
struct VkImageSubresourceRange{unsigned aspectMask,baseMipLevel,levelCount,baseArrayLayer,layerCount;};
struct VkClearDepthStencilValue{float depth=0;unsigned stencil=0;};
struct VkClearValue{VkClearDepthStencilValue depthStencil;};
struct VkImageBlit{
    struct Sub{unsigned aspectMask,mipLevel,baseArrayLayer,layerCount;}srcSubresource{},dstSubresource{};
    struct Offset{int x,y,z;}srcOffsets[2]{},dstOffsets[2]{};
};
struct Texture{Texture*image=this;unsigned width=252,height=252,aspect=6,vk_format=1,layout=0;
    int stencil=0;float depth=0;bool written=false,ui_attachment=false;uint64_t ui_transfer_serial=0;};
struct View{Texture*texture;bool read_only_depth=true,read_only_stencil=false;VkImageSubresourceRange range{6,0,1,0,1};};
static unsigned clears=0,blits=0,write_dependencies=0;
static struct{unsigned physical=0;unsigned cmd(){return 1;}uint64_t serial(){return 5;}}gpu;
static struct{
    void vkGetPhysicalDeviceFormatProperties(unsigned,unsigned,VkFormatProperties*){}
    void vkCmdClearDepthStencilImage(unsigned,Texture*t,unsigned layout,const VkClearDepthStencilValue*v,unsigned,const VkImageSubresourceRange*r){
        assert(layout==2 && t->layout==2 && r->aspectMask==4);t->stencil=v->stencil;t->written=true;++clears;
    }
    void vkCmdBlitImage(unsigned,Texture*s,unsigned,Texture*d,unsigned,unsigned,const VkImageBlit*b,VkFilter){
        assert(clears==1 && write_dependencies && s->layout==1 && d->layout==2);
        if(b->srcSubresource.aspectMask==4)d->stencil=s->stencil;
        else d->depth=s->depth;
        ++blits;
    }
}vk;
static bool ui_blit_supported(Texture*,Texture*){return true;}
constexpr unsigned MAX_RT=8,D_ALL=255;
struct Context{
    struct PendingClear{bool color=false,depth=false,stencil=false,discard=false;VkClearValue value{};};
    PendingClear clear_[9];View*dsv_=nullptr;bool in_pass_=false;unsigned cmd_=0,dirty_=0;
    enum{PE_COPY};
    void end_pass(unsigned){assert(!clear_[8].stencil);in_pass_=false;}
    void settle(Texture*){}void flush_barriers(){}void use(Texture*){}
    void transition(Texture*t,VkImageSubresourceRange,unsigned layout,bool rebind=false){
        if(t->written){assert(t->layout!=layout || rebind);++write_dependencies;t->written=false;}
        t->layout=layout;
    }
    bool ui_blit(Texture*,Texture*,VkImageAspectFlags);
};
''' + function(source,'bool Context::ui_blit(') + r'''
int main(){
    Texture low,high;low.depth=0.625f;View view{&low};Context c;c.dsv_=&view;
    c.clear_[8].stencil=true;c.clear_[8].value.depthStencil={1,7};
    assert(c.ui_blit(&high,&low,6));
    assert(clears==1 && blits==2 && high.stencil==7 && high.depth==0.625f && !c.clear_[8].stencil);
    assert(write_dependencies==1);
}
''')


def test_resize_publishes_ui_gate_before_first_present(tmp_path):
    source = (ROOT / 'android/vulkan/lib/present.cpp').read_text()
    run_cpp(tmp_path, r'''
#include "android/vulkan/ui_scale.h"
#include "android/vulkan/lib/d3d.h"
#include <atomic>
#include <cassert>
namespace d3d=rdvk::d3d;
static std::atomic<bool>ui_enabled{false};
static int ui_percent(){return 100;}static int ui_hook_state(){return 1;}
static bool ui_native_size(int&w,int&h){w=2780;h=1264;return true;}
struct Texture{std::atomic<void*>ui_owner{nullptr};std::atomic<int>refs{1};};
struct SwapChainObject{unsigned width=2780,height=1264;bool resized=false;d3d::SWAP_CHAIN_DESC1 desc{};
    Texture*back=nullptr;void*back_view=nullptr,*back_view_of=nullptr;uint64_t ui_poll_frame=12;};
static Texture replacement;
static unsigned create_texture(int,const d3d::TEXTURE2D_DESC*,void*,Texture**out){*out=&replacement;return 0;}
static void release(Texture*){}static void ui_release(SwapChainObject*){}
static void log(const char*,...){}static void back_buffer_failed(SwapChainObject*){assert(false);}
static struct{void ui_drain_depth(SwapChainObject*){}void flush(){}}g_ctx;
static struct{unsigned device=0;void wait_idle(){}}gpu;
static struct{void vkDestroyImageView(unsigned,void*,void*){}}vk;
constexpr auto VK_NULL_HANDLE=nullptr;
''' + function(source,'bool ui_native_surface(') + function(source,'uint32_t swapchain_resize(') + r'''
int main(){
    SwapChainObject s;assert(!ui_native_surface(&s));
    assert(swapchain_resize(&s,556,252,28)==0 && ui_enabled);
    assert(s.ui_poll_frame==UINT64_MAX && s.back->ui_owner==&s);
    s.ui_poll_frame=12;
    assert(swapchain_resize(&s,2780,1264,28)==0 && !ui_enabled && s.ui_poll_frame==UINT64_MAX);
}
''')


def test_glyph_build_stamp_tracks_transitive_ui_extent_header(tmp_path):
    import ast
    import hashlib
    from types import SimpleNamespace
    source = (ROOT / 'tools/build_android.py').read_text()
    nodes = [n for n in ast.parse(source).body if isinstance(n, ast.FunctionDef)
             and n.name in ('compile_one', 'stamp_ok')]
    unit = tmp_path / 'android/host/prey_ui_glyph.c'
    unit.parent.mkdir(parents=True)
    unit.write_text('#include "prey_ui_glyph_policy.h"\n')
    (unit.parent / 'prey_ui_glyph_policy.h').write_text('#include "../vulkan/ui_scale.h"\n')
    extent = tmp_path / 'android/vulkan/ui_scale.h'
    extent.parent.mkdir(parents=True)
    extent.write_text('extent policy one\n')
    calls = []

    def compiler(command, **kwargs):
        calls.append(command)
        Path(command[-1]).write_bytes(b'object')
        return SimpleNamespace(returncode=0)

    namespace = dict(Path=Path, ROOT=tmp_path, hashlib=hashlib,
                     subprocess=SimpleNamespace(run=compiler))
    exec(compile(ast.Module(body=nodes, type_ignores=[]), '<build stamp>', 'exec'), namespace)
    obj = tmp_path / 'glyph.o'
    compile_one = namespace['compile_one']
    assert compile_one('clang', 'clang++', [], unit, obj)[1] == 'compiled'
    assert compile_one('clang', 'clang++', [], unit, obj)[1] == 'reused'
    extent.write_text('extent policy two\n')
    assert compile_one('clang', 'clang++', [], unit, obj)[1] == 'compiled'
    assert len(calls) == 2


def test_depth_write_policy_against_reachable_fragment_outcomes(tmp_path):
    source = (ROOT / 'android/vulkan/lib/ui_composition.inc').read_text()
    run_cpp(tmp_path, r'''
#include "android/vulkan/lib/d3d.h"
#include <cassert>
#include <initializer_list>
#include <vector>
namespace d3d=rdvk::d3d;
constexpr unsigned VK_IMAGE_ASPECT_DEPTH_BIT=2,VK_IMAGE_ASPECT_STENCIL_BIT=4;
struct Texture{unsigned aspect=6,samples=1;};
struct View{Texture*texture;bool read_only_depth=false,read_only_stencil=false;};
struct Depth{d3d::DEPTH_STENCIL_DESC desc{};};
struct Raster{d3d::RASTERIZER_DESC desc{};};
constexpr unsigned GS=3,DS=2;
struct Shader{std::vector<uint32_t>words;const std::vector<uint32_t>&spirv()const{return words;}};
struct Context{Depth*depth_;unsigned stencil_ref_=0,sample_mask_=~0u,topology_=4;Raster*raster_=nullptr;Shader*shader_[5]{};bool ui_depth_writes(const View*)const;};
''' + function(source,'bool Context::ui_depth_writes(') + r'''
static bool compare(unsigned a,unsigned b,unsigned f){
    switch(f){case 1:return false;case 2:return a<b;case 3:return a==b;case 4:return a<=b;
    case 5:return a>b;case 6:return a!=b;case 7:return a>=b;default:return true;}
}
int main(){
    Texture t;View v{&t};Depth depth;Context c{&depth};auto&d=depth.desc;
    for(unsigned func=1;func<=8;++func)for(unsigned position=0;position<3;++position)
    for(unsigned mask:{0u,0x55u,255u})for(unsigned ref:{0u,0x12u,255u})
    for(unsigned depth_func:{1u,2u,8u})for(unsigned flags=0;flags<64;++flags){
        d={};d.DepthEnable=flags&1;d.DepthWriteMask=!!(flags&2);d.DepthFunc=depth_func;
        d.StencilEnable=!!(flags&4);d.StencilReadMask=mask;d.StencilWriteMask=(flags&8)?255:0;
        v.read_only_depth=flags&16;v.read_only_stencil=flags&32;c.stencil_ref_=ref;
        d.FrontFace=d.BackFace={1,1,1,func};
        auto&face=d.FrontFace;
        if(position==0)face.StencilFailOp=3;
        if(position==1)face.StencilDepthFailOp=3;
        if(position==2)face.StencilPassOp=3;
        d.BackFace=face;
        bool expected=false;
        for(unsigned stored=0;stored<256 && !expected;++stored)for(unsigned depth_pass=0;depth_pass<2;++depth_pass){
            if((!d.DepthEnable || depth_func==8) && !depth_pass)continue;
            if(d.DepthEnable && depth_func==1 && depth_pass)continue;
            bool stencil_pass=!d.StencilEnable || compare(ref&mask,stored&mask,func);
            unsigned op=!stencil_pass?face.StencilFailOp:!depth_pass?face.StencilDepthFailOp:face.StencilPassOp;
            expected|=stencil_pass && depth_pass && d.DepthEnable && d.DepthWriteMask && !v.read_only_depth;
            expected|=d.StencilEnable && d.StencilWriteMask && !v.read_only_stencil && op!=1;
        }
        assert(c.ui_depth_writes(&v)==expected);
    }
    v.read_only_depth=false;v.read_only_stencil=false;
    d={};d.StencilEnable=1;d.StencilWriteMask=255;d.FrontFace={1,1,1,8};d.BackFace={1,1,3,8};
    assert(!c.ui_depth_writes(&v)); // default back-face culling excludes its REPLACE
    Raster raster;raster.desc.CullMode=1;c.raster_=&raster;assert(c.ui_depth_writes(&v));
    c.sample_mask_=0;assert(!c.ui_depth_writes(&v));c.sample_mask_=~0u;
    // Single-sample aliases only consume mask bit 0.
    d.DepthEnable=1;d.DepthWriteMask=1;d.DepthFunc=8;d.StencilEnable=0;
    c.sample_mask_=2;assert(!c.ui_depth_writes(&v));
    c.sample_mask_=3;assert(c.ui_depth_writes(&v));
    // Points and lines use front stencil regardless of polygon culling.
    d.DepthEnable=0;d.StencilEnable=1;d.FrontFace={1,1,3,8};d.BackFace={1,1,1,8};
    raster.desc.CullMode=2;
    for(unsigned topology:{1u,2u,3u,10u,11u}){c.topology_=topology;assert(c.ui_depth_writes(&v));}
    c.topology_=4;assert(!c.ui_depth_writes(&v));
    Shader output;
    for(unsigned mode:{27u,28u}){
        output.words={0x07230203,0,0,2,0,(3u<<16)|16u,1,mode};
        c.shader_[GS]=&output;assert(c.ui_depth_writes(&v));
    }
    output.words.back()=29;assert(!c.ui_depth_writes(&v));
    c.shader_[GS]=nullptr;c.shader_[DS]=&output;
    output.words.back()=25;assert(c.ui_depth_writes(&v));
    output.words.back()=22;assert(!c.ui_depth_writes(&v));
    output.words.insert(output.words.end(),{(3u<<16)|16u,1,10});assert(c.ui_depth_writes(&v));
    c.shader_[DS]=nullptr;c.topology_=4;
    c.depth_=nullptr;assert(c.ui_depth_writes(&v)==!v.read_only_depth); // default depth state
    assert(!c.ui_depth_writes(nullptr));
}
''')

