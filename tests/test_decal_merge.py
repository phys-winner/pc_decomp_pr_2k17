"""debug.prey.rdvk_decalmerge with the production bodies of set_targets, sync_pass, decal_join and the pair hooks: random
decal frames drawn with the lever off and on leave the same pixels, and the lever needs fewer passes."""
import subprocess
from pathlib import Path

from test_ui_resolution import function, run_cpp

ROOT = Path(__file__).resolve().parents[1]
STUBS = r'''
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <utility>
#include <vector>
#include "android/vulkan/lib/equal_images.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
using namespace rdvk;
namespace d3d { enum { BIND_RENDER_TARGET = 0x20, BIND_SHADER_RESOURCE = 8, USAGE_DEFAULT = 0 }; }
constexpr int VK_IMAGE_ASPECT_COLOR_BIT = 1, W = 32, H = 20;
constexpr uint32_t MAX_RT = 8, MAX_SRV = 32, MAX_UAV = 8, D_PIPELINE = 1, D_SCISSOR = 2, D_VIEWPORT = 4, D_DEPTH = 8, D_DESCRIPTORS = 16;
enum Stage { VS, HS, DS, GS, PS };
enum { PE_TARGETS, PE_OTHER };
enum class Kind { Texture2D, Other };
struct Object { Kind kind = Kind::Texture2D; };
struct Texture : Object {
    uint32_t width = W, height = H, usage = 0, mips = 1, layers = 1, samples = 1, bind = 0x28, xlat = 0; int vk_format = 37, aspect = 1;
    bool ui_attachment = false, image = true, readable = false;
    std::vector<uint32_t> px = std::vector<uint32_t>(W * H);
    bool holds_clear() const { return false; }
};
struct View : Object { Texture* texture; int format = 37, dxgi = 28, view_type = 1; uint32_t width = W, height = H; explicit View(Texture* t) : texture(t) {} };
struct Shader { struct BindingInfo { uint32_t space, slot; }; uint64_t hash; std::vector<BindingInfo> bindings; };
struct BlendState { struct { uint32_t colorWriteMask; } attachments[8]; };
struct Bindings { View* srv[MAX_SRV] = {}; };
static struct { bool statecache = true; } gpu;
static struct { bool carryclear = false; int decalmerge = 0; } levers;
static std::atomic<bool> ui_enabled{false};
static uint32_t changed_spaces;
static uint32_t descriptor_bit(uint32_t stage, uint32_t space) { return 1u << (stage * 5 + space); }
static void log(const char*, ...) {}
static int srv_layout(const View*) { return 1; }
static bool srv_layout_matches(const View& v, int) { return v.texture->readable; }
constexpr uint64_t DECAL_BOX_VS = 0xf4ef9689fbf3b691ull;
struct Context {
    using Span = equal_images::Rect;
    Shader* shader_[5] = {}; BlendState* blend_ = nullptr; Bindings stage_[5]; View* uav_gfx_[MAX_UAV] = {};
    View *rtv_[MAX_RT] = {}, *dsv_ = nullptr, *ui_pass_rt_[MAX_RT] = {}, *ui_pass_ds_ = nullptr;
    uint32_t rt_count_ = 0, pass_rt_count_ = 0, dirty_ = 0, passes = 0;
    bool in_pass_ = false, pass_stale_ = false, draw_box_on_ = false;
    Span draw_box_; uint32_t decal_draws_ = 0;
    equal_images::Pair equal_; View *equal_rtv_[2] = {}, *equal_srv_[2] = {}, *joined_rtv_ = nullptr, *joined_srv_ = nullptr;
    bool joined_ = false, decal_current_ = false;
    struct MergeStats { uint64_t frames = 0, passes = 0, draws = 0, merged = 0, whole = 0, overlap = 0, unknown = 0, other = 0; } merge_stats_;
    void equal_lost(const Object* image) { if (equal_.active()) equal_.wrote(image); }
    void equal_copied(Texture*, Texture*); void equal_draw(); void decal_join(); void decal_leave(); void decal_drawn();
    bool decal_draw(uint32_t, uint32_t, int32_t, uint32_t); void sync_pass(); void set_targets(uint32_t, View* const*, View*);
    bool carry_clears() { return false; }
    bool known = false; Span box;
    bool decal_box(uint32_t, uint32_t, int32_t, uint32_t) { draw_box_ = box; return known; }
    void end_pass(int) { if (in_pass_) decal_draws_ = 0; in_pass_ = pass_stale_ = false; }
    /* The parts of prepare_draw and begin_pass that matter: a texture cannot be read while it is attached. */
    void prepare() {
        PREPARE
        View* read = stage_[PS].srv[1];
        if (read && !read->texture->readable) { end_pass(PE_OTHER); read->texture->readable = true; }
        if (!in_pass_) {
            std::copy(rtv_, rtv_ + MAX_RT, ui_pass_rt_); ui_pass_ds_ = dsv_; pass_rt_count_ = rt_count_; pass_stale_ = false; in_pass_ = true; ++passes;
            for (uint32_t i = 0; i < rt_count_; ++i) if (rtv_[i]) rtv_[i]->texture->readable = false;
        }
        CHECK(!pass_stale_ && pass_rt_count_ == rt_count_ && ui_pass_ds_ == dsv_);
        for (uint32_t i = 0; i < rt_count_; ++i) {
            CHECK(ui_pass_rt_[i] == rtv_[i] && (!read || !rtv_[i] || rtv_[i]->texture != read->texture));
        }
    }
};
'''
MAIN = r'''
typedef std::mt19937 Rng;
static uint32_t mix(uint32_t old, uint32_t in, uint32_t k) { return (old ^ in * 2654435761u) + k * 40503u; }
struct World {
    Texture normals, copy, color, spec, depth; Context c;
    View *normals_rt = new View(&normals), *copy_rt = new View(&copy), *normals_sr = new View(&normals), *copy_sr = new View(&copy);
    View color_rt{&color}, spec_rt{&spec}, ds{&depth}, ds2{&depth};
    Shader vs{DECAL_BOX_VS, {}}, ps{0x75668b51173dea97ull, {{2, 0}, {2, 1}, {2, 2}}}, other_ps{1, {{2, 1}}}, other_vs{2, {}};
    BlendState masked{{{0}, {7}, {7}}}, writing{{{7}, {7}, {7}}};
    View* fresh(View*& v) { View* old = v; v = new View(old->texture);   /* the engine makes the view again: forget() */
        if (c.in_pass_) for (View* r : c.ui_pass_rt_) if (r == old) c.end_pass(PE_OTHER);
        for (auto& r : c.rtv_) if (r == old) r = nullptr;
        for (auto& r : c.equal_rtv_) if (r == old) r = nullptr;
        for (auto& r : c.equal_srv_) if (r == old) r = nullptr;
        for (auto& r : c.stage_[PS].srv) if (r == old) r = nullptr;
        return v; }
    /* One draw as the bound state says; the pixels it writes depend on what it reads. */
    void draw(Context::Span real, bool known, uint32_t k) {
        c.box = known ? real : Context::Span{}; c.known = known;
        const bool decal = c.decal_draw(36, 0, 0, 1);
        c.prepare();
        View* read = c.stage_[PS].srv[1];
        for (int y = real.y0; y < real.y1; ++y) for (int x = real.x0; x < real.x1; ++x) {
            if (!((x * 7 + y * 13 + k) % 5)) continue;
            const uint32_t in = read->texture->px[y * W + x];
            for (uint32_t i = 0; i < c.rt_count_; ++i)
                if (c.rtv_[i] && c.blend_->attachments[i].colorWriteMask) { uint32_t& p = c.rtv_[i]->texture->px[y * W + x]; p = mix(p, in, k + i); }
        }
        if (decal) c.decal_drawn();
        CHECK(!c.joined_ && !c.draw_box_on_ && !c.decal_current_);
    }
    void copy_normals() {
        c.end_pass(PE_OTHER); c.equal_lost(&copy);
        copy.px = normals.px; copy.readable = normals.readable = false;
        c.equal_copied(&copy, &normals);
    }
    /* The same seed gives the same guest commands, whatever the lever does. */
    bool frame(Rng& rng) {   /* true: nothing but decals */
        auto below = [&](int n) { return int(rng() % unsigned(n)); };
        c.end_pass(PE_OTHER); c.equal_.reset();
        for (uint32_t& p : normals.px) p = rng();
        if (below(8)) copy_normals();   /* now and then the copy is an old one */
        const int size = 1 + below(below(4) ? 6 : 24), odd = below(3);
        for (int d = 0; d < 48; ++d) {
            const bool mask = d < 11 || below(37) < 22;
            if (odd && !below(12)) switch (below(9)) {   /* what else a frame can hold */
                case 0: { c.set_targets(0, nullptr, nullptr); break; }
                case 1: { c.end_pass(PE_OTHER); break; }
                case 2: { View* t[1] = {&spec_rt}; c.set_targets(1, t, &ds2); break; }
                case 3: { c.end_pass(PE_OTHER); c.equal_lost(&normals); for (uint32_t& p : normals.px) p = rng(); break; }   /* an upload */
                case 4: { copy_normals(); break; }
                case 5: { fresh(below(2) ? normals_rt : copy_rt); break; }
                case 6: { fresh(below(2) ? normals_sr : copy_sr); break; }
                case 7: { c.dsv_ = nullptr; c.end_pass(PE_OTHER); break; }
                case 8: { /* another shader writes one of the two images in an unknown place */
                    const bool a = below(2); View* t[1] = {a ? normals_rt : copy_rt};
                    c.set_targets(1, t, &ds); c.blend_ = &writing; c.shader_[VS] = &other_vs; c.shader_[PS] = &other_ps;
                    c.stage_[PS].srv[1] = a ? copy_sr : normals_sr;
                    draw(Context::Span{below(W), below(H), W, H}, false, rng()); break; }
            }
            View* t[3] = {mask ? copy_rt : normals_rt, &color_rt, &spec_rt};
            if (odd && !below(6)) c.set_targets(0, nullptr, nullptr);
            c.set_targets(3, t, &ds);
            c.blend_ = mask ? &masked : &writing; c.shader_[VS] = &vs; c.shader_[PS] = &ps;
            c.stage_[PS].srv[1] = mask ? normals_sr : copy_sr;
            const int x = below(W), y = below(H);
            draw(Context::Span{x, y, std::min(W, x + 1 + below(size)), std::min(H, y + 1 + below(size))}, below(25) != 0, rng());
        }
        c.end_pass(PE_OTHER);
        return !odd;
    }
};
int main() {
    uint32_t off_passes = 0, on_passes = 0; uint64_t merged = 0, overlap = 0, unknown = 0, other = 0, worse = 0;
    for (int run = 0; run < 400; ++run) {
        World off, on;
        for (uint32_t i = 0; i < W * H; ++i) off.copy.px[i] = on.copy.px[i] = off.color.px[i] = on.color.px[i] = i * 77 + run;
        Rng a(run), b(run);
        for (int f = 0; f < 8; ++f) {
            levers.decalmerge = 0; const uint32_t p0 = off.c.passes; const bool plain = off.frame(a);
            levers.decalmerge = run % 7 == 6 ? 2 : 1; const uint32_t p1 = on.c.passes; const uint64_t m = on.c.merge_stats_.merged; on.frame(b);
            CHECK(a == b);
            CHECK(off.normals.px == on.normals.px && off.copy.px == on.copy.px && off.color.px == on.color.px && off.spec.px == on.spec.px);
            /* A view made again in the middle ends the pass that has it attached, and that can be the merged one only. */
            CHECK(on.c.passes - p1 <= off.c.passes - p0 + (plain ? 0 : 3));
            worse += on.c.passes - p1 > off.c.passes - p0;
            if (levers.decalmerge == 2) CHECK(on.c.merge_stats_.merged == m && on.c.passes - p1 == off.c.passes - p0);
        }
        off_passes += off.c.passes; on_passes += on.c.passes;
        merged += on.c.merge_stats_.merged; overlap += on.c.merge_stats_.overlap; unknown += on.c.merge_stats_.unknown; other += on.c.merge_stats_.other;
        CHECK(on.c.merge_stats_.draws >= 8 * 48);
    }
    printf("passes %u -> %u merged %llu overlap %llu unknown %llu other %llu, frames with more passes %llu of 3200\n", off_passes, on_passes, (unsigned long long)merged,
           (unsigned long long)overlap, (unsigned long long)unknown, (unsigned long long)other, (unsigned long long)worse);
    CHECK(merged > 20000 && overlap > 1000 && unknown > 100 && on_passes * 4 < off_passes * 3);

    /* The frame of the trace: 48 draws in 16 passes, no box touches another: two passes the first time, then one. */
    World w; levers.decalmerge = 1;
    for (int f = 0; f < 3; ++f) {
        w.c.end_pass(PE_OTHER); w.copy_normals();
        const uint32_t before = w.c.passes; const uint64_t m = w.c.merge_stats_.merged;
        for (int d = 0; d < 48; ++d) {
            const bool mask = d < 11 || d % 5 < 3;
            View* t[3] = {mask ? w.copy_rt : w.normals_rt, &w.color_rt, &w.spec_rt};
            if (d % 4 == 0) w.c.set_targets(0, nullptr, nullptr);   /* a command list starts from a cleared state */
            w.c.set_targets(3, t, &w.ds);
            w.c.blend_ = mask ? &w.masked : &w.writing; w.c.shader_[VS] = &w.vs; w.c.shader_[PS] = &w.ps;
            w.c.stage_[PS].srv[1] = mask ? w.normals_sr : w.copy_sr;
            w.draw(Context::Span{d % 8 * 4, d / 8 * 3, d % 8 * 4 + 4, d / 8 * 3 + 3}, true, d);
        }
        w.c.end_pass(PE_OTHER);
        printf("frame %d: passes %u merged %u\n", f, w.c.passes - before, unsigned(w.c.merge_stats_.merged - m));
        CHECK(w.c.passes - before == (f ? 1u : 2u));
    }
    puts("ok");
}
'''


def test_decal_merge(tmp_path):
    source = (ROOT / "android/vulkan/lib/context.cpp").read_text(encoding="utf-8")
    prepare = function(source, "void Context::prepare_draw(")
    first = prepare[prepare.index("{") + 1:prepare.index("    if (!in_pass_) maybe_split_submit();")]
    assert "decal_join" in first and "sync_pass" in first
    constants = "\n".join(line for line in source.splitlines() if line.startswith(("constexpr uint64_t DECAL_NORMALS_PS", "constexpr uint32_t DECAL_NORMALS_SLOT")))
    bodies = "\n".join(function(source, f"{kind} Context::{name}(") for kind, name in (
        ("void", "set_targets"), ("void", "sync_pass"), ("void", "equal_copied"), ("void", "equal_draw"), ("void", "decal_join"),
        ("void", "decal_leave"), ("bool", "decal_draw"), ("void", "decal_drawn")))
    run_cpp(tmp_path, STUBS.replace("PREPARE", first) + constants + "\nstatic const void* image_id(const Object* o) { return o; }\n" + bodies + MAIN)
    out = subprocess.run([str(tmp_path / "ui.exe")], capture_output=True, text=True).stdout
    print(out)
    assert out.endswith("ok\n")
