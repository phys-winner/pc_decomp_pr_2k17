/* Deferred contexts and command lists of the native device (Prey).
 *
 * CryEngine's r_MultiThreadedDrawing records draws into deferred contexts on job threads; the
 * render thread executes the finished command lists on the immediate context.  Frostpunk never
 * used them, so this part is new.  Recording keeps each COM call as the method slot and its
 * arguments, with everything they point at copied into the list (arrays of objects, viewports,
 * blend factors, boxes, update data) and every object they name referenced until the list dies.
 * ExecuteCommandList replays the calls through the immediate context's own COM implementation
 * (immediate_call in com.cpp) on a private argument frame, so a call means the same thing on
 * both kinds of context.
 *
 * D3D11 rules kept here:
 *  - a command list starts from the default state; ExecuteCommandList(restore=FALSE) leaves the
 *    immediate context in the default state, restore=TRUE puts the old state back;
 *  - FinishCommandList(restore=FALSE) leaves the deferred context in the default state (recording
 *    starts empty either way: the state a list starts with is the default);
 *  - Map on a deferred context: WRITE_DISCARD gives new memory of the list, NO_OVERWRITE maps
 *    the memory the last DISCARD of the same list gave; every Unmap records an upload of the
 *    whole block, replayed as Map(DISCARD/NO_OVERWRITE) + copy + Unmap of the immediate context.
 */
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>
#include "context.h"
#include "rdvk.h"
#include "ui_scope.h"

namespace rdvk {
bool immediate_call(CPU* c, unsigned slot);   /* com.cpp: one ID3D11DeviceContext method of the immediate context */

namespace {
constexpr uint16_t UPLOAD = 0xFFFF;
constexpr uint32_t MAP_WRITE_DISCARD = 4, MAP_WRITE_NO_OVERWRITE = 5;

struct Command {
    uint16_t slot;
    uint64_t args[12];   /* args[0] unused (the context); pointers already point at the list's copies */
    float xmm[4];        /* float arguments travel in xmm1..xmm3 */
};
}  // namespace

struct CommandStream {
    struct ScopeChange { size_t command; PreyUiScope scope; };
    std::vector<ScopeChange> scopes;
    PreyUiScope last_scope{};
    void capture_scope() {
        bool enabled = ui_enabled.load(std::memory_order_relaxed);
        if (!enabled && !last_scope.flags) return;
        PreyUiScope scope = enabled ? ui_scope_get() : PreyUiScope{};
        if (memcmp(&scope,&last_scope,sizeof scope)) {
            scopes.push_back({commands.size(),scope}); last_scope = scope;
        }
    }
    std::vector<Command> commands;
    std::vector<std::unique_ptr<uint8_t[]>> chunks;
    size_t used = 0, capacity = 0;
    std::vector<Object*> refs;
    struct Block { uint8_t* data = nullptr; uint32_t size = 0, row = 0, depth = 0; bool discarded = false, open = false; };
    std::unordered_map<uint64_t, Block> maps;   /* (resource, subresource) -> memory of its last DISCARD */
    uint64_t bytes = 0;

    uint8_t* current = nullptr;   /* the 64 KB chunk small blocks come from (not chunks.back(): a big block may follow it) */

