/* Mobile geometry: simplified index data for static meshes, part of android/dxvk/bridge.cpp.
 *
 * The Frostpunk module of the same name, adapted to CryEngine for the launcher option "Model
 * detail" (weak devices).  A tile-based GPU shades and bins every vertex whatever the output size,
 * and Prey draws the scene several times a frame (shadow cascades, z-prepass, G-buffer), so on a
 * weak GPU the frame is vertex work - and the game's own LODs stop at the artists' last level.
 * meshoptimizer (third_party/meshoptimizer, v0.25) derives coarser index data while the game runs.
 *
 * Nothing of the vertex data changes.  For a triangle-list range that the game draws from a static
 * index buffer, a worker thread runs meshoptimizer (absolute error bound, attribute-aware, small
 * loose parts pruned, then vertex-cache order) over the positions and texture coordinates of the
 * vertices the range uses.  The result is written into the same range of the same index buffer -
 * simplified triangles first, the rest of the range filled with degenerate triangles - and later
 * draws of that exact range ask for the shorter count.  Any other draw that reads these indices (a
 * bigger range around it, an indirect draw) still gets a valid picture.
 *
 * Safety rules:
 *  - a range is an "atom": no two atoms overlap.  A draw that cuts through an atom restores the
 *    original indices of that atom at once and the atom is given up;
 *  - a simplified range is tied to the vertex buffer, stride, base vertex and input layout it was
 *    computed from; a draw of the same indices with other vertices restores the original;
 *  - dynamic buffers, other topologies, other position formats, skinned layouts (BLENDINDICES or
 *    BLENDWEIGHT in any stream) and small ranges are left alone.
 *
 * CryEngine specifics:
 *  - static meshes carry half-float positions (P3S, R16G16B16A16_FLOAT) or floats (P3F);
 *  - r_MultiThreadedDrawing records the world into deferred contexts on job threads.  Every context
 *    keeps its own input-assembler state, reset by ClearState, by FinishCommandList and by
 *    ExecuteCommandList without "restore".  New results reach the GPU from the immediate context
 *    only (its draws, ExecuteCommandList and Present): the render thread writes them before it
 *    executes any command list recorded after they became visible.  Restores are recorded on the
 *    context that needs them;
 *  - draws read the registries under a shared lock; only new ranges and restores take it alone.
 *
 * Model detail: the launcher option model_detail (PORT_OPTION_MODEL_DETAIL; debug.prey.geometry
 * overrides it): full (off), high 25 px, medium 100 px, low 250 px, lowest 500 px of error at the
 * output height; debug.fp.geometry=N (pixels) overrides both.  A change through
 * prey_geometry_detail() restores original indices and queues the ranges again.
 *
 * debug.prey.geomcensus=1 logs what the game does with vertex and index buffers (PREY_GEOM_*),
 * with or without simplification.
 */
