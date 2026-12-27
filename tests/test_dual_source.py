"""Dual-source shader rewrites, tile blending and the two-draw fallback."""
import concurrent.futures
import struct
import sys
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define VK_VERSION_1_0 1
enum VkBlendFactor { VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
    VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    VK_BLEND_FACTOR_SRC1_COLOR = 15, VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR, VK_BLEND_FACTOR_SRC1_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA };
enum VkBlendOp { VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX };
constexpr unsigned VK_COLOR_COMPONENT_A_BIT = 8;
struct VkPipelineColorBlendAttachmentState { unsigned blendEnable; VkBlendFactor srcColorBlendFactor, dstColorBlendFactor; VkBlendOp colorBlendOp;
    VkBlendFactor srcAlphaBlendFactor, dstAlphaBlendFactor; VkBlendOp alphaBlendOp; unsigned colorWriteMask; };
#include "android/vulkan/lib/dual_source.h"
using namespace rdvk;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
using A = VkPipelineColorBlendAttachmentState;
struct V { float c[4]; };

static float factor(VkBlendFactor f, const V& s0, const V& s1, const V& d, int i) {
    switch (f) {
    case VK_BLEND_FACTOR_ZERO: return 0; case VK_BLEND_FACTOR_ONE: return 1;
    case VK_BLEND_FACTOR_SRC_COLOR: return s0.c[i]; case VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR: return 1 - s0.c[i];
    case VK_BLEND_FACTOR_DST_COLOR: return d.c[i]; case VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR: return 1 - d.c[i];
    case VK_BLEND_FACTOR_SRC_ALPHA: return s0.c[3]; case VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA: return 1 - s0.c[3];
    case VK_BLEND_FACTOR_SRC1_COLOR: return s1.c[i]; case VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR: return 1 - s1.c[i];
    case VK_BLEND_FACTOR_SRC1_ALPHA: return s1.c[3]; default: return 1 - s1.c[3];
    }
}
static V blend(const A& a, const V& s0, const V& s1, const V& d) {
    V r = d;
    for (int i = 0; i < 4; ++i) {
        if (!(a.colorWriteMask >> i & 1)) continue;
        VkBlendOp op = i < 3 ? a.colorBlendOp : a.alphaBlendOp;
        float s = s0.c[i] * factor(i < 3 ? a.srcColorBlendFactor : a.srcAlphaBlendFactor, s0, s1, d, i);
        float t = d.c[i] * factor(i < 3 ? a.dstColorBlendFactor : a.dstAlphaBlendFactor, s0, s1, d, i);
        r.c[i] = op == VK_BLEND_OP_ADD ? s + t : op == VK_BLEND_OP_MIN ? std::min(s0.c[i], d.c[i]) : NAN;
    }
    return r;
}
/* What the rewritten shader puts into output 0. */
static V output(DualPass p, const V& s0, const V& s1) {
    if (p == DualPass::Second) return s1;
    if (p == DualPass::ColorSecondAlpha) return {s0.c[0], s0.c[1], s0.c[2], s1.c[3]};
    if (p == DualPass::Alpha) return {s0.c[3], s0.c[3], s0.c[3], s0.c[3]};
    return s0;
}
static void same(A a, unsigned first, unsigned second) {
    A p[2][8];
    CHECK(split_dual_source(a, p));
    CHECK(unsigned(dual_pass_of(p[0])) == first && unsigned(dual_pass_of(p[1])) == second);
    const V s0{{.3f, .1f, 2.5f, -40.f}}, s1{{.5f, .9f, .25f, .75f}}, d{{4.f, .2f, .6f, -30.f}};
    V want = blend(a, s0, s1, d), got = d;
    for (int i = 0; i < 2; ++i) {
        for (auto f : {p[i][0].srcColorBlendFactor, p[i][0].dstColorBlendFactor, p[i][0].srcAlphaBlendFactor, p[i][0].dstAlphaBlendFactor}) CHECK(f < 15);
        got = blend(p[i][0], output(dual_pass_of(p[i]), s0, s1), V{{NAN, NAN, NAN, NAN}}, got);
    }
    for (int i = 0; i < 4; ++i) CHECK(std::fabs(want.c[i] - got.c[i]) < 1e-4f);
}

