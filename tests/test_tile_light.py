"""Our builds of the game's tiled light shaders (android/vulkan/shaders/tiled_light.comp and tiled_light_lean.comp,
lib/tile_light.h): built the way that was proved and measured, with the interface of the shader they replace; they give way
when that is unknown."""
import re
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_rdvk  # noqa: E402

LIBRARY = ROOT / 'build/shader-offline/rdvk-shaderlib.bin'
GAME = {0x5217923f7ce510e0: ('kTileLight', 'kTileLightTexel'), 0x2288b5fdd3cc0304: ('kTileLightSkin', 'kTileLightSkinTexel')}
LEAN = {0x5217923f7ce510e0: ('kTileLightLean', 'kTileLightLeanTexel'), 0x2288b5fdd3cc0304: ('kTileLightLeanSkin', 'kTileLightLeanSkinTexel')}
GAME[0x8c98b131ae35f9f5] = ('kTileLightScene', 'kTileLightSceneTexel')
LEAN[0x8c98b131ae35f9f5] = ('kTileLightLeanScene', 'kTileLightLeanSceneTexel')
SAMPLER, SAMPLED_IMAGE, STORAGE_IMAGE, TEXEL_BUFFER, UNIFORM_BUFFER, STORAGE_BUFFER = 0, 2, 3, 4, 6, 7   # VkDescriptorType


def instructions(words):
    at = 5
    while at < len(words):
        yield words[at] & 0xffff, words[at + 1:at + (words[at] >> 16)]
        at += words[at] >> 16


def interface(words):
    """{binding: (descriptor set, descriptor type, image shape)}, local size, storage classes of all variables."""
    types, sets, bindings, blocks, classes, size, found = {}, {}, {}, set(), set(), None, {}
    for op, w in instructions(words):
        if op == 71 and w[1] == 34: sets[w[0]] = w[2]
        if op == 71 and w[1] == 33: bindings[w[0]] = w[2]
        if op == 71 and w[1] == 3: blocks.add(w[0])                      # BufferBlock
        if op == 16 and w[1] == 17: size = tuple(w[2:])                  # LocalSize
        if op in (25, 26, 30, 32): types[w[0]] = (op, w[1:])             # image, sampler, struct, pointer
        if op == 59:
            classes.add(w[2])
            if w[1] not in bindings: continue
            kind, args = types[types[w[0]][1][1]]
            shape = None
            if kind == 26: descriptor = SAMPLER
            elif kind == 25:
                dim, arrayed, multisampled, sampled = args[1], args[3], args[4], args[5]
                descriptor = TEXEL_BUFFER if dim == 5 else SAMPLED_IMAGE if sampled == 1 else STORAGE_IMAGE
                shape = dim, arrayed, multisampled
            else: descriptor = STORAGE_BUFFER if w[2] == 12 else UNIFORM_BUFFER
            found[bindings[w[1]]] = sets[w[1]], descriptor, shape
    return found, size, classes


@pytest.fixture(scope='module')
def modules():
    try:
        tools = build_rdvk.ndk() / 'shader-tools/windows-x86_64'
    except (FileNotFoundError, SystemExit):
        pytest.skip('no Android NDK')
    if not all((tools / exe).is_file() for exe in ('glslc.exe', 'spirv-opt.exe', 'spirv-val.exe')):
        pytest.skip('no NDK shader tools')
    return build_rdvk.tile_light_modules()                               # runs spirv-val


def game_shaders():
    lib = LIBRARY.read_bytes()
    for i in range(struct.unpack_from('<I', lib, 12)[0]):
        align, count, start = struct.unpack_from('<III', lib, 16 + 12 * i)
        for r in range(count):
            key, _, _, at, packed, _ = struct.unpack_from('<QQIIII', lib, start + 32 * r)
            if key not in GAME: continue
            p = zlib.decompress(lib[at:at + packed])
            n, = struct.unpack_from('<I', p, 28)
            table = {b: (t, v) for t, b, v in (struct.unpack_from('<III', p, 32 + 12 * j) for j in range(n))}
            at = 32 + 12 * n
            uniform, = struct.unpack_from('<I', p, at)
            at += 4 + uniform
            words, = struct.unpack_from('<I', p, at)
            yield key, align, table, uniform, list(struct.unpack_from('<%dI' % words, p, at + 4))