namespace geometry {

constexpr unsigned MIN_INDICES=600;              /* 200 triangles: smaller ranges are not worth a job */
constexpr size_t MAX_COPY_BYTES=size_t(48)<<20;  /* one buffer */
constexpr size_t COPY_BUDGET=size_t(256)<<20;    /* all retained copies of static buffers */

struct Element { bool present=false; unsigned slot=0,offset=0; DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN; };
struct Layout { Element position,normal,uv; bool skinned=false; };
struct Copy { std::vector<uint8_t> bytes; };
struct Source {
    IUnknown* buffer=nullptr; IUnknown* layout=nullptr; unsigned offset=0,stride=0; int base=0;
    bool operator==(const Source& o) const { return buffer==o.buffer&&layout==o.layout&&offset==o.offset&&stride==o.stride&&base==o.base; }
};
struct Atom {
    enum State { Pending, Ready, Skip } state=Skip;
    uint32_t first=0,count=0,reduced=0;
    uint64_t ticket=0;
    Source source;
    uint64_t vertex_begin=0,vertex_end=0;        /* bytes of source.buffer the range's vertices occupy */
    uint8_t width=0;                             /* bytes per index */
    std::vector<uint8_t> original;               /* index bytes of the range before the rewrite */
};
struct IndexBuffer {
    std::shared_ptr<Copy> copy;
    std::map<uint32_t,Atom> atoms;               /* by first index */
    bool frozen=false;                           /* read by a draw whose range is unknown: never rewritten again */
};
struct Job {
    uint64_t ticket=0; IUnknown* buffer=nullptr; uint32_t first=0,count=0;
    std::vector<uint32_t> indices; std::shared_ptr<Copy> vertices; Source source; Layout layout; float error=0;
};
struct Result { uint64_t ticket=0; IUnknown* buffer=nullptr; uint32_t first=0; std::vector<uint32_t> indices; };
struct Bound { IUnknown* buffer=nullptr; unsigned stride=0,offset=0; };
/* Input-assembler and output-merger state of one context as the game set it. */
struct ContextState {
    IUnknown* layout=nullptr; IUnknown* index=nullptr;
    unsigned index_bytes=0,index_offset=0,topology=0;
    Bound vertex[8];
    /* New ranges are only taken from world passes - the G-buffer (several colour targets) or a
     * depth-only pass (z-prepass, shadow maps).  Interface and post-processing draws use one
     * colour target; simplifying their meshes turns circles into polygons. */
    bool world=false;
    int immediate=-1;                            /* -1 not asked yet, 0 deferred, 1 immediate */
    void reset() { int kind=immediate; *this=ContextState(); immediate=kind; }
};

std::shared_mutex lock;                          /* registries and atoms; never held across a DXVK call */
std::unordered_map<IUnknown*,std::shared_ptr<Copy>> vertex_copies;
std::unordered_map<IUnknown*,IndexBuffer> index_buffers;
std::unordered_map<IUnknown*,Layout> layouts;
size_t copy_bytes=0;
uint64_t next_ticket=1;
/* STAGING buffers the game maps for WRITE and copies into pools (BufferCreation, mapped). */
struct Staging { std::atomic<const uint8_t*> data{nullptr}; size_t size=0; };
std::unordered_map<IUnknown*,std::unique_ptr<Staging>> staging;   /* under `lock` */
std::atomic<unsigned> staging_count{0};
/* Context states are never erased: a thread's cache below may point at one. */
std::mutex states_lock;
std::unordered_map<IUnknown*,std::unique_ptr<ContextState>> states;
thread_local IUnknown* cached_context=nullptr;
thread_local ContextState* cached_state=nullptr;
std::atomic<IUnknown*> immediate_context{nullptr};
/* Worker. */
std::mutex queue_lock;
std::condition_variable queue_signal;
std::deque<Job> jobs;
std::deque<Result> results;
std::atomic<unsigned> results_ready{0};
std::atomic<unsigned> tracked_index_buffers{0};  /* index_buffers.size(), read without the lock */
bool worker_started=false;
/* Counters for the log line. */
std::atomic<uint64_t> stat_jobs{0},stat_ready{0},stat_skipped{0},stat_restored{0},stat_before{0},stat_after{0},stat_micros{0};
std::atomic<uint64_t> frame_before{0},frame_after{0};
std::atomic<uint64_t> stat_writes{0},stat_unknown_writes{0};   /* game writes into tracked buffers */
uint64_t stat_frame=0;
enum Reject : unsigned { RejectUntracked, RejectNotWorld, RejectTopology, RejectLayout, RejectFormat, RejectSkinned,
                         RejectVertices, RejectCount };
std::atomic<uint64_t> stat_reject[RejectCount];

/* 0 auto (= full until a device profile exists), 1 full meshes, 2 high (25 px), 3 medium (100),
 * 4 low (250), 5 lowest (500). */
int option_level() {
    static const int level=[]{
        char value[PROP_VALUE_MAX]={0};
        const char* text=__system_property_get("debug.prey.geometry",value)>0&&value[0]?value:getenv("PORT_OPTION_MODEL_DETAIL");
        if(!text||!*text)return 1;
        static const char* const names[]={"auto","full","high","medium","low","lowest"};
        for(int i=0;i<6;++i)if(!strcasecmp(text,names[i]))return i;
        char* end=nullptr;long n=strtol(text,&end,10);
        return end!=text&&n>=0&&n<=5?int(n):1;
    }();
    return level;
}
std::atomic<int> detail_choice{-1};
std::atomic<int> draw_on{-1};
float applied_pixels=0;
bool detail_primed=false;

float property_pixels() {
    static const float value=[]{
        char text[PROP_VALUE_MAX]={0};
        return __system_property_get("debug.fp.geometry",text)>0?strtof(text,nullptr):-1.0f;
    }();
    return value;
}
float error_pixels() {
    float forced=property_pixels();
    if(forced>=0.0f)return forced;
    int level=detail_choice.load(std::memory_order_relaxed);
    if(level<0){level=option_level();detail_choice.store(level,std::memory_order_relaxed);}
    static const float table[]={0.0f,0.0f,25.0f,100.0f,250.0f,500.0f};
    return level>=0&&level<=5?table[level]:0.0f;
}
bool enabled() { return error_pixels()>0; }
bool draws_active() {
    int on=draw_on.load(std::memory_order_relaxed);
    if(on<0){on=error_pixels()>0?1:0;draw_on.store(on,std::memory_order_relaxed);}
    return on>0;
}
float error_bound() {
    unsigned height=unsigned(display_extent.load(std::memory_order_relaxed)&0xffffffffu);
    if(!height)height=720;
    float bound=error_pixels()/float(height);
    return bound<0.01f?0.01f:bound>1.0f?1.0f:bound;
}

/* ---- census (debug.prey.geomcensus=1) ---- */
int census_enabled() {
    static const int on=[]{char value[PROP_VALUE_MAX]={0};
        return __system_property_get("debug.prey.geomcensus",value)>0&&value[0]=='1'?1:0;}();
    return on;
}
std::mutex census_lock;
std::map<std::array<unsigned,5>,std::array<uint64_t,3>> census_rows;  /* bind,usage,cpu,misc,data -> count,bytes,largest */
std::atomic<uint64_t> census_ops[4][3];          /* update, copy, copy region, map x index, vertex, other buffer */
std::atomic<uint64_t> census_draws[2][2];        /* deferred, immediate x small, large DrawIndexed* */
void census_buffer(const D3D11_BUFFER_DESC* d,bool data) {
    if(!census_enabled()||!d||!(d->BindFlags&(D3D11_BIND_INDEX_BUFFER|D3D11_BIND_VERTEX_BUFFER)))return;
    std::lock_guard guard(census_lock);
    auto& row=census_rows[{d->BindFlags,unsigned(d->Usage),d->CPUAccessFlags,d->MiscFlags,data?1u:0u}];
    ++row[0];row[1]+=d->ByteWidth;if(d->ByteWidth>row[2])row[2]=d->ByteWidth;
}
unsigned census_class(uint64_t guest) {
    Native<ID3D11Buffer> buffer(guest);
    D3D11_BUFFER_DESC d={};buffer->GetDesc(&d);
    return (d.BindFlags&D3D11_BIND_INDEX_BUFFER)?0u:(d.BindFlags&D3D11_BIND_VERTEX_BUFFER)?1u:2u;
}
void census_log() {
    std::vector<std::pair<std::array<unsigned,5>,std::array<uint64_t,3>>> rows;
    { std::lock_guard guard(census_lock);rows.assign(census_rows.begin(),census_rows.end()); }
    std::sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.second[1]>b.second[1];});
    auto op=[](unsigned k,unsigned c){return (unsigned long long)census_ops[k][c].load(std::memory_order_relaxed);};
    fprintf(stderr,"PREY_GEOM_CENSUS frame=%llu kinds=%zu draws_deferred=%llu/%llu draws_immediate=%llu/%llu "
        "update=%llu/%llu/%llu copy=%llu/%llu/%llu region=%llu/%llu/%llu map=%llu/%llu/%llu\n",
        (unsigned long long)stat_frame,rows.size(),
        (unsigned long long)census_draws[0][0].load(),(unsigned long long)census_draws[0][1].load(),
        (unsigned long long)census_draws[1][0].load(),(unsigned long long)census_draws[1][1].load(),
        op(0,0),op(0,1),op(0,2),op(1,0),op(1,1),op(1,2),op(2,0),op(2,1),op(2,2),op(3,0),op(3,1),op(3,2));
    for(size_t i=0;i<rows.size()&&i<16;++i)
        fprintf(stderr,"PREY_GEOM_BUFFER bind=0x%x usage=%u cpu=0x%x misc=0x%x data=%u count=%llu mb=%.1f largest_kb=%llu\n",
            rows[i].first[0],rows[i].first[1],rows[i].first[2],rows[i].first[3],rows[i].first[4],
            (unsigned long long)rows[i].second[0],double(rows[i].second[1])/1048576.0,(unsigned long long)(rows[i].second[2]>>10));
    std::map<std::pair<unsigned,unsigned>,unsigned> formats;   /* position format, skinned -> layouts */
    {
        std::shared_lock guard(lock);
        for(auto& entry:layouts)++formats[{entry.second.position.present?unsigned(entry.second.position.format):0u,entry.second.skinned?1u:0u}];
    }
    for(auto& entry:formats)
        fprintf(stderr,"PREY_GEOM_LAYOUT position_format=%u skinned=%u layouts=%u\n",entry.first.first,entry.first.second,entry.second);
}

/* ---- vertex attribute decoding (only what the simplifier needs) ---- */
float half_float(uint16_t h) {
    uint32_t sign=uint32_t(h>>15)<<31,exponent=(h>>10)&31,mantissa=h&1023u,bits;
    if(!exponent) {
        if(!mantissa)bits=sign;
        else { int shift=0; while(!(mantissa&1024u)){mantissa<<=1;++shift;} bits=sign|uint32_t(113-shift)<<23|(mantissa&1023u)<<13; }
    } else if(exponent==31)bits=sign|0x7f800000u|mantissa<<13;
    else bits=sign|(exponent+112)<<23|mantissa<<13;
    float value;memcpy(&value,&bits,4);return value;
}
unsigned format_bytes(DXGI_FORMAT format) {
    switch(format) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: return 16;
    case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT: return 12;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_UINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT: return 8;
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT: return 4;
    case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_SINT:
    case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R16_SINT: return 2;
    case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_SINT: return 1;
    default: return 0;
    }
}
/* Position formats the simplifier takes: floats (P3F) and CryEngine's half floats (P3S). */
bool position_format(DXGI_FORMAT format) {
    return format==DXGI_FORMAT_R32G32B32_FLOAT||format==DXGI_FORMAT_R32G32B32A32_FLOAT||format==DXGI_FORMAT_R16G16B16A16_FLOAT;
}
bool decode_position(const uint8_t* p,DXGI_FORMAT format,float out[3]) {
    switch(format) {
    case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32A32_FLOAT: memcpy(out,p,12); break;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: { uint16_t v[3];memcpy(v,p,6);for(int i=0;i<3;++i)out[i]=half_float(v[i]); break; }
    default: return false;
    }
    return std::isfinite(out[0])&&std::isfinite(out[1])&&std::isfinite(out[2]);
}
/* Three components of a direction; false when the format is not one of the known ones. */
bool decode_normal(const uint8_t* p,DXGI_FORMAT format,float out[3]) {
    switch(format) {
    case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32A32_FLOAT: memcpy(out,p,12); break;
    case DXGI_FORMAT_R16G16B16A16_SNORM: { int16_t v[3];memcpy(v,p,6);for(int i=0;i<3;++i)out[i]=float(v[i])/32767.0f; break; }
    case DXGI_FORMAT_R16G16B16A16_FLOAT: { uint16_t v[3];memcpy(v,p,6);for(int i=0;i<3;++i)out[i]=half_float(v[i]); break; }
    case DXGI_FORMAT_R8G8B8A8_SNORM: for(int i=0;i<3;++i)out[i]=float(int8_t(p[i]))/127.0f; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM: for(int i=0;i<3;++i)out[i]=float(p[i])/127.5f-1.0f; break;
    case DXGI_FORMAT_R10G10B10A2_UNORM: { uint32_t v;memcpy(&v,p,4);for(int i=0;i<3;++i)out[i]=float((v>>(10*i))&1023u)/511.5f-1.0f; break; }
    default: return false;
    }
    float length=sqrtf(out[0]*out[0]+out[1]*out[1]+out[2]*out[2]);
    if(!(length>1e-6f)||!std::isfinite(length))return false;
    for(int i=0;i<3;++i)out[i]/=length;
    return true;
}
bool decode_uv(const uint8_t* p,DXGI_FORMAT format,float out[2]) {
    switch(format) {
    case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32A32_FLOAT: memcpy(out,p,8); break;
    case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16B16A16_FLOAT: { uint16_t v[2];memcpy(v,p,4);out[0]=half_float(v[0]);out[1]=half_float(v[1]); break; }
    case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16B16A16_SNORM: { int16_t v[2];memcpy(v,p,4);out[0]=float(v[0])/32767.0f;out[1]=float(v[1])/32767.0f; break; }
    case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16B16A16_UNORM: { uint16_t v[2];memcpy(v,p,4);out[0]=float(v[0])/65535.0f;out[1]=float(v[1])/65535.0f; break; }
    default: return false;
    }
    return std::isfinite(out[0])&&std::isfinite(out[1]);
}

