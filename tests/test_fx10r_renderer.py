"""Clear ordering regressions using the production clear and settle bodies."""
from test_ui_resolution import ROOT, function, run_cpp


def test_empty_aspects_mixed_stencil_clear_and_transfer_rebind(tmp_path):
    source = (ROOT / 'android/vulkan/lib/context.cpp').read_text()
    run_cpp(tmp_path, r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>
using VkImageAspectFlags=unsigned;
constexpr unsigned VK_IMAGE_ASPECT_COLOR_BIT=1,VK_IMAGE_ASPECT_DEPTH_BIT=2,VK_IMAGE_ASPECT_STENCIL_BIT=4;
constexpr unsigned VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL=2,MAX_RT=8,D_ALL=255;
struct VkImageSubresourceRange{unsigned aspectMask=6,baseMipLevel=0,levelCount=1,baseArrayLayer=0,layerCount=1;};
struct VkClearDepthStencilValue{float depth=0;unsigned stencil=0;};
struct VkClearValue{unsigned color=0;VkClearDepthStencilValue depthStencil;};
struct VkClearAttachment{unsigned aspectMask,colorAttachment;VkClearValue clearValue;};
struct VkClearRect{struct{struct{int x,y;}offset;struct{unsigned width,height;}extent;}rect;unsigned baseArrayLayer,layerCount;};
struct Texture{
    struct HeldClear{bool color=false,depth=false,stencil=false;VkClearValue value;VkImageSubresourceRange range;unsigned width=8,height=8,format=0;}held;
    unsigned vk_format=0;Texture*image=this;unsigned aspect=6,layout=2,dxgi=45;float depth=0.625f;unsigned stencil=0;bool ui_attachment=false;
    bool holds_clear()const{return held.color||held.depth||held.stencil;}
};
struct View{Texture*texture;VkImageSubresourceRange range;bool read_only_depth=false,read_only_stencil=false;unsigned width=8,height=8;};
static unsigned clears=0,rebinds=0,ui_calls=0,alias_calls=0;
using VkClearColorValue=unsigned;
static unsigned image_clear_value(unsigned value,unsigned,unsigned){return value;}   // its own test: test_tile_barriers.py
static struct{unsigned cmd(){return 1;}}gpu;
static struct{void flush(unsigned){}}barriers;
static bool tracing=false;
static void log(const char*,...){}
static uint32_t transfer_begin(unsigned){return 0;}
static void transfer_end(unsigned,unsigned,const char*,Texture*){}
static struct{
    void vkCmdClearDepthStencilImage(unsigned,Texture*t,unsigned layout,const VkClearDepthStencilValue*v,unsigned,const VkImageSubresourceRange*r){
        assert(layout==2 && t->layout==2 && r->aspectMask && !(r->aspectMask&~t->aspect));
        if(r->aspectMask&2)t->depth=v->depth;
        if(r->aspectMask&4)t->stencil=v->stencil;
        ++clears;
    }
    void vkCmdClearColorImage(unsigned,Texture*,unsigned,const unsigned*,unsigned,const VkImageSubresourceRange*){assert(false);}
    void vkCmdClearAttachments(unsigned,unsigned,const VkClearAttachment*,unsigned,const VkClearRect*){assert(false);}
}vk;
struct Context{
    enum{PE_CLEAR_DSV,PE_SPLIT};
    struct PendingClear{bool depth=false,stencil=false;VkClearValue value;}clear_[9];
    View*dsv_=nullptr;bool in_pass_=false,pass_area_limited_=false,fold=true;unsigned dirty_=0,cmd_=0,held_settled_=0,hold_calls=0;
    std::vector<Texture*>held_;
    bool pass_stale_=false;void sync_pass(){pass_stale_=false;}   // debug.prey.rdvk_decalmerge: off
    void ui_clear_depth_alias(View*,uint32_t,float,uint8_t){++alias_calls;}
    template<class F>void with_ui(const char*,View**,F f,const uint32_t*){++ui_calls;f();}
    void end_pass(unsigned){assert(!clear_[8].stencil);in_pass_=false;}
    bool hold_clear(View*v,bool color,bool depth,bool stencil,const VkClearValue&value){
        ++hold_calls;if(!fold||v==dsv_)return false;
        assert(color||depth||stencil);auto&h=v->texture->held;h.color=color;h.depth=depth;h.stencil=stencil;h.value=value;h.range=v->range;
        held_.push_back(v->texture);return true;
    }
    void drop_held(Texture*t){t->held={};held_.erase(std::remove(held_.begin(),held_.end(),t),held_.end());}
    void transition(Texture*t,const VkImageSubresourceRange&,unsigned layout,bool rebind=false){
        // Starting in TRANSFER_DST reproduces the alias-drain -> clear WAW.
        assert(t->layout!=layout||rebind);if(rebind)++rebinds;t->layout=layout;
    }
    void use(Texture*){}
    void clear_dsv(View*,uint32_t,float,uint8_t);
    void settle(Texture*);
};
''' + function(source, 'void Context::clear_dsv(') + '\n' +
        function(source, 'void Context::settle(') + r'''
int main(){
    Context c;Texture t;View v{&t};t.aspect=v.range.aspectMask=2;
    for(bool fold:{false,true}){
        c.fold=fold;c.clear_dsv(&v,2,1,7);
        assert(!clears&&!ui_calls&&!alias_calls&&c.held_.empty()&&!c.hold_calls);
    }
    // Available aspects are intersected before alias handling or holding.
    c.fold=true;c.clear_dsv(&v,3,0.25f,7);
    assert(alias_calls==1 && t.held.depth&&!t.held.stencil && c.held_.size()==1);
    c.settle(&t);assert(t.depth==0.25f && c.held_.empty() && rebinds==1);
    c.fold=false;c.clear_dsv(&v,1,0.5f,7);
    assert(t.depth==0.5f && rebinds==2 && clears==2);
    // Logical read-only depth, writable stencil: no invalid pending loadOp.
    t.aspect=v.range.aspectMask=6;v.read_only_depth=true;t.depth=0.625f;
    for(bool bound:{false,true})for(bool fold:{false,true})for(bool open:{false,true}){
        c.dsv_=bound?&v:nullptr;c.fold=fold;c.in_pass_=open;
        unsigned held=c.hold_calls,prior=clears;
        c.clear_dsv(&v,2,1,7);
        assert(clears==prior+1 && c.hold_calls==held && c.held_.empty());
        assert(t.depth==0.625f && t.stencil==7 && !c.clear_[8].stencil);
        c.end_pass(0); // target change before any tagged draw
    }
    // A view exposing depth alone cannot clear the texture's stencil aspect.
    v.range.aspectMask=2;unsigned prior=clears,alias_prior=alias_calls;
    c.clear_dsv(&v,2,1,9);assert(clears==prior && alias_calls==alias_prior);
}
''')


def test_draws_report_actual_submission_after_pipeline_lookup(tmp_path):
    source = (ROOT / 'android/vulkan/lib/context.cpp').read_text()
    run_cpp(tmp_path, r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <initializer_list>
constexpr unsigned VS=0,VK_NULL_HANDLE=0,VK_INDEX_TYPE_UINT32=1,D_IB=2;
struct Buffer{unsigned buffer=1,offset=0;};
namespace geometry{
static std::atomic<bool>drawing{false};
static Buffer*draw(unsigned,unsigned,int,bool){return nullptr;}
}
static bool tracing=false;
static unsigned emitted_calls=0;
static struct{unsigned index=0;}bound_buffers;   // what the command buffer has bound
static struct{
    void vkCmdDraw(unsigned,unsigned,unsigned,unsigned,unsigned){++emitted_calls;}
    void vkCmdDrawIndexed(unsigned,unsigned,unsigned,unsigned,int,unsigned){++emitted_calls;}
    void vkCmdDrawIndirect(unsigned,unsigned,unsigned,unsigned,unsigned){++emitted_calls;}
    void vkCmdDrawIndexedIndirect(unsigned,unsigned,unsigned,unsigned,unsigned){++emitted_calls;}
    void vkCmdBindIndexBuffer(unsigned,unsigned,unsigned,unsigned){}
}vk;
struct Context{
    unsigned shader_[5]{1},cmd_=1,bound_pipeline_=0,pass_vk_draws_=0,dirty_=0,diag_indexed_draws_=0;
    Buffer index;Buffer*ib_=&index;bool pass_big_=false,fp_lowres_=false,next_pipeline=false,last_emitted=false;
    bool skip_draw(){return false;}bool fp_skip_draw(){return false;}
    template<class F>void with_ui_draw(const char*,F command){last_emitted=false;command([&]{last_emitted=true;});}
    bool compute_hidden_=false;void geometry_visible(){compute_hidden_=false;}   // debug.prey.rdvk_fragbarrier: off
    template<class F>void dual_draw(F&&){}   // the driver has dualSrcBlend
    bool decal_draw(unsigned,unsigned,int,unsigned){return false;}void decal_drawn(){}   // debug.prey.rdvk_decalmerge: off
    void prepare_draw(){bound_pipeline_=next_pipeline;}
    void trace_draw(const char*,unsigned,unsigned,bool){}
    void note_big_draw(const char*,unsigned,unsigned,unsigned){}
    void record_draw(const char*){}
    void sample_indices(unsigned,unsigned,int){}
    void capture_after_draw(){}
    void use(Buffer*){}
    void fp_finish_lowres(){bound_pipeline_=0;}
    void draw(uint32_t,uint32_t,uint32_t,uint32_t);
    void draw_indexed(uint32_t,uint32_t,int32_t,uint32_t,uint32_t,bool);
    void draw_indirect(Buffer*,uint32_t,bool);
};
''' + function(source, 'void Context::draw(') + '\n' +
        function(source, 'void Context::draw_indexed(') + '\n' +
        function(source, 'void Context::draw_indirect(') + r'''
int main(){
    Context c;Buffer args;
    for(bool pipeline:{false,true}){
        c.next_pipeline=pipeline;
        unsigned before=emitted_calls;
        c.draw(3,0,1,0);assert(c.last_emitted==pipeline);
        c.draw_indexed(3,0,0,1,0,false);assert(c.last_emitted==pipeline);
        c.draw_indirect(&args,0,false);assert(c.last_emitted==pipeline);
        c.draw_indirect(&args,0,true);assert(c.last_emitted==pipeline);
        assert(emitted_calls==before+(pipeline?4:0));
    }
    // Epilogue state changes cannot erase an already emitted draw.
    c.next_pipeline=true;c.fp_lowres_=true;
    c.draw(3,0,1,0);assert(c.last_emitted && !c.bound_pipeline_);
    c.draw_indexed(3,0,0,1,0,false);assert(c.last_emitted && !c.bound_pipeline_);
}
''')