// Evaluate the actual new instructions, separately from the D3D blend reference.
static void tile_numeric(A a, const std::vector<uint32_t>& shader) {
    for (bool unorm : {false,true}) for (unsigned mask : {0, 1, 7, 8, 13, 15}) {
        a.colorWriteMask = mask;
        A state[8] = {a}, warm[8] = {a};
        CHECK(tile_dual_source(a, state) == bool(mask));
        if (!mask) continue;
        CHECK(tile_dual_source(warm[0], warm) && !memcmp(state, warm, sizeof state));
        CHECK(!state[0].blendEnable && state[0].colorWriteMask == mask);
        auto code = shader;
        CHECK(select_dual_pass(code,dual_pass_of(state),unorm));
        V d{{.75f,.5f,.2f,.8f}};
        for (float weight : {.25f, .8f, -1.f, 2.f}) {
            V a0{{.3f,-.2f,1.3f,.4f}}, b{{.6f,1.2f,-.5f,weight}};
            std::vector<V> v(code[3]);
            v[8]=a0; v[9]=b;
            for (size_t i=5; i<code.size(); i+=code[i]>>16) {
                auto w=&code[i];
                unsigned op=w[0]&65535;
                if (op==62) { v[w[1]]=v[w[2]]; continue; }
                if (op==43) memcpy(&v[w[2]].c[0], &w[3], 4);
                if (op==61) v[w[2]]=v[w[3]];
                if (op==4160) v[w[2]]=d;
                for (int j=0;j<4;++j) {
                    if (op==44) v[w[2]].c[j]=v[w[3+j]].c[0];
                    if (op==79) v[w[2]].c[j]=v[w[3+w[5+j]/4]].c[w[5+j]%4];
                    if (op==12) {
                        float x=v[w[5]].c[j], y=v[w[6]].c[j];
                        v[w[2]].c[j]=w[4]==37 ? std::min(x,y) : std::clamp(x,y,v[w[7]].c[j]);
                    }
                    if (op==129 || op==131 || op==133) {
                        float x=v[w[3]].c[j], y=v[w[4]].c[j];
                        v[w[2]].c[j]=op==129 ? x+y : op==131 ? x-y : x*y;
                    }
                }
            }
            auto sat=[&](float x) { return unorm ? std::clamp(x,0.f,1.f) : x; };
            for (int i=0;i<4;i++) { a0.c[i]=sat(a0.c[i]); b.c[i]=sat(b.c[i]); }
            V want=blend(a,a0,b,d);
            for (int i=0;i<4;i++) {
                if (mask>>i&1) d.c[i]=sat(v[8].c[i]);
                CHECK(std::fabs(d.c[i]-sat(want.c[i]))<1e-5f);
            }
        }
    }
}