/* ---- worker ---- */
/* Simplified indices of the job's range (same vertex numbering); empty when the range must stay. */
std::vector<uint32_t> simplify(const Job& job) {
    const Layout& layout=job.layout;
    const std::vector<uint8_t>& bytes=job.vertices->bytes;
    uint32_t low=UINT32_MAX,high=0;
    for(uint32_t index:job.indices){low=index<low?index:low;high=index>high?index:high;}
    int64_t base=int64_t(job.source.offset)+int64_t(job.source.base)*int64_t(job.source.stride);
    int64_t first_byte=base+int64_t(low)*job.source.stride,last_byte=base+int64_t(high)*job.source.stride+job.source.stride;
    if(first_byte<0||last_byte>int64_t(bytes.size())||high-low>=(1u<<22))return {};
    size_t vertices=size_t(high-low)+1;
    std::vector<float> positions(vertices*3),attributes(vertices*5,0.0f);
    bool normals=layout.normal.present&&layout.normal.slot==layout.position.slot;
    bool uvs=layout.uv.present&&layout.uv.slot==layout.position.slot;
    for(size_t v=0;v<vertices;++v) {
        const uint8_t* vertex=bytes.data()+first_byte+int64_t(v)*job.source.stride;
        if(!decode_position(vertex+layout.position.offset,layout.position.format,&positions[v*3]))return {};
        float* a=&attributes[v*5];
        if(normals&&!decode_normal(vertex+layout.normal.offset,layout.normal.format,a))normals=false;
        if(uvs&&!decode_uv(vertex+layout.uv.offset,layout.uv.format,a+3))uvs=false;
    }
    if(!normals)for(size_t v=0;v<vertices;++v){attributes[v*5]=attributes[v*5+1]=attributes[v*5+2]=0;}
    if(!uvs)for(size_t v=0;v<vertices;++v){attributes[v*5+3]=attributes[v*5+4]=0;}
    std::vector<uint32_t> local(job.indices.size()),result(job.indices.size());
    for(size_t i=0;i<local.size();++i)local[i]=job.indices[i]-low;
    /* Shading and texture seams cost error; the weights are relative to the size of the mesh. */
    const float weights[5]={0.25f,0.25f,0.25f,0.5f,0.5f};
    float reached=0;
    size_t kept=meshopt_simplifyWithAttributes(result.data(),local.data(),local.size(),positions.data(),vertices,12,
        attributes.data(),20,weights,5,nullptr,0,job.error,
        meshopt_SimplifyErrorAbsolute|meshopt_SimplifyPrune|meshopt_SimplifyPermissive|meshopt_SimplifySparse,&reached);
    result.resize(kept);
    /* Fewer triangles in the original order lose most of the post-transform cache reuse. */
    if(kept)meshopt_optimizeVertexCache(result.data(),result.data(),kept,vertices);
    for(uint32_t& index:result)index+=low;
    return result;
}
void worker_main() {
    pthread_setname_np(pthread_self(),"prey-geometry");
    setpriority(PRIO_PROCESS,gettid(),10);       /* never competes with the game's own threads */
    for(;;) {
        Job job;
        { std::unique_lock guard(queue_lock);queue_signal.wait(guard,[]{return !jobs.empty();});job=std::move(jobs.front());jobs.pop_front(); }
        struct timespec begin,end;clock_gettime(CLOCK_MONOTONIC,&begin);
        Result result;result.ticket=job.ticket;result.buffer=job.buffer;result.first=job.first;result.indices=simplify(job);
        clock_gettime(CLOCK_MONOTONIC,&end);
        stat_micros.fetch_add(uint64_t((end.tv_sec-begin.tv_sec)*1000000LL+(end.tv_nsec-begin.tv_nsec)/1000),std::memory_order_relaxed);
        { std::lock_guard guard(queue_lock);results.push_back(std::move(result)); }
        results_ready.fetch_add(1,std::memory_order_release);
    }
}
void submit(Job&& job) {
    std::lock_guard guard(queue_lock);
    if(!worker_started){worker_started=true;std::thread(worker_main).detach();}
    jobs.push_back(std::move(job));queue_signal.notify_one();
}

/* ---- registries ---- */
void forget(IUnknown* identity) {
    {
        std::unique_lock guard(lock);
        auto vertex=vertex_copies.find(identity);
        if(vertex!=vertex_copies.end()){copy_bytes-=vertex->second->bytes.size();vertex_copies.erase(vertex);}
        auto index=index_buffers.find(identity);
        if(index!=index_buffers.end()) {
            if(index->second.copy)copy_bytes-=index->second.copy->bytes.size();
            index_buffers.erase(index);tracked_index_buffers.store(unsigned(index_buffers.size()),std::memory_order_relaxed);
        }
        layouts.erase(identity);
        if(staging.erase(identity))staging_count.store(unsigned(staging.size()),std::memory_order_relaxed);
    }
    /* A destroyed context: a new one may get its address, so its state starts over (kind included). */
    std::lock_guard guard(states_lock);
    auto state=states.find(identity);
    if(state!=states.end()){*state->second=ContextState();
        IUnknown* expected=identity;immediate_context.compare_exchange_strong(expected,nullptr);}
}
/* CreateBuffer: a static index buffer is created updatable, so its ranges can be rewritten later. */
/* CryEngine's buffer pools (c1-133 census): static meshes live in DEFAULT vertex/index buffers of
 * 4 MB created WITHOUT data, filled by CopySubresourceRegion from STAGING buffers the game mapped
 * for WRITE.  A pool gets a zeroed copy here, the staging buffers are remembered, and every write
 * into a tracked buffer updates the copy and gives up the atoms it overlaps (buffer_write). */