def test_modules(modules):
    assert set(modules) == {name for table in (GAME, LEAN) for pair in table.values() for name in pair}
    for name, words in modules.items():
        code = list(instructions(words))
        _, size, classes = interface(words)
        assert size == (8, 8, 1), name
        assert 9 not in classes and 4 not in classes, name + ': push constants or shared memory'
        assert not [1 for op, _ in code if op in (5, 224)], name + ': names or barriers'
        exact = {w[0] for op, w in code if op == 71 and w[1] == 42}
        fused = {w[1] for op, w in code if op == 12 and w[3] == 50}
        assert fused and fused <= exact, name
        assert (17, [9]) not in code and not [w for op, w in code if op == 22 and w[1] != 32], name + ': 16-bit floats'


@pytest.mark.skipif(not LIBRARY.exists(), reason='no offline shader library')
def test_interface_equals_the_games(modules):
    seen = set()
    for key, align, table, uniform, words in game_shaders():
        theirs, size, classes = interface(words)
        flavour = {STORAGE_BUFFER: 0, TEXEL_BUFFER: 1}[table[855][0]]
        ours, our_size, _ = interface(modules[GAME[key][flavour]])
        assert ours == theirs and our_size == size and 9 not in classes, (hex(key), align)
        assert interface(modules[LEAN[key][flavour]])[:2] == (theirs, size)
        views = {(1, 0, 0): 1, (1, 1, 0): 5, (3, 1, 0): 6, (5, 0, 0): 0x7fffffff, None: 0x7fffffff}
        assert {b: (t, views[shape]) for b, (_, t, shape) in ours.items()} == table and not uniform
        assert len(table) == (24 if key == 0x2288b5fdd3cc0304 else 23 if key == 0x8c98b131ae35f9f5 else 22)   # tile_light::module() counts them
        seen.add((key, flavour))
    assert len(seen) == 6