    uint8_t* alloc(size_t size) {
        size = (size + 15) & ~size_t(15);
        if (!size) size = 16;
        if (size > 16384) {   /* big blocks get a chunk of their own */
            chunks.emplace_back(new uint8_t[size]);
            bytes += size;
            return chunks.back().get();
        }
        if (!current || used + size > capacity) {
            capacity = 65536;
            chunks.emplace_back(new uint8_t[capacity]);
            current = chunks.back().get();
            used = 0;
            bytes += capacity;
        }
        uint8_t* p = current + used;
        used += size;
        return p;
    }
    uint64_t copy(uint64_t guest, size_t size) {
        if (!guest || !size) return 0;
        uint8_t* p = alloc(size);
        memcpy(p, reinterpret_cast<const void*>(guest), size);
        return reinterpret_cast<uint64_t>(p);
    }
    Object* held[256] = {};   /* objects this list holds a reference to already (the last one per place) */
    /* The object lives until the list dies.  One reference does for all calls that name it: a list binds the same
     * buffers and textures over and over, and each reference is an atomic add here and an atomic subtract at the end. */
    void ref(uint64_t guest) {
        if (!guest) return;
        Object*& place = held[(guest >> 4 ^ guest >> 12) & 255];
        if (reinterpret_cast<uint64_t>(place) == guest) return;
        Object* o = object_of(guest);
        add_ref(o);
        refs.push_back(o);
        place = o;
    }
    /* An array of `count` object pointers: copied, each one referenced. */
    uint64_t objects(uint64_t guest, uint32_t count) {
        if (!guest || !count) return 0;
        uint64_t copied = copy(guest, size_t(count) * 8);
        for (uint32_t i = 0; i < count; ++i) ref(rd64(copied + 8 * uint64_t(i)));
        return copied;
    }
};

CommandStream* stream_new() { return new CommandStream(); }
/* c1-141/142 (native renderer) died on host memory holding 0x500000005: the memory of finished
 * command lists goes through a quarantine of 64 lists before it is freed, so a guest write through a
 * pointer the game kept from a deferred Map lands in memory nobody else owns (and the
 * RDVK_DEFERRED_LATE check below names it). */
namespace {
std::mutex quarantine_lock;
std::vector<CommandStream*> quarantine;
size_t quarantine_next = 0;
}  // namespace
void stream_delete(CommandStream* s) {
    if (!s) return;
    /* Hundreds of objects, most of them last touched by another core: fetch their counters ahead. */
    for (size_t i = 0, n = s->refs.size(); i < n; ++i) {
        if (i + 12 < n) __builtin_prefetch(&s->refs[i + 12]->refs, 1);
        release(s->refs[i]);
    }
    s->refs.clear();
    CommandStream* old = nullptr;
    {
        std::lock_guard<std::mutex> guard(quarantine_lock);
        if (quarantine.size() < 64) quarantine.push_back(s);
        else { old = quarantine[quarantine_next]; quarantine[quarantine_next] = s; quarantine_next = (quarantine_next + 1) % 64; }
    }
    delete old;
}

namespace {
/* Bytes of one subresource as Map lays it out, and its pitches. */
void subresource_layout(Resource* r, uint32_t sub, uint32_t* size, uint32_t* row, uint32_t* depth) {
    if (r->kind == Kind::Buffer) {
        uint32_t bytes = static_cast<Buffer*>(r)->desc.ByteWidth;
        *size = bytes; *row = bytes; *depth = bytes;
        return;
    }
    auto* t = static_cast<Texture*>(r);
    uint32_t mip = sub % t->mips;
    const Format& f = format(t->dxgi);
    uint32_t pitch = row_bytes(f, t->sub_width(mip)), rows = row_count(f, t->sub_height(mip));
    *row = pitch;
    *depth = pitch * rows;
    *size = pitch * rows * t->sub_depth(mip);
}
/* Bytes UpdateSubresource reads from its source for this box (or the whole subresource). */
size_t update_bytes(Resource* r, uint32_t sub, const d3d::BOX* box, uint32_t row_pitch, uint32_t depth_pitch) {
    if (r->kind == Kind::Buffer) {
        if (box) return box->right > box->left ? box->right - box->left : 0;
        return static_cast<Buffer*>(r)->desc.ByteWidth;
    }
    auto* t = static_cast<Texture*>(r);
    uint32_t mip = sub % t->mips;
    const Format& f = format(t->dxgi);
    uint32_t w = box ? box->right - box->left : t->sub_width(mip);
    uint32_t h = box ? box->bottom - box->top : t->sub_height(mip);
    uint32_t d = box ? box->back - box->front : t->sub_depth(mip);
    if (!w || !h || !d) return 0;
    size_t rows = row_count(f, h);
    return size_t(d - 1) * depth_pitch + (rows - 1) * row_pitch + row_bytes(f, w);
}
uint64_t map_key(Resource* r, uint32_t sub) { return reinterpret_cast<uint64_t>(r) ^ (uint64_t(sub) << 48); }

void replay_upload(const Command& cmd) {
    auto* r = reinterpret_cast<Resource*>(cmd.args[1]);
    uint32_t sub = uint32_t(cmd.args[2]), type = uint32_t(cmd.args[3]);
    auto* data = reinterpret_cast<const uint8_t*>(cmd.args[4]);
    uint32_t size = uint32_t(cmd.args[5]), row = uint32_t(cmd.args[6]), depth = uint32_t(cmd.args[7]);
    ++gpu.sync.replay;
    d3d::MAPPED_SUBRESOURCE m{};
    if (g_ctx.map(r, sub, type, 0, &m) != d3d::HR_S_OK || !m.pData) stop("command list upload: Map failed");
    auto* out = reinterpret_cast<uint8_t*>(m.pData);
    if (r->kind == Kind::Buffer || (m.RowPitch == row && m.DepthPitch == depth)) memcpy(out, data, size);
    else {
        /* A texture whose pitches differ from the list's copy: row by row. */
        uint32_t slices = depth ? size / depth : 1, rows = row ? depth / row : 0;
        for (uint32_t z = 0; z < slices; ++z)
            for (uint32_t y = 0; y < rows; ++y)
                memcpy(out + size_t(z) * m.DepthPitch + size_t(y) * m.RowPitch, data + size_t(z) * depth + size_t(y) * row, row);
    }
    g_ctx.unmap(r, sub);
}
}  // namespace

/* One COM call on a deferred context (slots of ID3D11DeviceContext..4); false: not supported. */
bool deferred_call(CPU* c, DeferredContextObject* self, unsigned slot) {
    switch (slot) {
    case 3: add_ref(g_device); if (arg(c, 1)) wr64(arg(c, 1), guest_of(g_device)); return true;   /* GetDevice */
    case 4: c->rax = 0x887A0002u; return true;                                                   /* GetPrivateData: not found */
    case 5: case 6: c->rax = 0; return true;                                                    /* SetPrivateData(Interface) */
    case 111: return true;                                     /* Flush: nothing to do on a deferred context */
    case 112: c->rax = 1; return true;                         /* GetType: D3D11_DEVICE_CONTEXT_DEFERRED */
    case 113: c->rax = 0; return true;                         /* GetContextFlags */
    case 117: case 118: case 133: rdvk_diag_note_discard(); return true; /* DiscardResource/DiscardView/DiscardView1 */
    default: break;
    }
    if (!self->stream) self->stream = stream_new();
    CommandStream* s = self->stream;
    if (slot == 114) {   /* FinishCommandList(RestoreDeferredContextState, out) */
        unsigned open = 0;
        for (auto& entry : s->maps) if (entry.second.open) ++open;
        static std::atomic<unsigned> notices{0};
        if (open && notices.fetch_add(1, std::memory_order_relaxed) < 16)
            log("RDVK_DEFERRED_OPEN_AT_FINISH maps=%u commands=%zu (a Map without Unmap before FinishCommandList)", open, s->commands.size());
        auto* list = new CommandListObject();
        list->stream = s;
        self->stream = stream_new();
        if (arg(c, 2)) wr64(arg(c, 2), guest_of(list));
        else release(list);
        c->rax = 0;
        return true;
    }
    if (slot == 14) {    /* Map(resource, sub, type, flags, out) */
        auto* r = as<Resource>(arg(c, 1));
        uint32_t sub = uint32_t(arg(c, 2)), type = uint32_t(arg(c, 3));
        if (!r || (type != MAP_WRITE_DISCARD && type != MAP_WRITE_NO_OVERWRITE)) {
            log("RDVK_DEFERRED_MAP unsupported type=%u resource=%s", type, r ? kind_name(r->kind) : "null");
            c->rax = 0x80070057u;   /* E_INVALIDARG, as the D3D11 runtime answers */
            return true;
        }
        CommandStream::Block& b = s->maps[map_key(r, sub)];
        static std::atomic<unsigned> maps_logged{0};
        if (maps_logged.fetch_add(1, std::memory_order_relaxed) < 24) {
            uint32_t size, row, depth;
            subresource_layout(r, sub, &size, &row, &depth);
            log("RDVK_DEFERRED_MAP type=%u kind=%s sub=%u bytes=%u open=%d", type, kind_name(r->kind), sub, size, int(b.open));
        }
        if (type == MAP_WRITE_DISCARD || !b.data) {
            uint32_t size, row, depth;
            subresource_layout(r, sub, &size, &row, &depth);
            if (type == MAP_WRITE_NO_OVERWRITE) log("RDVK_DEFERRED_MAP no_overwrite before discard (%s)", kind_name(r->kind));
            b.data = s->alloc(size);
            memset(b.data, 0, size);
            b.size = size; b.row = row; b.depth = depth;
            b.discarded = false;
        }
        b.open = true;
        if (uint64_t out = arg(c, 5)) {
            d3d::MAPPED_SUBRESOURCE m{reinterpret_cast<uint64_t>(b.data), b.row, b.depth};
            memcpy(reinterpret_cast<void*>(out), &m, sizeof(m));
        }
        c->rax = 0;
        return true;
    }
    if (slot == 15) {    /* Unmap(resource, sub): the block becomes an upload of the list */
        auto* r = as<Resource>(arg(c, 1));
        uint32_t sub = uint32_t(arg(c, 2));
        auto found = r ? s->maps.find(map_key(r, sub)) : s->maps.end();
        if (found == s->maps.end()) return true;
        CommandStream::Block& b = found->second;
        b.open = false;
        Command cmd{};
        s->capture_scope();
        cmd.slot = UPLOAD;
        s->ref(arg(c, 1));
        cmd.args[1] = arg(c, 1);
        cmd.args[2] = sub;
        cmd.args[3] = b.discarded ? MAP_WRITE_NO_OVERWRITE : MAP_WRITE_DISCARD;
        cmd.args[4] = reinterpret_cast<uint64_t>(b.data);
        cmd.args[5] = b.size; cmd.args[6] = b.row; cmd.args[7] = b.depth;
        b.discarded = true;
        s->commands.push_back(cmd);
        return true;
    }

    Command cmd{};
    cmd.slot = uint16_t(slot);
    for (unsigned i = 1; i < 12; ++i) cmd.args[i] = arg(c, i);
    for (unsigned i = 1; i < 4; ++i) cmd.xmm[i] = argf(c, i);
    uint64_t* a = cmd.args;
    switch (slot) {
    case 7: case 16: case 22: case 62: case 66: case 71:       /* *SetConstantBuffers(start, n, buffers) */
    case 8: case 25: case 31: case 59: case 63: case 67:       /* *SetShaderResources */
    case 10: case 26: case 32: case 61: case 65: case 70:      /* *SetSamplers */
        a[3] = s->objects(a[3], uint32_t(a[2]));
        break;
    case 119: case 120: case 121: case 122: case 123: case 124: {   /* *SetConstantBuffers1(start, n, buffers, first, count) */
        uint32_t n = uint32_t(a[2]);
        a[3] = s->objects(a[3], n);
        a[4] = s->copy(a[4], size_t(n) * 4);
        a[5] = s->copy(a[5], size_t(n) * 4);
        break;
    }
    case 9: case 11: case 23: case 60: case 64: case 69:       /* *SetShader(shader, class instances, count) */
        s->ref(a[1]); a[2] = 0; a[3] = 0;
        break;
    case 12: case 13: case 20: case 21: case 24: case 41: case 110:   /* draws, topology, dispatch, ClearState */
        break;
    case 17: case 19: case 27: case 28: case 43: case 54:     /* IASetInputLayout, IASetIndexBuffer, Begin, End, RSSetState, GenerateMips */
        s->ref(a[1]);
        break;
    case 30: case 36: case 39: case 40: case 42: case 55:     /* SetPredication, OMSetDepthStencilState, *Indirect, SetResourceMinLOD */
        s->ref(a[1]);
        break;
    case 18: {   /* IASetVertexBuffers(start, n, buffers, strides, offsets) */
        uint32_t n = uint32_t(a[2]);
        a[3] = s->objects(a[3], n);
        a[4] = s->copy(a[4], size_t(n) * 4);
        a[5] = s->copy(a[5], size_t(n) * 4);
        break;
    }
    case 33:     /* OMSetRenderTargets(n, rtvs, dsv) */
        a[2] = s->objects(a[2], uint32_t(a[1]));
        s->ref(a[3]);
        break;
    case 34: {   /* OMSetRenderTargetsAndUnorderedAccessViews(n, rtvs, dsv, uav start, uav n, uavs, counts) */
        uint32_t n = uint32_t(a[1]), u = uint32_t(a[5]);
        if (n != 0xFFFFFFFFu) { a[2] = s->objects(a[2], n); s->ref(a[3]); }
        if (u != 0xFFFFFFFFu) { a[6] = s->objects(a[6], u); a[7] = s->copy(a[7], size_t(u) * 4); }
        break;
    }
    case 35:     /* OMSetBlendState(state, factor, mask) */
        s->ref(a[1]);
        a[2] = s->copy(a[2], 16);
        break;
    case 44: a[2] = s->copy(a[2], size_t(uint32_t(a[1])) * 24); break;   /* RSSetViewports */
    case 45: a[2] = s->copy(a[2], size_t(uint32_t(a[1])) * 16); break;   /* RSSetScissorRects */
    case 46: case 115:   /* CopySubresourceRegion(1)(dst, sub, x, y, z, src, sub, box[, flags]) */
        s->ref(a[1]); s->ref(a[6]);
        a[8] = s->copy(a[8], sizeof(d3d::BOX));
        break;
    case 47: s->ref(a[1]); s->ref(a[2]); break;                           /* CopyResource */
    case 48: case 116: {   /* UpdateSubresource(1)(dst, sub, box, data, row, depth[, flags]) */
        s->ref(a[1]);
        auto* r = as<Resource>(a[1]);
        const auto* box = reinterpret_cast<const d3d::BOX*>(a[3]);
        size_t bytes = r ? update_bytes(r, uint32_t(a[2]), box, uint32_t(a[5]), uint32_t(a[6])) : 0;
        a[3] = s->copy(a[3], sizeof(d3d::BOX));
        a[4] = s->copy(a[4], bytes);
        break;
    }
    case 49: s->ref(a[1]); s->ref(a[3]); break;                           /* CopyStructureCount(dst, offset, uav) */
    case 50: case 51: case 52:   /* ClearRenderTargetView / ClearUnorderedAccessView*(view, values) */
        s->ref(a[1]);
        a[2] = s->copy(a[2], 16);
        break;
    case 53: s->ref(a[1]); break;                                         /* ClearDepthStencilView: depth in xmm3 */
    case 57: s->ref(a[1]); s->ref(a[3]); break;                           /* ResolveSubresource */
    case 58: s->ref(a[1]); break;                                         /* ExecuteCommandList (nested) */
    case 68: {   /* CSSetUnorderedAccessViews(start, n, uavs, counts) */
        uint32_t n = uint32_t(a[2]);
        a[3] = s->objects(a[3], n);
        a[4] = s->copy(a[4], size_t(n) * 4);
        break;
    }
    default:
        return false;
    }
    s->capture_scope();
    s->commands.push_back(cmd);
    return true;
}

namespace {
/* The frequent methods of a list, straight to the immediate context: the same calls as context_call_inner (com.cpp) makes,
 * without a CPU frame for the arguments.  Every object was checked and referenced when it was recorded.  false: take
 * the general way. */
bool replay_direct(const Command& cmd) {
    const uint64_t* a = cmd.args;
    const uint32_t x = uint32_t(a[1]), y = uint32_t(a[2]);
    switch (cmd.slot) {
    case 7: g_ctx.bind_constant_buffers(VS, x, y, a[3]); return true;
    case 16: g_ctx.bind_constant_buffers(PS, x, y, a[3]); return true;
    case 22: g_ctx.bind_constant_buffers(GS, x, y, a[3]); return true;
    case 62: g_ctx.bind_constant_buffers(HS, x, y, a[3]); return true;
    case 66: g_ctx.bind_constant_buffers(DS, x, y, a[3]); return true;
    case 8: g_ctx.bind_srvs(PS, x, y, a[3]); return true;
    case 25: g_ctx.bind_srvs(VS, x, y, a[3]); return true;
    case 31: g_ctx.bind_srvs(GS, x, y, a[3]); return true;
    case 59: g_ctx.bind_srvs(HS, x, y, a[3]); return true;
    case 63: g_ctx.bind_srvs(DS, x, y, a[3]); return true;
    case 10: g_ctx.bind_samplers(PS, x, y, a[3]); return true;
    case 26: g_ctx.bind_samplers(VS, x, y, a[3]); return true;
    case 9: g_ctx.set_shader(PS, as<Shader>(a[1])); return true;
    case 11: g_ctx.set_shader(VS, as<Shader>(a[1])); return true;
    case 23: g_ctx.set_shader(GS, as<Shader>(a[1])); return true;
    case 60: g_ctx.set_shader(HS, as<Shader>(a[1])); return true;
    case 64: g_ctx.set_shader(DS, as<Shader>(a[1])); return true;
    case 12: g_ctx.draw_indexed(x, y, int32_t(a[3])); return true;
    case 13: g_ctx.draw(x, y); return true;
    case 20: g_ctx.draw_indexed(x, uint32_t(a[3]), int32_t(a[4]), y, uint32_t(a[5]), true); return true;
    case 21: g_ctx.draw(x, uint32_t(a[3]), y, uint32_t(a[4])); return true;
    case 17: g_ctx.set_input_layout(as<InputLayout>(a[1])); return true;
    case 18: {
        auto* buffers = reinterpret_cast<const uint64_t*>(a[3]);
        auto *strides = reinterpret_cast<const uint32_t*>(a[4]), *offsets = reinterpret_cast<const uint32_t*>(a[5]);
        for (uint32_t i = 0; i < y; ++i)
            g_ctx.set_vertex_buffer(x + i, buffers ? as<Buffer>(buffers[i]) : nullptr, offsets ? offsets[i] : 0, strides ? strides[i] : 0);
        return true;
    }
    case 19: g_ctx.set_index_buffer(as<Buffer>(a[1]), y, uint32_t(a[3])); return true;
    case 24: g_ctx.set_topology(x); return true;
    case 35:
        if (!gpu.statecache) return false;
        g_ctx.set_blend(as<BlendState>(a[1]), reinterpret_cast<const float*>(a[2]), uint32_t(a[3])); return true;
    case 36: g_ctx.set_depth(as<DepthState>(a[1]), y); return true;
    case 43: g_ctx.set_raster(as<RasterState>(a[1])); return true;
    case 44: if (x && a[2]) g_ctx.set_viewport(*reinterpret_cast<const d3d::VIEWPORT*>(a[2])); return true;
    case 45: if (x && a[2]) g_ctx.set_scissor(*reinterpret_cast<const d3d::RECT*>(a[2])); return true;
    default: return false;
    }
}

}  // namespace

/* ExecuteCommandList(list, restore) of the immediate context. */
void execute_list(CommandListObject* list, bool restore) {
    if (!list || !list->stream) return;
    SavedState saved;
    if (restore) g_ctx.save_state(saved);
    g_ctx.clear_state();
    alignas(16) uint64_t frame[24] = {};
    std::optional<UiReplayScope> list_scope;
    const bool replay_ui = ui_enabled.load(std::memory_order_relaxed);
    if (replay_ui) list_scope.emplace(PreyUiScope{});
    size_t index = 0, change = 0;
    const bool direct = g_ctx.direct_lists();
    for (const Command& cmd : list->stream->commands) {
        while (replay_ui && change < list->stream->scopes.size() && list->stream->scopes[change].command == index)
            ui_scope_set(list->stream->scopes[change++].scope);
        ++index;
        if (cmd.slot == UPLOAD) { replay_upload(cmd); continue; }
        if (direct && replay_direct(cmd)) continue;
        if (cmd.slot == 58) {   /* a command list executed inside a command list */
            execute_list(static_cast<CommandListObject*>(object_of(cmd.args[1])), cmd.args[2] != 0);
            continue;
        }
        CPU c;
        memset(&c, 0, sizeof(c));
        c.rcx = guest_of(g_context);
        c.rdx = cmd.args[1]; c.r8 = cmd.args[2]; c.r9 = cmd.args[3];
        /* arg(c, i) for i >= 4 reads [rsp + 40 + (i - 4) * 8]: the return slot and the shadow space below. */
        for (unsigned i = 4; i < 12; ++i) frame[5 + (i - 4)] = cmd.args[i];
        c.rsp = reinterpret_cast<uint64_t>(frame);
        for (unsigned i = 1; i < 4; ++i) memcpy(&c.xmm[i], &cmd.xmm[i], 4);
        if (!immediate_call(&c, cmd.slot)) stop("command list replay: unimplemented ID3D11DeviceContext slot %u", unsigned(cmd.slot));
    }
    if (restore) g_ctx.restore_state(saved);
    else g_ctx.clear_state();
}
}  // namespace rdvk