struct BufferCreation {
    enum Capture { None, WithData, Pool, StagingBuffer };
    D3D11_BUFFER_DESC* desc=nullptr; D3D11_USAGE usage=D3D11_USAGE_DEFAULT; Capture capture=None;
    BufferCreation(const D3D11_BUFFER_DESC* description,const D3D11_SUBRESOURCE_DATA* data) {
        bool with_data=data&&data->pSysMem;
        census_buffer(description,with_data);
        if(!enabled()||!description)return;
        /* Copy sources: STAGING buffers and the DYNAMIC vertex/index rings (c1-134: no STAGING buffer
         * at all, every pool upload came from elsewhere). */
        if(description->Usage==D3D11_USAGE_STAGING||description->Usage==D3D11_USAGE_DYNAMIC) {
            UINT b=description->BindFlags;
            bool source=(description->CPUAccessFlags&D3D11_CPU_ACCESS_WRITE)&&description->ByteWidth<=MAX_COPY_BYTES
                &&(description->Usage==D3D11_USAGE_STAGING?!b:(b&(D3D11_BIND_VERTEX_BUFFER|D3D11_BIND_INDEX_BUFFER))!=0);
            if(source)capture=StagingBuffer;
            return;
        }
        constexpr UINT other=D3D11_BIND_STREAM_OUTPUT|D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_RENDER_TARGET|D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_CONSTANT_BUFFER;
        UINT bind=description->BindFlags;
        bool index=(bind&D3D11_BIND_INDEX_BUFFER)&&!(bind&(D3D11_BIND_VERTEX_BUFFER|other));
        bool vertex=(bind&D3D11_BIND_VERTEX_BUFFER)&&!(bind&(D3D11_BIND_INDEX_BUFFER|other));
        if((!index&&!vertex)||description->Usage==D3D11_USAGE_DYNAMIC||description->CPUAccessFlags
           ||(description->MiscFlags&~UINT(D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS))
           ||description->ByteWidth<MIN_INDICES*2||description->ByteWidth>MAX_COPY_BYTES)return;
        if(with_data)capture=WithData;
        else if(description->Usage==D3D11_USAGE_DEFAULT)capture=Pool;
        else return;
        if(index&&description->Usage==D3D11_USAGE_IMMUTABLE) {
            desc=const_cast<D3D11_BUFFER_DESC*>(description);usage=desc->Usage;desc->Usage=D3D11_USAGE_DEFAULT;
        }
    }
    void created(CPU* c,const D3D11_BUFFER_DESC* description,const D3D11_SUBRESOURCE_DATA* data) {
        if(desc){desc->Usage=usage;desc=nullptr;}
        if(capture==None||FAILED(HRESULT(c->rax))||!arg(c,3))return;
        uint64_t guest=read64(arg(c,3));
        if(!guest)return;
        IUnknown* identity=proxy(guest).identity;
        if(capture==StagingBuffer) {
            std::unique_lock guard(lock);
            auto& entry=staging[identity];
            entry=std::make_unique<Staging>();entry->size=description->ByteWidth;
            staging_count.store(unsigned(staging.size()),std::memory_order_relaxed);
            return;
        }
        const uint8_t* bytes=capture==WithData?static_cast<const uint8_t*>(win64_pointer(reinterpret_cast<uintptr_t>(data->pSysMem),description->ByteWidth,0)):nullptr;
        if(capture==Pool&&census_enabled()) {
            static std::atomic<unsigned> notices{0};
            if(notices.fetch_add(1,std::memory_order_relaxed)<48)
                fprintf(stderr,"PREY_GEOM_POOL bind=0x%x kb=%u\n",description->BindFlags,description->ByteWidth>>10);
        }
        std::unique_lock guard(lock);
        if(copy_bytes+description->ByteWidth>COPY_BUDGET) {
            static unsigned notices=0;
            if(notices++<4)fprintf(stderr,"PREY_GEOMETRY_BUDGET full copies_mb=%zu buffer_kb=%u\n",copy_bytes>>20,description->ByteWidth>>10);
            return;
        }
        auto copy=std::make_shared<Copy>();
        if(bytes)copy->bytes.assign(bytes,bytes+description->ByteWidth);
        else copy->bytes.assign(description->ByteWidth,0);
        copy_bytes+=description->ByteWidth;
        if(description->BindFlags&D3D11_BIND_INDEX_BUFFER) {
            IndexBuffer& buffer=index_buffers[identity];buffer=IndexBuffer();buffer.copy=std::move(copy);
            tracked_index_buffers.store(unsigned(index_buffers.size()),std::memory_order_relaxed);
        } else vertex_copies[identity]=std::move(copy);
    }
    ~BufferCreation() { if(desc)desc->Usage=usage; }
};
/* Map(WRITE) of a staging buffer (bridge map_resource): its contents are the game's next upload.
 * DXVK keeps host-visible memory mapped, so the pointer stays readable until the next Map. */
void mapped(IUnknown* identity,const void* data) {
    if(!staging_count.load(std::memory_order_relaxed))return;
    std::shared_lock guard(lock);
    auto found=staging.find(identity);
    if(found!=staging.end())found->second->data.store(static_cast<const uint8_t*>(data),std::memory_order_release);
}
void layout_created(CPU* c,const D3D11_INPUT_ELEMENT_DESC* descs,size_t count) {
    if((!enabled()&&!census_enabled())||FAILED(HRESULT(c->rax))||!arg(c,5))return;
    uint64_t guest=read64(arg(c,5));
    if(!guest)return;
    Layout layout;unsigned next[16]={0};bool known[16];for(bool& k:known)k=true;
    for(size_t i=0;i<count;++i) {
        const D3D11_INPUT_ELEMENT_DESC& d=descs[i];
        if(d.InputSlot>=16)continue;
        unsigned size=format_bytes(d.Format);
        unsigned offset=d.AlignedByteOffset==D3D11_APPEND_ALIGNED_ELEMENT?(next[d.InputSlot]+3u)&~3u:d.AlignedByteOffset;
        bool located=d.AlignedByteOffset!=D3D11_APPEND_ALIGNED_ELEMENT||known[d.InputSlot];
        if(size)next[d.InputSlot]=offset+size;else known[d.InputSlot]=false;
        if(!d.SemanticName)continue;
        const char* name=win64_string_a(reinterpret_cast<uintptr_t>(d.SemanticName));
        /* Skinned vertices follow bones: merging two of them tears the mesh when it moves. */
        if(!strcasecmp(name,"BLENDINDICES")||!strcasecmp(name,"BLENDWEIGHT")){layout.skinned=true;continue;}
        if(!located||d.InputSlotClass!=D3D11_INPUT_PER_VERTEX_DATA||d.SemanticIndex)continue;
        Element element;element.present=true;element.slot=d.InputSlot;element.offset=offset;element.format=d.Format;
        if(!strcasecmp(name,"POSITION"))layout.position=element;
        else if(!strcasecmp(name,"NORMAL"))layout.normal=element;
        else if(!strcasecmp(name,"TEXCOORD"))layout.uv=element;
    }
    std::unique_lock guard(lock);
    layouts[proxy(guest).identity]=layout;
}

/* ---- context state ---- */
IUnknown* identity_or_null(uint64_t guest) { return guest?proxy(guest).identity:nullptr; }
ContextState& state_of(uint64_t guest,IUnknown* context) {
    ContextState* state=context==cached_context?cached_state:nullptr;
    if(!state) {
        std::lock_guard guard(states_lock);
        std::unique_ptr<ContextState>& slot=states[context];
        if(!slot)slot=std::make_unique<ContextState>();
        state=slot.get();
        cached_context=context;cached_state=state;
    }
    if(state->immediate<0) {
        Native<ID3D11DeviceContext> native(guest);
        state->immediate=native->GetType()==D3D11_DEVICE_CONTEXT_IMMEDIATE?1:0;
        if(state->immediate)immediate_context.store(context,std::memory_order_release);
    }
    return *state;
}
struct Slots { unsigned layout,vertex,index,topology,draw,draw_instanced,draw_indirect,clear_state,update,copy,copy_region,
               targets,targets_uav,finish,execute,map,update1,copy_region1; };