SOURCE = r"""
#include <cstdio>
#include <memory>
#include <vector>
#include "android/vulkan/lib/tile_light.h"
using namespace rdvk;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    auto game = [](unsigned count, unsigned mask, unsigned volumes) {
        Compiled c;
        constexpr unsigned none = 0x7fffffff;
        c.bindings = {{mask, 854, none}, {volumes, 855, none}, {3, 1088, 1}};
        for (unsigned b : {800, 811, 813}) c.bindings.push_back({6, b, none});
        for (unsigned b : {816, 831}) c.bindings.push_back({0, b, none});
        for (unsigned b : {832, 833, 834, 835, 837, 839, 840, 841, 844}) c.bindings.push_back({2, b, 1});
        for (unsigned b : {836, 851, 862}) c.bindings.push_back({2, b, 5});
        for (unsigned b : {849, 850}) c.bindings.push_back({2, b, 6});
        if (count == 23) c.bindings.push_back({2, 845, 1});
        if (count >= 24) c.bindings.push_back({2, 838, 1});
        if (count >= 24) c.bindings.push_back({3, 1089, 1});
        return c;
    };
    using namespace tile_light;
    const auto turnip = [](uint64_t hash, const Compiled& c) { return module(hash, c, 18); };
    CHECK(turnip(kHash, game(22, 4, 7)).data == kTileLight && turnip(kHash, game(22, 4, 4)).data == kTileLightTexel);
    CHECK(turnip(kSkinHash, game(24, 4, 7)).data == kTileLightSkin && turnip(kSkinHash, game(24, 4, 4)).data == kTileLightSkinTexel);
    CHECK(turnip(kHash, game(22, 4, 7)).size == 3 && turnip(kHash, game(22, 4, 7)).variant == std::string("exact"));
    for (uint32_t driver : {18u, 20u}) {
        const auto pick = [&](uint64_t hash, const Compiled& c) { return module(hash, c, driver); };
        CHECK(!pick(kHash, game(22, 4, 6)).size && !pick(kHash, game(22, 7, 7)).size);     /* unknown flavours */
        CHECK(!pick(kHash, game(23, 4, 7)).size && !pick(kSkinHash, game(22, 4, 7)).size); /* another interface */
        CHECK(!pick(1, game(22, 4, 7)).size && pick(1, game(22, 4, 7)).variant == std::string("game"));
        Compiled with_table = game(22, 4, 7); with_table.uniform.push_back(1);
        CHECK(!pick(kHash, with_table).size);
        for (unsigned n : {22, 23, 24}) {
            const auto hash = n == 22 ? kHash : n == 23 ? kSceneHash : kSkinHash;
            const auto good = game(n, 4, 7);
            for (unsigned i = 0; i < n; ++i) {
                auto c = good;
                c.bindings[i].binding = 1090;
                CHECK(!pick(hash, c).size);
                c = good; c.bindings[i].type ^= 1;
                CHECK(!pick(hash, c).size);
                c = good; c.bindings[i].view ^= 1;
                CHECK(!pick(hash, c).size);
                c = good; c.bindings[i] = good.bindings[(i + 1) % n];
                CHECK(!pick(hash, c).size);
            }
        }
    }
    for (uint32_t driver : {9u, 18u, 20u}) {
        CHECK(known(kSceneHash));
        CHECK(module(kSceneHash, game(23, 4, 7), driver).data == (driver == 18 ? nullptr : kTileLightLeanScene));
        CHECK(module(kSceneHash, game(23, 4, 4), driver).data == (driver == 18 ? nullptr : kTileLightLeanSceneTexel));
        CHECK(module(kSceneHash, game(23, 4, 7), 0).data == kTileLightScene && module(kSceneHash, game(23, 4, 4), 0).data == kTileLightSceneTexel);
        CHECK(!module(kSceneHash, game(22, 4, 7), driver).size && !module(kSceneHash, game(24, 4, 7), driver).size);
        auto c = game(23, 4, 7); c.bindings.back().binding = 838; CHECK(!module(kSceneHash, c, driver).size);
        c = game(23, 4, 7); c.uniform.push_back(1); CHECK(!module(kSceneHash, c, driver).size);
        CHECK(!module(kSceneHash, game(23, 4, 6), driver).size && !module(kSceneHash, game(23, 7, 7), driver).size);
    }
    CHECK(!known(1));
    /* both Mali drivers take the lean form: PanVK with a storage buffer, ARM's driver with a texel buffer */
    for (uint32_t driver : {9u, 20u}) {
        CHECK(module(kHash, game(22, 4, 7), driver).data == kTileLightLean && module(kSkinHash, game(24, 4, 7), driver).data == kTileLightLeanSkin);
        CHECK(module(kHash, game(22, 4, 4), driver).data == kTileLightLeanTexel && module(kSkinHash, game(24, 4, 4), driver).data == kTileLightLeanSkinTexel);
        CHECK(module(kHash, game(22, 4, 4), driver).variant == std::string("lean"));
    }
    CHECK(wanted("", 0x5143, 18) && !wanted("", 0x5143, 8) && !wanted("", 0x5143, 0));
    CHECK(wanted("1", 0x5143, 8) && !wanted("invalid", 0x5143, 8));
    CHECK(wanted("", 0x13b5, 20) && wanted("", 0x13b5, 9));                       /* Mali: PanVK and ARM's driver */
    CHECK(!wanted("", 0x1010, 7) && !wanted("", 0x144d, 0));                      /* not measured */
    CHECK(wanted("1", 0x13b5, 9) && !wanted("0", 0x13b5, 20) && !wanted("0", 0x5143, 18)); /* the prop decides */
}
"""


def run_cpp(tmp_path, source):
    zig = shutil.which('zig')
    if not zig: pytest.skip('zig c++ is required')
    (tmp_path / 't.cpp').write_text(source)
    exe = tmp_path / 't.exe'
    subprocess.run([zig, 'c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(tmp_path), '-I', str(ROOT), str(tmp_path / 't.cpp'),
                    '-o', str(exe)], check=True)
    done = subprocess.run([str(exe)], capture_output=True, text=True)
    assert not done.returncode, done.stdout


def test_choice(tmp_path):
    (tmp_path / 'rdvk_tile_light.h').write_text('#pragma once\n#include <cstdint>\nnamespace rdvk {\n' + ''.join(
        f'static const uint32_t {n}[] = {{1,2,3}};\n' for n in build_rdvk.TILE_LIGHT) + '}\n')
    run_cpp(tmp_path, SOURCE)