int main(int argc, char** argv) {
    // Each test file contains a warm-list attachment followed by a shader.
    for (int i=1;i<argc;++i) {
        A att[8]={};
        static_assert(sizeof(A)==32);
        FILE* f=fopen(argv[i],"rb"); CHECK(f);
        fseek(f,0,SEEK_END);
        std::vector<uint32_t> code((ftell(f)-sizeof(A))/4);
        rewind(f);
        CHECK(fread(att,sizeof(A),1,f)==1 && fread(code.data(),4,code.size(),f)==code.size());
        fclose(f);
        CHECK(tile_dual_source(att[0],att));
        CHECK(select_dual_pass(code,dual_pass_of(att),strstr(argv[i],".unorm.")!=nullptr));
        f=fopen(argv[i],"wb"); CHECK(f);
        CHECK(fwrite(code.data(),4,code.size(),f)==code.size()); fclose(f);
    }
    if (argc>1) return 0;
    auto S = [](int f) { return VkBlendFactor(f); };
    /* The three states of the game (packaged pipeline list): glass, hair, glass with an alpha factor. */
    same({1, S(1), S(15), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_MIN, 15}, 1, 0);
    same({1, S(17), S(18), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_MIN, 15}, 2, 3);
    same({1, S(1), S(15), VK_BLEND_OP_ADD, S(1), S(18), VK_BLEND_OP_ADD, 15}, 1, 0);
    A p[2][8];
    CHECK(!split_dual_source({1, S(6), S(7), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_ADD, 15}, p));   /* ordinary blending */
    CHECK(!split_dual_source({1, S(17), S(18), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_MIN, 0}, p));  /* depth only */
    CHECK(!split_dual_source({0, S(1), S(15), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_ADD, 15}, p));  /* blending off */
    CHECK(!split_dual_source({1, S(4), S(15), VK_BLEND_OP_ADD, S(1), S(1), VK_BLEND_OP_ADD, 15}, p));  /* reads the changed target */
    A plain[8] = {};
    CHECK(!tile_dual_source({1,S(1),S(15),VK_BLEND_OP_SUBTRACT,S(1),S(1),VK_BLEND_OP_MIN,15},plain));
    CHECK(!tile_dual_source({1,S(1),S(15),VK_BLEND_OP_ADD,S(1),S(1),VK_BLEND_OP_ADD,15},plain));
    CHECK(dual_pass_of(plain) == DualPass::None);

    /* main() { ps_main(); return; } with o0 = %8, o1 = %9; ps_main has a return of its own. */
    auto op = [](unsigned n, unsigned code) { return n << 16 | code; };
    const std::vector<uint32_t> shader = {0x07230203, 0x10600, 0, 20, 0,
        op(7, 15), 4, 10, 0x6e69616d, 0, 8, 9,
        op(4, 71), 8, 30, 0, op(4, 71), 9, 30, 1,
        op(2, 19), 1, op(3, 33), 2, 1, op(3, 22), 3, 32, op(4, 23), 4, 3, 4, op(4, 32), 5, 3, 4,
        op(4, 59), 5, 8, 3, op(4, 59), 5, 9, 3,
        op(5, 54), 1, 11, 0, 2, op(2, 248), 12, op(1, 253), op(1, 56),
        op(5, 54), 1, 10, 0, 2, op(2, 248), 13, op(4, 57), 1, 14, 11, op(1, 253), op(1, 56)};
    auto tile_shader = shader;
    tile_shader.insert(tile_shader.begin()+5, {op(2,17),1,op(6,11),15,0x4c534c47,0x6474732e,0x3035342e,0});
    tile_numeric({1,S(1),S(15),VK_BLEND_OP_ADD,S(1),S(1),VK_BLEND_OP_MIN,15}, tile_shader);
    tile_numeric({1,S(17),S(18),VK_BLEND_OP_ADD,S(1),S(1),VK_BLEND_OP_MIN,15}, tile_shader);
    tile_numeric({1,S(1),S(15),VK_BLEND_OP_ADD,S(1),S(18),VK_BLEND_OP_ADD,15}, tile_shader);
    for (unsigned pass = 1; pass <= 3; ++pass) {
        auto code = shader;
        CHECK(select_dual_pass(code, DualPass(pass)));
        CHECK(code.size() == shader.size() + 4 + 4 + 9 + 3 && code[3] == 23);
        const uint32_t* w = &code[shader.size() - 2];   /* in place of main's OpReturn */
        const uint32_t lanes[3][4] = {{4, 5, 6, 7}, {0, 1, 2, 7}, {3, 3, 3, 3}};
        CHECK(w[0] == op(4, 61) && w[1] == 4 && w[2] == 20 && w[3] == 8 && w[4] == op(4, 61) && w[6] == 21 && w[7] == 9);
        CHECK(w[8] == op(9, 79) && w[10] == 22 && w[11] == 20 && w[12] == 21 && !memcmp(w + 13, lanes[pass - 1], 16));
        CHECK(w[17] == op(3, 62) && w[18] == 8 && w[19] == 22 && w[20] == op(1, 253));
    }
    auto code = shader;
    code[19] = 2;   /* no output at location 1 */
    CHECK(!select_dual_pass(code, DualPass::Second));
    code = shader;
    code.resize(code.size() - 4);
    code.back() = op(9, 57);   /* cut in the middle of an instruction */
    CHECK(!select_dual_pass(code, DualPass::Second));
}
'''


@pytest.fixture(scope="module")
def dual_exe(tmp_path_factory):
    tmp_path = tmp_path_factory.mktemp("dual")
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    source, exe = tmp_path / 'dual.cpp', tmp_path / 'dual.exe'
    source.write_text(SOURCE, encoding='utf-8')
    subprocess.run([zig, 'c++', '-std=c++20', '-O1', '-I' + str(ROOT), str(source), '-o', str(exe)], check=True)
    return exe


def test_dual_source_equations(dual_exe):
    done = subprocess.run([str(dual_exe)], capture_output=True, text=True)
    assert done.returncode == 0, done.stdout


def test_packaged_tile_modules(dual_exe, tmp_path):
    library = ROOT / "build/shader-offline/rdvk-shaderlib.bin"
    lists = [ROOT / "build/shader-seed/rdvk-pipeline-warm.bin", ROOT / "config/rdvk-pipeline-priority.bin"]
    if not all(p.exists() for p in [library, *lists]):
        pytest.skip("requires private shader library and pipeline lists")
    sys.path.insert(0, str(ROOT / "tools"))
    import build_shaderlib
    sys.path.pop(0)
    val = shutil.which("spirv-val")
    if not val:
        pytest.skip("requires spirv-val with SPV_EXT_shader_tile_image on PATH (NDK 27 tools predate it)")
    cases = set()
    for path in lists:
        data, pos = path.read_bytes(), 0
        while pos < len(data):
            magic, size, _ = struct.unpack_from("<IIQ", data, pos)
            assert magic == 0x4D575052
            start = pos + 16
            pos = start + size
            if data[start:start + 4] == b"RDCS":   # a compute recipe
                continue
            # warm_serialize: shader hashes, graphics key, variable-size vertex input, blend
            ps, = struct.unpack_from("<Q", data, start + 32)
            rt, = struct.unpack_from("<I", data, start + 56)
            count, samples = struct.unpack_from("<II", data, start + 92)
            p = start + 132 + 20 * struct.unpack_from("<I", data, start + 128)[0]
            p += 4 + 12 * struct.unpack_from("<I", data, p)[0]
            has, a2c, *a = struct.unpack_from("<10I", data, p)
            if has and a[0] and any(15 <= a[j] <= 18 for j in (1, 2, 4, 5)):
                assert (count, samples, a2c, rt) == (1, 1, 0, 97)
                if a[7]:  # no rewrite for a depth-only draw
                    cases.add((f"{ps:016x}", tuple(a)))
    records = build_shaderlib.library_records(library)
    files = []
    assert cases
    for key, att in sorted(cases):
        assert (4, key) in records
        for align in build_shaderlib.ALIGNMENTS:
            if (align, key) not in records: continue
            payload = records[align, key][-1]
            code = payload[-build_shaderlib.spirv_size(payload):]
            f = tmp_path / f"{key}-{align}-{len(files)}.spv"
            f.write_bytes(struct.pack("<8I", *att) + code)
            files.append(f)
        # Also validate one normalized-target module per equation.
        normalized = tmp_path / ("-".join(map(str, att)) + ".unorm.spv")
        if not normalized.exists():
            shutil.copyfile(files[-1], normalized)
            files.append(normalized)
    for i in range(0, len(files), 64):
        subprocess.run([dual_exe, *files[i:i+64]], check=True)

    def validate(f):
        subprocess.run([val, "--target-env", "vulkan1.3", f], check=True)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        list(pool.map(validate, files))


def test_every_draw_call_has_its_second_half():
    context = (ROOT / 'android/vulkan/lib/context.cpp').read_text(encoding='utf-8')
    for call in ('void Context::draw(', 'void Context::draw_indexed(', 'void Context::draw_indirect('):
        body = context[context.index(call):]
        assert 'dual_draw([&]' in body[:body.index('\n}\n')], call


def cut(source, start, end):
    at = source.index(start)
    return source[at:source.index(end, at) + len(end)]


SELECTION = r'''
#include <vulkan/vulkan_core.h>
#include <cstdio>
#include <memory>
#include "android/vulkan/lib/dual_source.h"
using namespace rdvk;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
constexpr int PS = 4;
struct Features { bool tile_color = false, dual_src_blend = false; int nodual = 0; USE_TILE };
static struct { Features caps; } gpu; static struct { int nodual = 0; } levers;
struct BlendState { struct { bool AlphaToCoverageEnable = false; } desc; std::unique_ptr<BlendState> tile, split[2]; };
struct Texture { uint32_t samples = 1; }; struct View { VkFormat format = VK_FORMAT_R16G16B16A16_SFLOAT; Texture* texture; }; struct Shader { uint32_t output_mask = 3; };
struct Context {
    BlendState* blend_ = nullptr; View* rtv_[8] = {}; uint32_t rt_count_ = 1; Shader* shader_[5] = {};
    const BlendState* choose(bool& two) {
        SELECT
        two = can_split && !tile;
        return blend;
    }
};
int main() {
    BlendState state; state.tile = std::make_unique<BlendState>(); for (auto& s : state.split) s = std::make_unique<BlendState>();
    BlendState plain; Texture t; View v; v.texture = &t; Shader ps; Context c; c.blend_ = &state; c.rtv_[0] = &v; c.shader_[PS] = &ps; bool two = false;
    enum { GAME, SPLIT, TILE };
    auto form = [&] { const BlendState* b = c.choose(two); return b == state.tile.get() ? TILE : b == state.split[0].get() ? SPLIT : b == c.blend_ ? GAME : -1; };
    auto is = [&](int want) { return form() == want && two == (want == SPLIT); };
    for (int native = 0; native < 2; ++native) for (int feature = 0; feature < 2; ++feature) for (int mode = 0; mode < 4; ++mode) {
        gpu.caps.dual_src_blend = native; gpu.caps.tile_color = feature;
        const int want = mode == 3 && feature ? TILE : native ? (mode == 1 ? SPLIT : GAME) : mode == 2 ? GAME : mode != 1 && feature ? TILE : SPLIT;
        levers.nodual = mode; gpu.caps.nodual = 0; CHECK(is(want));
        levers.nodual = -1; gpu.caps.nodual = mode; CHECK(is(want));      /* before the switches were read */
        levers.nodual = 0;
        if (native) continue;                                            /* a driver without the feature: when the tile form is out, two draws */
        state.desc.AlphaToCoverageEnable = true; CHECK(is(SPLIT)); state.desc.AlphaToCoverageEnable = false;
        t.samples = 4; CHECK(is(SPLIT)); t.samples = 1;
        v.format = VK_FORMAT_B10G11R11_UFLOAT_PACK32; CHECK(is(SPLIT)); v.format = VK_FORMAT_R16G16B16A16_SFLOAT;
        ps.output_mask = 1; CHECK(is(GAME)); ps.output_mask = 3;
        c.rt_count_ = 2; CHECK(is(GAME)); c.rt_count_ = 1;
        c.blend_ = &plain; CHECK(is(GAME)); c.blend_ = nullptr; CHECK(!c.choose(two) && !two); c.blend_ = &state;
    }
}
'''


def test_which_form_a_draw_takes(tmp_path):
    zig = shutil.which('zig')
    headers = ROOT / 'third_party/dxvk/include/vulkan/include'
    if not zig or not (headers / 'vulkan/vulkan_core.h').is_file():
        pytest.skip('zig c++ and the Vulkan headers are required')
    lib = ROOT / 'android/vulkan/lib'
    context = (lib / 'context.cpp').read_text(encoding='utf-8')
    select = cut(context, '    const int mode = levers.nodual < 0', 'const BlendState* blend = tile ? blend_->tile.get() : fallback;')
    use_tile = cut((lib / 'device.h').read_text(encoding='utf-8'), 'bool use_tile(int mode) const {', '\n    }')
    (tmp_path / 't.cpp').write_text(SELECTION.replace('SELECT\n', select + '\n').replace('USE_TILE', use_tile), encoding='utf-8')
    exe = tmp_path / 't.exe'
    subprocess.run([zig, 'c++', '-std=c++20', '-O1', '-I' + str(ROOT), '-I' + str(headers), str(tmp_path / 't.cpp'), '-o', str(exe)], check=True)
    done = subprocess.run([str(exe)], capture_output=True, text=True)
    assert done.returncode == 0, done.stdout
    # A tile pipeline that the driver refuses: the draw takes the fallback of the same choice.
    body = cut(context, 'if (tile && !pipeline && !deferred) {', '\n        }')
    assert 'graphics_pipeline(key, layout, layout_, fallback' in body and 'split = can_split;' in body