unsigned context1_slot(const char* name) {
    unsigned k=unsigned(Kind::ID3D11DeviceContext1);
    for(unsigned i=0;i<slot_counts[k];++i)if(!strcmp(slot_names[k][i],name))return i;
    trap("unknown ID3D11DeviceContext1 method name");
}
const Slots& slots() {
    static const Slots s={context_slot("IASetInputLayout"),context_slot("IASetVertexBuffers"),context_slot("IASetIndexBuffer"),
        context_slot("IASetPrimitiveTopology"),context_slot("DrawIndexed"),context_slot("DrawIndexedInstanced"),
        context_slot("DrawIndexedInstancedIndirect"),context_slot("ClearState"),
        context_slot("UpdateSubresource"),context_slot("CopyResource"),context_slot("CopySubresourceRegion"),
        context_slot("OMSetRenderTargets"),context_slot("OMSetRenderTargetsAndUnorderedAccessViews"),
        context_slot("FinishCommandList"),context_slot("ExecuteCommandList"),context_slot("Map"),
        context1_slot("UpdateSubresource1"),context1_slot("CopySubresourceRegion1")};
    return s;
}
void write_range(ID3D11DeviceContext* context,IUnknown* buffer,uint32_t first_byte,const std::vector<uint8_t>& bytes) {
    ID3D11Buffer* native=nullptr;
    if(FAILED(buffer->QueryInterface(__uuidof(ID3D11Buffer),reinterpret_cast<void**>(&native)))||!native)return;
    D3D11_BOX box={first_byte,0,0,first_byte+UINT(bytes.size()),1,1};
    context->UpdateSubresource(native,0,&box,bytes.data(),0,0);
    native->Release();
}
/* Results of the worker, written on the immediate context only: a few ranges per call. */
void apply_results(ID3D11DeviceContext* context,unsigned budget) {
    for(;budget&&results_ready.load(std::memory_order_acquire);--budget) {
        Result result;
        { std::lock_guard guard(queue_lock);if(results.empty())break;result=std::move(results.front());results.pop_front(); }
        results_ready.fetch_sub(1,std::memory_order_release);
        std::vector<uint8_t> bytes;uint32_t first_byte=0;
        {
            std::unique_lock guard(lock);
            auto found=index_buffers.find(result.buffer);
            if(found==index_buffers.end())continue;
            auto atom=found->second.atoms.find(result.first);
            if(atom==found->second.atoms.end()||atom->second.ticket!=result.ticket||atom->second.state!=Atom::Pending)continue;
            Atom& a=atom->second;
            /* Not worth a rewrite unless a tenth of the range goes away. */
            if(result.indices.empty()||result.indices.size()%3||result.indices.size()*10>size_t(a.count)*9){a.state=Atom::Skip;stat_skipped.fetch_add(1,std::memory_order_relaxed);continue;}
            unsigned width=a.original.size()/a.count;
            bytes=a.original;
            uint32_t filler=0;memcpy(&filler,a.original.data(),width);
            for(uint32_t i=0;i<a.count;++i) {
                uint32_t index=i<result.indices.size()?result.indices[i]:filler;
                memcpy(bytes.data()+size_t(i)*width,&index,width);
            }
            first_byte=a.first*width;
            memcpy(found->second.copy->bytes.data()+first_byte,bytes.data(),bytes.size());
            a.reduced=uint32_t(result.indices.size());a.state=Atom::Ready;
            stat_ready.fetch_add(1,std::memory_order_relaxed);stat_before.fetch_add(a.count,std::memory_order_relaxed);stat_after.fetch_add(a.reduced,std::memory_order_relaxed);
        }
        write_range(context,result.buffer,first_byte,bytes);
    }
}
/* The source of a draw: the vertex stream the layout's position comes from.  Under the lock. */
const Layout* source_of(const ContextState& s,int base,Source& source) {
    auto known=layouts.find(s.layout);
    if(known==layouts.end()||!known->second.position.present||known->second.position.slot>=8)return nullptr;
    const Bound& bound=s.vertex[known->second.position.slot];
    source.buffer=bound.buffer;source.offset=bound.offset;source.stride=bound.stride;source.base=base;source.layout=s.layout;
    return &known->second;
}
/* The index count a draw of [first, first+count) of the bound index buffer asks DXVK for. */
uint32_t draw(ID3D11DeviceContext* context,ContextState& s,uint32_t count,uint32_t start,int base) {
    if(s.immediate==1&&results_ready.load(std::memory_order_acquire))apply_results(context,6);
    if(!s.index||!tracked_index_buffers.load(std::memory_order_relaxed)||!s.index_bytes||s.index_offset%s.index_bytes||!count)return count;
    uint32_t first=start+s.index_offset/s.index_bytes;
    /* Known ranges: shared lock, the common case of every frame. */
    {
        std::shared_lock guard(lock);
        auto found=index_buffers.find(s.index);
        if(found==index_buffers.end()){stat_reject[RejectUntracked].fetch_add(1,std::memory_order_relaxed);return count;}
        const IndexBuffer& buffer=found->second;
        if(buffer.atoms.empty()&&(count<MIN_INDICES||buffer.frozen))return count;
        Source source;source_of(s,base,source);
        auto exact=buffer.atoms.find(first);
        if(exact!=buffer.atoms.end()&&exact->second.count==count) {
            const Atom& atom=exact->second;
            if(atom.state==Atom::Skip)return count;
            if(atom.source==source&&s.topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
                if(atom.state==Atom::Ready){frame_before.fetch_add(count,std::memory_order_relaxed);frame_after.fetch_add(atom.reduced,std::memory_order_relaxed);return atom.reduced;}
                return count;
            }
        }
    }
    std::vector<std::pair<uint32_t,std::vector<uint8_t>>> restore;
    uint32_t answer=count;
    IUnknown* target=nullptr;
    Job job;bool submit_job=false;
    {
        std::unique_lock guard(lock);
        auto found=index_buffers.find(s.index);
        if(found==index_buffers.end())return count;
        IndexBuffer& buffer=found->second;
        if(buffer.atoms.empty()&&(count<MIN_INDICES||buffer.frozen))return count;
        target=s.index;
        Source source;
        const Layout* layout=source_of(s,base,source);
        auto exact=buffer.atoms.find(first);
        if(exact!=buffer.atoms.end()&&exact->second.count==count) {
            Atom& atom=exact->second;
            if(atom.state==Atom::Skip)return count;
            if(atom.source==source&&s.topology==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
                if(atom.state==Atom::Ready){frame_before.fetch_add(count,std::memory_order_relaxed);frame_after.fetch_add(atom.reduced,std::memory_order_relaxed);return atom.reduced;}
                return count;
            }
            /* The same indices with other vertices or another topology: the rewrite is not valid for them. */
            if(atom.state==Atom::Ready){restore.emplace_back(atom.first*uint32_t(atom.original.size()/atom.count),atom.original);
                memcpy(buffer.copy->bytes.data()+restore.back().first,atom.original.data(),atom.original.size());stat_restored.fetch_add(1,std::memory_order_relaxed);}
            atom.state=Atom::Skip;atom.ticket=0;atom.original.clear();
        } else {
            /* Atoms that this range touches without being one of them. */
            bool contains_only=true,touches=false;
            auto it=buffer.atoms.lower_bound(first);
            if(it!=buffer.atoms.begin()){auto before=std::prev(it);if(before->second.first+before->second.count>first)it=before;}
            std::vector<uint32_t> cut;
            for(;it!=buffer.atoms.end()&&it->second.first<first+count;++it) {
                const Atom& atom=it->second;touches=true;
                if(atom.first<first||atom.first+atom.count>first+count){contains_only=false;cut.push_back(atom.first);}
            }
            for(uint32_t key:cut) {
                Atom& atom=buffer.atoms[key];
                if(atom.state==Atom::Ready){restore.emplace_back(atom.first*uint32_t(atom.original.size()/atom.count),atom.original);
                    memcpy(buffer.copy->bytes.data()+restore.back().first,atom.original.data(),atom.original.size());stat_restored.fetch_add(1,std::memory_order_relaxed);}
                buffer.atoms.erase(key);
            }
            if(touches&&contains_only)return count;      /* a range around whole atoms: its indices are valid as they are */
            bool contains=false;
            if(touches) {
                /* After giving up the atoms it cut, the range may still contain others. */
                auto again=buffer.atoms.lower_bound(first);
                contains=again!=buffer.atoms.end()&&again->second.first<first+count;
            }
            /* Small ranges are only checked against the atoms; they never become one. */
            if(!contains&&count>=MIN_INDICES&&!buffer.frozen) {
                Atom atom;atom.first=first;atom.count=count;atom.source=source;atom.width=uint8_t(s.index_bytes);
                uint64_t end_byte=(uint64_t(first)+count)*s.index_bytes;
                Reject why=RejectCount;
                if(!s.world)why=RejectNotWorld;
                else if(count%3||s.topology!=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST)why=RejectTopology;
                else if(!layout||!source.buffer||!source.stride||!buffer.copy||end_byte>buffer.copy->bytes.size())why=RejectLayout;
                else if(layout->skinned)why=RejectSkinned;
                else if(!position_format(layout->position.format)||layout->position.offset+format_bytes(layout->position.format)>source.stride)why=RejectFormat;
                auto vertices=why==RejectCount?vertex_copies.find(source.buffer):vertex_copies.end();
                if(why==RejectCount&&vertices==vertex_copies.end())why=RejectVertices;
                if(why==RejectCount) {
                    const uint8_t* data=buffer.copy->bytes.data()+size_t(first)*s.index_bytes;
                    atom.original.assign(data,data+size_t(count)*s.index_bytes);
                    atom.state=Atom::Pending;atom.ticket=next_ticket++;
                    job.ticket=atom.ticket;job.buffer=s.index;job.first=first;job.count=count;job.vertices=vertices->second;
                    job.source=source;job.layout=*layout;job.error=error_bound();
                    job.indices.resize(count);
                    uint32_t low=UINT32_MAX,high=0;
                    for(uint32_t i=0;i<count;++i){uint32_t index=0;memcpy(&index,data+size_t(i)*s.index_bytes,s.index_bytes);job.indices[i]=index;
                        low=index<low?index:low;high=index>high?index:high;}
                    int64_t base_byte=int64_t(source.offset)+int64_t(source.base)*int64_t(source.stride);
                    atom.vertex_begin=uint64_t(std::max<int64_t>(0,base_byte+int64_t(low)*source.stride));
                    atom.vertex_end=uint64_t(std::max<int64_t>(0,base_byte+(int64_t(high)+1)*source.stride));
                    submit_job=true;stat_jobs.fetch_add(1,std::memory_order_relaxed);
                } else stat_reject[why].fetch_add(1,std::memory_order_relaxed);
                buffer.atoms[first]=std::move(atom);
            }
        }
    }
    for(auto& range:restore)write_range(context,target,range.first,range.second);
    if(submit_job)submit(std::move(job));
    return answer;
}
/* A draw that takes its range from a GPU buffer: every rewritten range of the bound index buffer
 * goes back to the original indices and the buffer is left alone from now on. */