def test_light_math(tmp_path):
    """Run the actual GLSL accumulation and highlight expressions on CPU vectors.

    Two symmetric unit directions have a known half vector (0,0,1), even at a
    grazing angle where their FP32 dot product rounds to -1. Ignore the final
    image format so clipping/underflow cannot hide a bad intermediate.
    """
    source = r"""
#include <algorithm>
#include <cmath>
#include <cstdio>
using uint = unsigned;
using std::min;
using vec3 = float __attribute__((ext_vector_type(3)));
using vec4 = float __attribute__((ext_vector_type(4)));
float dp3(vec3 a, vec3 b) { return std::fma(a.z,b.z,std::fma(a.y,b.y,a.x*b.x)); }
float inversesqrt(float x) { return 1.f/std::sqrt(x); }
float sat(float x) { return std::fmin(1.f,std::fmax(0.f,x)); }
vec3 splat(float x) { return {x,x,x}; }
vec3 abs(vec3 v) { return {std::abs(v.x),std::abs(v.y),std::abs(v.z)}; }
using std::fmin, std::fmax, std::sqrt;
constexpr float EPS = 1.e-6f;
int main() {
"""
    for file in ('tiled_light.comp', 'tiled_light_lean.comp'):
        text = (ROOT / 'android/vulkan/shaders' / file).read_text()
        counts = text[text.index('const uint probes ='):text.index('mask_base =')]
        for field, var in [('2].w', 'p'), ('3].x', 'a'), ('3].y', 'd')]:
            counts = counts.replace('U(cb0.v[' + field + ')', var)
        face = text[text.index('const vec3 a = abs('):text.index('if (face !=')]
        source += r"""
    {
        for (uint p : {0u, 32u, 255u, ~0u})
        for (uint a : {0u, 32u, 255u, ~0u})
        for (uint d : {0u, 191u, 255u, 257u, ~0u}) {
            COUNTS
            if (probes != min(255u,p) || ambients != min(255ull,0ull+p+a) ||
                all != min(255ull,0ull+p+a+d)) return __LINE__;
        }
        // Adjacent FP32 components tie only after normalization. Y wins the tie.
        const vec3 near = {0x1.48865ap0f,0x1.488658p0f,.9f};
        const vec3 dir = near * inversesqrt(dp3(near,near));
        FACE
        if (face != 3u) return __LINE__;
    }
""".replace('COUNTS', counts).replace('FACE', face)
        start = text.index('const float alpha2 =')
        end = text.index('END_LIGHTS', start)
        brdf = text[start:end]
        # Supply the precomputed material peak for either evaluation order.
        brdf = re.sub(r'const float peak = .*?;', '', brdf)
        diffuse = next(line for line in text.splitlines() if 'diffuse = (amount' in line and 'diffB' in line)
        body = r"""
    for (float z : {1.f, 0x1p-13f}) {
        vec3 N = {0,0,1}, P = {-sqrt(1.f-z*z),0,-z};
        const float invDist = 1, alpha = .001f, k0 = .320400125f, peak = 1;
        const float visV = (z+1.e-5f)*(1-k0)+k0, front = z;
        const vec3 specRoot = splat(.2f), specCol = specRoot*specRoot, amount = splat(1.f);
        for (float size : {0.f, .001f, .008f}) {
            vec3 q = {P.x,0,z}, specular = {}, diffuse = {};
            for (int i = 0; i < 255; ++i) {
                float intensity = i ? .00048f : 1.f;
                vec4 colour = {intensity, 1.e-4f, 1.e5f, i ? 0.f : 1.f};
                const float diffB = 0, diffA = 1, s = 0;
                LIGHT_MATH
            }
            if (!std::isfinite(specular.z) || !std::isfinite(diffuse.z) ||
                std::abs(diffuse.x / z - 1.12192f) > .0001f) return __LINE__;
            // Analytic symmetric reference with the same FP32 rounding of D.
            const float a2 = alpha*alpha, d = (a2-1.f)+1.f, norm = alpha/(alpha+size*.5f);
            const float g = visV * (z*(1-k0)+k0);
            const float fresnel = .04f + .96f*std::pow(1.f-z,5.f);
            const float ref = norm*norm*a2/(d*d*g) * z * fresnel * .25f;
            for (int c = 0; c < 3; ++c) {
                float a = specular[c], b = ref * (c == 0 ? 1.f : c == 1 ? 1.e-4f : 1.e5f);
                if (!std::isfinite(a) || std::abs(a/(1+a)-b/(1+b))*255 > .25f) {
                    printf("line %d, z=%g size=%g channel=%d got=%g expected=%g\n",__LINE__,z,size,c,a,b);
                    return 1;
                }
            }
        }
    }
"""
        expr = diffuse + '\n' + brdf
        expr = re.sub(r'\b(min|max)\(', r'f\1(', expr.replace('vec3(', 'splat('))
        expr = re.sub(r'\b(\d+\.\d+)\b', r'\1f', expr)
        source += body.replace('LIGHT_MATH', expr)
    run_cpp(tmp_path, source + '}\n')