void draw_unknown_range(ID3D11DeviceContext* context,const ContextState& s) {
    std::vector<std::pair<uint32_t,std::vector<uint8_t>>> restore;
    IUnknown* target=nullptr;
    {
        std::unique_lock guard(lock);
        auto found=index_buffers.find(s.index);
        if(found==index_buffers.end()||found->second.frozen)return;
        IndexBuffer& buffer=found->second;target=s.index;buffer.frozen=true;
        for(auto& entry:buffer.atoms) {
            Atom& atom=entry.second;
            if(atom.state!=Atom::Ready)continue;
            restore.emplace_back(atom.first*uint32_t(atom.original.size()/atom.count),atom.original);
            memcpy(buffer.copy->bytes.data()+restore.back().first,atom.original.data(),atom.original.size());
            stat_restored.fetch_add(1,std::memory_order_relaxed);
        }
        buffer.atoms.clear();
    }
    for(auto& range:restore)write_range(context,target,range.first,range.second);
}
/* Put every remembered range back on `want` pixels.  False when a GPU write is required and the
 * immediate context is not known yet: the caller retries on the next present. */
bool retarget(ID3D11DeviceContext* context, float want) {
    struct Restore { IUnknown* buffer; uint32_t first; std::vector<uint8_t> bytes; };
    std::vector<Restore> restores;
    std::vector<Job> queued;
    float bound=0;
    if(want>0){
        unsigned height=unsigned(display_extent.load(std::memory_order_relaxed)&0xffffffffu);
        if(!height)height=720;
        bound=want/float(height);
        if(bound<0.01f)bound=0.01f; else if(bound>1.0f)bound=1.0f;
    }
    if(!context){
        std::shared_lock guard(lock);
        for(auto& entry:index_buffers)
            for(auto& atom_entry:entry.second.atoms){
                const Atom& atom=atom_entry.second;
                if(atom.state==Atom::Ready&&atom.reduced&&atom.reduced<atom.count&&!atom.original.empty())return false;
            }
    }
    {
        std::lock_guard guard(queue_lock);
        jobs.clear();
    }
    {
        std::unique_lock guard(lock);
        for(auto& entry:index_buffers) {
            IndexBuffer& buffer=entry.second;
            for(auto& atom_entry:buffer.atoms) {
                Atom& atom=atom_entry.second;
                if(atom.original.empty()||!atom.count||atom.original.size()%atom.count)continue;
                unsigned width=unsigned(atom.original.size()/atom.count);
                bool simplified=atom.state==Atom::Ready&&atom.reduced&&atom.reduced<atom.count;
                if(simplified){
                    if(!context)return false;
                    uint32_t first_byte=atom.first*width;
                    if(buffer.copy&&size_t(first_byte)+atom.original.size()<=buffer.copy->bytes.size())
                        memcpy(buffer.copy->bytes.data()+first_byte,atom.original.data(),atom.original.size());
                    restores.push_back({entry.first,first_byte,atom.original});
                }
                atom.ticket=next_ticket++;
                if(!(want>0)){atom.state=Atom::Ready;atom.reduced=atom.count;continue;}
                const Layout* layout=nullptr;
                auto known=layouts.find(atom.source.layout);
                if(known!=layouts.end()&&known->second.position.present)layout=&known->second;
                auto vertices=vertex_copies.find(atom.source.buffer);
                if(!layout||vertices==vertex_copies.end()||width<2||width>4||atom.count%3){
                    atom.state=Atom::Ready;atom.reduced=atom.count;continue;
                }
                Job job;job.ticket=atom.ticket;job.buffer=entry.first;job.first=atom.first;job.count=atom.count;
                job.vertices=vertices->second;job.source=atom.source;job.layout=*layout;job.error=bound;
                job.indices.resize(atom.count);
                for(uint32_t i=0;i<atom.count;++i){uint32_t index=0;memcpy(&index,atom.original.data()+size_t(i)*width,width);job.indices[i]=index;}
                atom.state=Atom::Pending;
                queued.push_back(std::move(job));
            }
        }
    }
    for(auto& range:restores)write_range(context,range.buffer,range.first,range.bytes);
    for(auto& job:queued){stat_jobs.fetch_add(1,std::memory_order_relaxed);submit(std::move(job));}
    fprintf(stderr,"PREY_GEOMETRY_RETARGET pixels=%.1f restores=%zu jobs=%zu\n",double(want),restores.size(),queued.size());
    return true;
}
/* Present (render thread, the immediate context's thread): detail changes, pending results, log. */
void present() {
    ++stat_frame;
    if(census_enabled()&&stat_frame%1800==600)census_log();
    float want=error_pixels();
    if(!(want>0)&&(!detail_primed||!(applied_pixels>0))){detail_primed=true;applied_pixels=want;return;}   /* off, staying off */
    ID3D11DeviceContext* context=nullptr;
    if(IUnknown* immediate=immediate_context.load(std::memory_order_acquire))
        immediate->QueryInterface(__uuidof(ID3D11DeviceContext),reinterpret_cast<void**>(&context));
    if(!detail_primed){applied_pixels=want;detail_primed=true;draw_on.store(want>0?1:0,std::memory_order_relaxed);}
    else if(want!=applied_pixels){
        if(!retarget(context,want)){if(context)context->Release();return;}
        applied_pixels=want;draw_on.store(want>0?1:0,std::memory_order_relaxed);
    }
    if(context&&results_ready.load(std::memory_order_acquire))apply_results(context,32);
    if(context)context->Release();
    if(!(want>0))return;
    /* Indices of the draws counted since the last present (deferred contexts record ahead). */
    uint64_t before=frame_before.exchange(0,std::memory_order_relaxed),after=frame_after.exchange(0,std::memory_order_relaxed);
    if(stat_frame%600==300) {
        auto rejected=[](Reject r){return (unsigned long long)stat_reject[r].load(std::memory_order_relaxed);};
        size_t copies;{ std::shared_lock guard(lock);copies=copy_bytes>>20; }
        fprintf(stderr,"PREY_GEOMETRY frame=%llu error=%.3f jobs=%llu ready=%llu skipped=%llu restored=%llu indices_before=%llu indices_after=%llu "
            "frame_indices_before=%llu frame_indices_after=%llu worker_ms=%llu copies_mb=%zu "
            "reject_untracked=%llu reject_not_world=%llu reject_topology=%llu reject_layout=%llu reject_format=%llu reject_skinned=%llu reject_vertices=%llu "
            "writes=%llu unknown_writes=%llu staging=%u\n",
            (unsigned long long)stat_frame,double(error_bound()),(unsigned long long)stat_jobs.load(),(unsigned long long)stat_ready.load(),
            (unsigned long long)stat_skipped.load(),(unsigned long long)stat_restored.load(),(unsigned long long)stat_before.load(),
            (unsigned long long)stat_after.load(),(unsigned long long)before,(unsigned long long)after,
            (unsigned long long)(stat_micros.load()/1000),copies,
            rejected(RejectUntracked),rejected(RejectNotWorld),rejected(RejectTopology),rejected(RejectLayout),
            rejected(RejectFormat),rejected(RejectSkinned),rejected(RejectVertices),
            (unsigned long long)stat_writes.load(),(unsigned long long)stat_unknown_writes.load(),staging_count.load());
    }
}
/* The game writes [offset, offset+size) of a buffer this module keeps a copy of (data: the new
 * bytes, or null when they are not known).  Atoms whose indices or vertices the write touches get
 * their original indices back before the game's write goes through and are given up; the copy
 * follows the write.  A write of unknown bytes freezes an index buffer (whole) and drops a vertex
 * copy.  CryEngine fills its pools this way all the time (new meshes into freed pool slots), so the
 * rest of the buffer keeps working. */