def test_tile_light_fallback(tmp_path):
    lib = ROOT / 'android/vulkan/lib'
    shaders = (lib / 'shaders.cpp').read_text(encoding='utf-8')
    init = shaders[shaders.index('static void init_module(Shader* s, bool cache_only) {'):]
    assert 's->hash == tile_light::kSkinHash && s->override_words.empty()' in init
    assert 'fix_tile_light_count(compiled.spirv' in init and 'tile_light::module(' not in init
    assert 'texel::specialize(words, cs->texel_slots, specialized)' in shaders
    pipeline = (lib / 'pipeline.cpp').read_text(encoding='utf-8')
    start = pipeline.index('static VkPipeline create_compute(')
    compute = pipeline[start:pipeline.index('\n}', pipeline.index('VkPipeline compute_pipeline(', start)) + 2]
    source = r'''
#include <cassert>
#include <cstdint>
#include <mutex>
#include <chrono>
#include <unordered_map>
#include <string>
#include <vector>
using VkResult = int;
using VkPipeline = int;
using VkShaderModule = int;
enum { VK_SUCCESS, VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, VK_PIPELINE_CREATE_DISPATCH_BASE_BIT,
       VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, VK_SHADER_STAGE_COMPUTE_BIT, VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO,
       VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT, VK_ERROR_DEVICE_LOST = -4 };
void vk_check(int r, const char*) { throw r; }   /* the real one reports the loss and ends the process */
constexpr int VK_NULL_HANDLE = 0;
struct Shader { uint64_t hash; int module; const char* name; std::vector<int> texel_slots; };
struct VkPipelineCreationFeedback { int flags; };
struct VkPipelineCreationFeedbackCreateInfo { int type; VkPipelineCreationFeedback* pPipelineCreationFeedback = nullptr;
    unsigned pipelineStageCreationFeedbackCount = 0; VkPipelineCreationFeedback* pPipelineStageCreationFeedbacks = nullptr; };
struct PipelineLayout { int layout; };
struct VkPipelineShaderStageCreateInfo { int type, stage = 0, module = 0; const char* pName = nullptr; };
struct VkComputePipelineCreateInfo { int type; const void* pNext = nullptr; int flags = 0, layout = 0; VkPipelineShaderStageCreateInfo stage{}; };
std::mutex mutex;
std::unordered_map<const Shader*, int> computes;
struct { int device; struct { bool dispatch_base; } caps; } gpu;
int cache, mode, logged, destroyed, tried, original, counted, recorded;
struct { int pipelines_created; } g_ctx;
void pipeline_stat(double, const VkPipelineCreationFeedback&) { ++counted; }
void warm_record_compute(const Shader*) { ++recorded; }
int tile_light_module(const Shader*, int* out) {
    if (mode == 1) return -1;
    if (mode != 4 && mode != 8) *out = 2;
    return 0;
}
struct {
    int vkCreateComputePipelines(int, int, int, VkComputePipelineCreateInfo* info, void*, int* out) {
        /* ARM's r44p1 writes to the stage entry whatever the count says: with none it crashed at the first dispatch (e10). */
        auto* f = static_cast<const VkPipelineCreationFeedbackCreateInfo*>(info->pNext);
        assert(!f || (f->type == VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO && f->pipelineStageCreationFeedbackCount == 1 && f->pPipelineStageCreationFeedbacks));
        if (info->stage.module == 2) {
            ++tried;
            if (mode == 7) { *out = 2; return 5; }   /* VK_INCOMPLETE with a valid pipeline (Mali, seen with graphics) */
            if (mode) return mode == 5 ? -4 : -2;
        } else {
            assert(info->stage.module == 7);
            ++original;
            if (mode == 3) return -3;
            if (mode == 6) return -4;
        }
        *out = info->stage.module;
        return mode == 8 ? 5 : 0;
    }
    void vkDestroyShaderModule(int, int module, void*) { assert(module == 2); ++destroyed; }
} vk;
void log(std::string fmt, int result, uint64_t hash) {
    assert(fmt.find("RDVK_TILE_LIGHT event=fallback") == 0 && hash == 123);
    assert(result == (mode == 1 ? -1 : -2));
    ++logged;
}
void log(const char*, const char*, double, int, size_t) {}   /* a slow compile */
#define diag(...) ((void)0)
''' + compute + r'''
int main() {
    Shader variant{123, 7, "variant", {}};
    PipelineLayout layout{1};
    for (mode = 0; mode <= 4; ++mode) {
        computes.clear();
        logged = destroyed = tried = original = counted = recorded = 0;
        int expected = mode == 0 ? 2 : mode == 3 ? 0 : 7;
        assert(compute_pipeline(&variant, &layout) == expected);
        /* The second call compiles nothing, also when the driver rejects both modules. */
        assert(compute_pipeline(&variant, &layout) == expected);
        assert(logged == (mode >= 1 && mode <= 3));
        assert(tried == (mode != 1 && mode != 4) && destroyed == tried);
        assert(original == (mode != 0));
        assert(counted == 1 && recorded == (mode != 3));
    }
    /* A lost device is no pipeline the driver rejects: it is reported, not remembered. */
    for (mode = 5; mode <= 6; ++mode) {
        computes.clear();
        int reported = 0;
        try { compute_pipeline(&variant, &layout); } catch (int r) { reported = r; }
        assert(reported == -4 && computes.empty());
    }
    /* A positive result with a pipeline is a pipeline: not built again, nothing left behind. */
    for (mode = 7; mode <= 8; ++mode) {
        computes.clear();
        logged = destroyed = tried = original = counted = recorded = 0;
        assert(compute_pipeline(&variant, &layout) == (mode == 7 ? 2 : 7));
        assert(tried + original == 1 && !logged && recorded == 1);
    }
}
'''
    run_cpp(tmp_path, source)