void buffer_write(ID3D11DeviceContext* context,IUnknown* identity,uint64_t offset,uint64_t size,const uint8_t* data) {
    struct Range { IUnknown* buffer; uint32_t first_byte; std::vector<uint8_t> bytes; };
    std::vector<Range> restore;
    {
        {
            std::shared_lock guard(lock);
            if(!vertex_copies.count(identity)&&!index_buffers.count(identity))return;
        }
        std::unique_lock guard(lock);
        auto vertex=vertex_copies.find(identity);
        auto index=index_buffers.find(identity);
        bool is_vertex=vertex!=vertex_copies.end(),is_index=index!=index_buffers.end()&&index->second.copy;
        if(!is_vertex&&!is_index)return;
        std::vector<uint8_t>& bytes=is_vertex?vertex->second->bytes:index->second.copy->bytes;
        uint64_t total=bytes.size();
        if(offset>=total)return;
        if(size>total-offset)size=total-offset;
        uint64_t end=offset+size;
        bool whole=!data;                       /* unknown bytes: everything derived from the buffer goes */
        stat_writes.fetch_add(1,std::memory_order_relaxed);
        if(whole)stat_unknown_writes.fetch_add(1,std::memory_order_relaxed);
        auto give_up=[&](IUnknown* owner,IndexBuffer& buffer,const Atom& atom) {
            if(atom.state!=Atom::Ready||atom.original.empty()||!atom.count||!buffer.copy)return;
            uint32_t first_byte=atom.first*uint32_t(atom.original.size()/atom.count);
            if(size_t(first_byte)+atom.original.size()>buffer.copy->bytes.size())return;
            memcpy(buffer.copy->bytes.data()+first_byte,atom.original.data(),atom.original.size());
            restore.push_back({owner,first_byte,atom.original});
            stat_restored.fetch_add(1,std::memory_order_relaxed);
        };
        if(is_index) {
            IndexBuffer& buffer=index->second;
            for(auto it=buffer.atoms.begin();it!=buffer.atoms.end();) {
                const Atom& atom=it->second;
                uint64_t width=atom.width?atom.width:2,first=uint64_t(atom.first)*width,last=uint64_t(atom.first+atom.count)*width;
                if(!whole&&(last<=offset||first>=end)){++it;continue;}
                give_up(identity,buffer,atom);
                it=buffer.atoms.erase(it);
            }
            if(whole)buffer.frozen=true;
        } else {
            for(auto& entry:index_buffers) {
                IndexBuffer& buffer=entry.second;
                for(auto it=buffer.atoms.begin();it!=buffer.atoms.end();) {
                    const Atom& atom=it->second;
                    if(atom.source.buffer!=identity||(!whole&&(atom.vertex_end<=offset||atom.vertex_begin>=end))){++it;continue;}
                    give_up(entry.first,buffer,atom);
                    it=buffer.atoms.erase(it);
                }
            }
        }
        if(data) {
            /* The restores above wrote original index bytes into this copy: the game's bytes win. */
            memmove(bytes.data()+offset,data,size_t(size));
        } else if(is_vertex) {
            copy_bytes-=vertex->second->bytes.size();vertex_copies.erase(vertex);
        }
    }
    for(Range& range:restore)write_range(context,range.buffer,range.first_byte,range.bytes);
}
/* The bytes a copy reads from its source: a staging buffer the game mapped for WRITE, or another
 * buffer this module copies.  *size is clamped to the source; null when they are not known. */
const uint8_t* source_bytes(uint64_t source_guest,uint64_t offset,uint64_t* size) {
    if(!source_guest||proxy(source_guest).kind!=Kind::ID3D11Buffer)return nullptr;
    IUnknown* source=proxy(source_guest).identity;
    std::shared_lock guard(lock);
    auto staged=staging.find(source);
    if(staged!=staging.end()) {
        const uint8_t* data=staged->second->data.load(std::memory_order_acquire);
        if(!data||offset>=staged->second->size)return nullptr;
        if(*size>staged->second->size-offset)*size=staged->second->size-offset;
        return data+offset;
    }
    const std::vector<uint8_t>* bytes=nullptr;
    auto vertex=vertex_copies.find(source);
    if(vertex!=vertex_copies.end())bytes=&vertex->second->bytes;
    else { auto index=index_buffers.find(source); if(index!=index_buffers.end()&&index->second.copy&&!index->second.frozen)bytes=&index->second.copy->bytes; }
    if(!bytes||offset>=bytes->size())return nullptr;
    if(*size>bytes->size()-offset)*size=bytes->size()-offset;
    return bytes->data()+offset;   /* fixed-size vector: stays valid while the source buffer lives */
}
/* Every ID3D11DeviceContext call passes here before it is forwarded (when simplification or the
 * census is on). */
enum Action : uint8_t { Ignore, SetLayout, SetVertex, SetIndex, SetTopology, DrawRange, DrawInstancedRange, DrawIndirect, ClearState,
                        Write, SetTargets, SetTargetsUav, Finish, Execute, MapResource };