def test_scene_selection_math(tmp_path):
    """Exercise the actual scene gate and visibility helper in both shader sources.

    Include zero depth difference (both selections allowed), the two clip-volume
    overrides, portal blends, and ordered-comparison rejection of NaN products.
    """
    source = r"""
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>
using uint = unsigned;
struct Param { float x; };
Param light_param[256];
#define L(i, k) light_param[i]
#define SCENE_SELECTION
#define LIGHT_PARAM uint i,
uint bitfieldExtract(uint x, int first, int count) { return (x >> first) & ((1u << count) - 1); }
"""
    cases = r"""
    {
        using namespace NS;
        struct Clip { uint ids, cv, info; float expected; };
        const Clip clips[] = {{255, 7, 0, 1}, {2, 2, 0, 1}, {2, 7, 0, 0},
                              {2u | (7u << 16), 7, 0, 1},
                              {2, 7, 8u | (2u << 24) | (3u << 16), .25f},
                              {3, 7, 8u | (2u << 24) | (3u << 16), .75f}};
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        for (float delta : {-1.f, -0.f, 0.f, 1.f, nan, -inf, inf})
        for (float selection : {-1.f, -.5f, -0.f, 0.f, .5f, 1.f, nan, -inf, inf}) {
            scene_delta = delta; light_param[0].x = selection;
            const uint i = 0;
            const bool actual = GATE;
            const bool invalid = std::isnan(delta) || std::isnan(selection) ||
                                 (std::isinf(delta) && selection == 0) ||
                                 (std::isinf(selection) && delta == 0);
            const bool accepted = !invalid && (delta == 0 || selection == 0 || std::signbit(delta) == std::signbit(selection));
            if (actual != accepted) return __LINE__;
            for (const auto& clip : clips) {
                const float expected = selection == 1 || (delta > 0 && selection == 0) ? 1.f : clip.expected;
                const float got = visibility(0, clip.ids, clip.cv, clip.info, .25f);
                if (got != expected) return __LINE__;
            }
        }
    }
"""
    main = 'int main() {\n'
    for ns, file in [('exact', 'tiled_light.comp'), ('lean', 'tiled_light_lean.comp')]:
        text = (ROOT / 'android/vulkan/shaders' / file).read_text()
        helper = text[text.index('float visibility('):text.index('/* YCbCr')]
        gate, = set(re.findall(r'if \(!\((scene_delta \* L\(i, 12u\).x >= 0.0)\)\) continue;', text))
        assert text.count('if (!(' + gate + ')) continue;') == 3
        source += 'namespace ' + ns + ' { float scene_delta;\n' + helper + '}\n'
        main += cases.replace('NS', ns).replace('GATE', gate)
    run_cpp(tmp_path, source + main + '}\n')