const uint8_t* actions() {
    static const std::array<uint8_t,256> table=[]{
        std::array<uint8_t,256> t{};const Slots& s=slots();
        t[s.layout]=SetLayout;t[s.vertex]=SetVertex;t[s.index]=SetIndex;t[s.topology]=SetTopology;t[s.draw]=DrawRange;
        t[s.draw_instanced]=DrawInstancedRange;t[s.draw_indirect]=DrawIndirect;t[s.clear_state]=ClearState;
        t[s.update]=Write;t[s.copy]=Write;t[s.copy_region]=Write;t[s.update1]=Write;t[s.copy_region1]=Write;
        t[s.targets]=SetTargets;t[s.targets_uav]=SetTargetsUav;t[s.finish]=Finish;t[s.execute]=Execute;t[s.map]=MapResource;
        return t;}();
    return table.data();
}
/* The render thread makes about twenty thousand context calls per frame: most return at the table
 * lookup, and the state changes touch only the calling context's own copy of the state. */
void context_call(CPU* c,unsigned slot) {
    uint8_t action=slot<256?actions()[slot]:uint8_t(Ignore);
    if(action==Ignore||(action==MapResource&&!census_enabled()))return;
    bool active=draws_active();
    if(action==Write||action==MapResource) {
        uint64_t destination=arg(c,1);
        /* Only buffers are ever tracked; texture copies and updates leave at once. */
        if(!destination||proxy(destination).kind!=Kind::ID3D11Buffer)return;
        if(census_enabled()) {
            const Slots& s=slots();
            unsigned kind=action==MapResource?3u:slot==s.copy?1u:(slot==s.copy_region||slot==s.copy_region1)?2u:0u;
            census_ops[kind][census_class(destination)].fetch_add(1,std::memory_order_relaxed);
        }
        if(action!=Write||!active)return;
        IUnknown* target=proxy(destination).identity;
        {
            std::shared_lock guard(lock);
            if(!vertex_copies.count(target)&&!index_buffers.count(target))return;
        }
        const Slots& w=slots();
        uint64_t offset=0,size=~0ull;
        const uint8_t* data=nullptr;
        if(slot==w.update||slot==w.update1) {               /* UpdateSubresource(dst, sub, box, data, ...) */
            if(uint32_t(arg(c,2)))return;
            if(uint64_t box=arg(c,3)) {
                const D3D11_BOX& b=ref<const D3D11_BOX>(box);
                if(b.right<=b.left)return;
                offset=b.left;size=b.right-b.left;
            } else {
                Native<ID3D11Buffer> buffer(destination);
                D3D11_BUFFER_DESC d={};buffer->GetDesc(&d);
                size=d.ByteWidth;
            }
            if(uint64_t source=arg(c,4))data=static_cast<const uint8_t*>(win64_pointer(uintptr_t(source),size_t(size),0));
        } else if(slot==w.copy) {                           /* CopyResource(dst, src) */
            data=source_bytes(arg(c,2),0,&size);
        } else {                                            /* CopySubresourceRegion(1)(dst, sub, x, y, z, src, sub, box) */
            if(uint32_t(arg(c,2))||uint32_t(arg(c,7)))return;
            offset=uint32_t(arg(c,3));
            uint64_t from=0;
            if(uint64_t box=arg(c,8)) {
                const D3D11_BOX& b=ref<const D3D11_BOX>(box);
                if(b.right<=b.left)return;
                from=b.left;size=b.right-b.left;
            }
            data=source_bytes(arg(c,6),from,&size);
            static std::atomic<unsigned> notices{0};
            if(!data&&arg(c,6)&&proxy(arg(c,6)).kind==Kind::ID3D11Buffer&&notices.fetch_add(1,std::memory_order_relaxed)<12) {
                Native<ID3D11Buffer> source(arg(c,6));
                D3D11_BUFFER_DESC d={};source->GetDesc(&d);
                fprintf(stderr,"PREY_GEOMETRY_UNKNOWN_SOURCE usage=%u bind=0x%x cpu=0x%x misc=0x%x bytes=%u from=%llu size=%llu dst_offset=%llu\n",
                    unsigned(d.Usage),d.BindFlags,d.CPUAccessFlags,d.MiscFlags,d.ByteWidth,(unsigned long long)from,
                    (unsigned long long)size,(unsigned long long)offset);
            }
        }
        Native<ID3D11DeviceContext> native(arg(c,0));
        buffer_write(native.p,target,offset,size,data);
        return;
    }
    uint64_t guest=arg(c,0);
    ContextState& s=state_of(guest,proxy(guest).identity);
    switch(action) {
    case SetLayout: s.layout=identity_or_null(arg(c,1)); return;
    case SetTopology: s.topology=unsigned(arg(c,1)); return;
    case SetTargets: case SetTargetsUav: {
        uint32_t count=uint32_t(arg(c,1));
        /* D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL: only the UAVs change. */
        if(action==SetTargetsUav&&count==0xffffffffu)return;
        unsigned colour=0;uint64_t views=arg(c,2);
        for(uint32_t i=0;views&&i<count&&i<8;++i)if(read64(views+8ull*i))++colour;
        s.world=colour>=2||(colour==0&&arg(c,3)!=0);
        return;
    }
    case SetIndex:
        s.index=identity_or_null(arg(c,1));s.index_offset=uint32_t(arg(c,3));
        s.index_bytes=uint32_t(arg(c,2))==DXGI_FORMAT_R16_UINT?2:uint32_t(arg(c,2))==DXGI_FORMAT_R32_UINT?4:0;
        return;
    case ClearState: s.reset(); return;
    /* FinishCommandList(RestoreDeferredContextState, list) / ExecuteCommandList(list, RestoreContextState):
     * without "restore" the context leaves with the default state. */
    case Finish: if(!uint32_t(arg(c,1)))s.reset(); return;
    case Execute: {
        if(active&&s.immediate==1&&results_ready.load(std::memory_order_acquire)) {
            Native<ID3D11DeviceContext> native(guest);apply_results(native.p,6);
        }
        if(!uint32_t(arg(c,2)))s.reset();
        return;
    }
    case SetVertex: {
        unsigned start=uint32_t(arg(c,1)),count=uint32_t(arg(c,2));
        for(unsigned i=0;i<count&&start+i<8;++i) {
            Bound& bound=s.vertex[start+i];
            bound.buffer=arg(c,3)?identity_or_null(read64(arg(c,3)+8ull*i)):nullptr;
            bound.stride=arg(c,4)?ref<const UINT>(arg(c,4)+4ull*i):0;
            bound.offset=arg(c,5)?ref<const UINT>(arg(c,5)+4ull*i):0;
        }
        return;
    }
    default: break;
    }
    if(action==DrawIndirect) {
        if(active){Native<ID3D11DeviceContext> native(guest);draw_unknown_range(native.p,s);}
        return;
    }
    uint32_t count=uint32_t(arg(c,1));
    if(census_enabled())census_draws[s.immediate==1?1:0][count>=MIN_INDICES?1:0].fetch_add(1,std::memory_order_relaxed);
    if(!active)return;
    uint32_t start=uint32_t(arg(c,action==DrawRange?2:3));
    int base=int(uint32_t(arg(c,action==DrawRange?3:4)));
    Native<ID3D11DeviceContext> native(guest);
    uint32_t reduced=draw(native.p,s,count,start,base);
    if(reduced!=count)c->rdx=reduced;                         /* IndexCount / IndexCountPerInstance */
}
}
extern "C" void prey_geometry_detail(int level) {
    if(level<0)level=0;
    if(level>5)level=5;
    geometry::detail_choice.store(level,std::memory_order_relaxed);
    fprintf(stderr,"PREY_GEOMETRY_DETAIL level=%d\n",level);
}
