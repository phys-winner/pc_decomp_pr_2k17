#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <cstring>
#include <initializer_list>

namespace rdvk {
// The DXBC compiler decorates each colour output with both Location and Index=0.
// Only those targets count; a fragment input can also have Location=1.
inline bool remap_dual_source(std::vector<uint32_t>& code) {
    constexpr uint32_t decorate = 71, location = 30, index = 32;
    if (code.size() < 5 || code[0] != 0x07230203) return false;
    size_t loc1 = 0, idx1 = 0;
    bool primary = false;
    for (size_t a = 5; a < code.size();) {
        const size_t len = code[a] >> 16;
        if (!len || len > code.size() - a) return false;
        if ((code[a] & 0xffff) == decorate && len == 4 && code[a+2] == index) {
            if (code[a+3] != 0) return false;
            const uint32_t output = code[a+1];
            for (size_t b = 5; b < code.size();) {
                const size_t n = code[b] >> 16;
                if (!n || n > code.size() - b) return false;
                if ((code[b] & 0xffff) == decorate && n == 4 && code[b+1] == output && code[b+2] == location) {
                    if (code[b+3] > 1) return false;
                    if (code[b+3] == 1) {
                        if (loc1) return false;
                        loc1 = b+3;
                        idx1 = a+3;
                    } else primary = true;
                }
                b += n;
            }
        }
        a += len;
    }
    if (!primary || !loc1) return false;
    code[loc1] = 0;
    code[idx1] = 1;
    return true;
}

/* Drivers without dualSrcBlend (ARM's Mali driver among them): a dual-source draw becomes two draws with
 * ordinary blending.  o0 and o1 are the two outputs of the pixel shader, d the target.
 *   Colour factors that read only o1.a:  1. colour alone from (o0.rgb, o1.a)   2. alpha alone from o0.a
 *   A factor that reads o1.rgb:          1. d * factor(o1)                     2. o0 * factor + d
 * The latter can reorder overlapping fragments and round the product in the target format. */
enum class DualPass : uint32_t { None, Second /* out = o1 */, ColorSecondAlpha /* (o0.rgb, o1.a) */, Alpha /* o0.aaaa */,
                                 TileGlass, TileGlassAlpha, TileHair };
inline bool tile_pass(DualPass p) { return p >= DualPass::TileGlass && p <= DualPass::TileHair; }

#ifdef VK_VERSION_1_3
enum class TileFormat { Unsupported, Float, Unorm };
inline TileFormat tile_format(VkFormat format) {
    switch (format) {
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32B32A32_SFLOAT:
        return TileFormat::Float;
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB: case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        return TileFormat::Unorm;
    default: return TileFormat::Unsupported;
    }
}
inline bool tile_target(VkFormat format, uint32_t samples, uint32_t a2c) {
    return samples == 1 && !a2c && tile_format(format) != TileFormat::Unsupported;
}
#endif

/* The pass travels with the blend state: in slot 7, which a one-target pipeline never hands to Vulkan. The
 * pipeline key, the async jobs and the warm list then carry it without fields of their own. */
constexpr uint32_t DUAL_PASS_MARK = 0x4C415544u;   /* "DUAL" */
template <class Attachment> DualPass dual_pass_of(const Attachment* attachments) {
    return uint32_t(attachments[7].srcColorBlendFactor) == DUAL_PASS_MARK ? DualPass(uint32_t(attachments[7].blendEnable)) : DualPass::None;
}

#ifdef VK_VERSION_1_0
/* Translate the original factors before the no-dual fallback replaces SRC1. Slot 0
 * retains just the hardware write mask, slot 7 distinguishes the three equations. */
inline bool tile_dual_source(const VkPipelineColorBlendAttachmentState& a, VkPipelineColorBlendAttachmentState (&out)[8]) {
    if (!a.blendEnable || !a.colorWriteMask || a.colorBlendOp != VK_BLEND_OP_ADD) return false;
    DualPass pass;
    if (a.srcColorBlendFactor == VK_BLEND_FACTOR_ONE && a.dstColorBlendFactor == VK_BLEND_FACTOR_SRC1_COLOR) {
        if (a.alphaBlendOp == VK_BLEND_OP_MIN) pass = DualPass::TileGlass;
        else if (a.alphaBlendOp == VK_BLEND_OP_ADD && a.srcAlphaBlendFactor == VK_BLEND_FACTOR_ONE &&
                 a.dstAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA) pass = DualPass::TileGlassAlpha;
        else return false;
    } else if (a.srcColorBlendFactor == VK_BLEND_FACTOR_SRC1_ALPHA &&
               a.dstColorBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA && a.alphaBlendOp == VK_BLEND_OP_MIN)
        pass = DualPass::TileHair;
    else return false;
    const auto mask = a.colorWriteMask;
    for (auto& slot : out) slot = {};
    out[0].colorWriteMask = mask;
    out[7].blendEnable = uint32_t(pass);
    out[7].srcColorBlendFactor = VkBlendFactor(DUAL_PASS_MARK);
    return true;
}

/* The blend states of the two draws; false: `a` has no such form (or needs none). */
inline bool split_dual_source(const VkPipelineColorBlendAttachmentState& a, VkPipelineColorBlendAttachmentState (&out)[2][8]) {
    auto second = [](VkBlendFactor f) { return f >= VK_BLEND_FACTOR_SRC1_COLOR && f <= VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA; };
    auto single = [](VkBlendFactor f) {
        switch (f) {
        case VK_BLEND_FACTOR_SRC1_COLOR: return VK_BLEND_FACTOR_SRC_COLOR;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case VK_BLEND_FACTOR_SRC1_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
        case VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        default: return f;
        }
    };
    const bool color2 = second(a.srcColorBlendFactor) || second(a.dstColorBlendFactor);
    const bool alpha2 = second(a.srcAlphaBlendFactor) || second(a.dstAlphaBlendFactor);
    if (!a.blendEnable || (!color2 && !alpha2) || !a.colorWriteMask) return false;
    VkPipelineColorBlendAttachmentState first = a, last = a;
    DualPass kinds[2];
    auto scalar = [&](VkBlendFactor f) {
        return f == VK_BLEND_FACTOR_SRC1_ALPHA || f == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA || f == VK_BLEND_FACTOR_ZERO || f == VK_BLEND_FACTOR_ONE;
    };
    if (!alpha2 && scalar(a.srcColorBlendFactor) && scalar(a.dstColorBlendFactor)) {
        first.srcColorBlendFactor = single(a.srcColorBlendFactor);
        first.dstColorBlendFactor = single(a.dstColorBlendFactor);
        first.colorWriteMask = a.colorWriteMask & 7;
        last.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        last.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        last.colorBlendOp = VK_BLEND_OP_ADD;
        last.colorWriteMask = a.colorWriteMask & VK_COLOR_COMPONENT_A_BIT;
        kinds[0] = DualPass::ColorSecondAlpha; kinds[1] = DualPass::Alpha;
    } else {
        /* The last draw reads a changed target, so its own factors must not. */
        auto plain = [](VkBlendFactor f) {
            return f == VK_BLEND_FACTOR_ZERO || f == VK_BLEND_FACTOR_ONE || f == VK_BLEND_FACTOR_SRC_COLOR || f == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR ||
                   f == VK_BLEND_FACTOR_SRC_ALPHA || f == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        };
        if ((color2 && (a.colorBlendOp != VK_BLEND_OP_ADD || !plain(a.srcColorBlendFactor) || !second(a.dstColorBlendFactor))) ||
            (alpha2 && (a.alphaBlendOp != VK_BLEND_OP_ADD || !plain(a.srcAlphaBlendFactor) || !second(a.dstAlphaBlendFactor)))) return false;
        first.colorWriteMask = a.colorWriteMask & ((color2 ? 7 : 0) | (alpha2 ? 8 : 0));
        first.srcColorBlendFactor = first.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        first.dstColorBlendFactor = color2 ? single(a.dstColorBlendFactor) : VK_BLEND_FACTOR_ONE;
        first.dstAlphaBlendFactor = alpha2 ? single(a.dstAlphaBlendFactor) : VK_BLEND_FACTOR_ONE;
        first.colorBlendOp = first.alphaBlendOp = VK_BLEND_OP_ADD;
        if (color2) last.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        if (alpha2) last.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        kinds[0] = DualPass::Second; kinds[1] = DualPass::None;
    }
    for (int p = 0; p < 2; ++p) {
        for (auto& slot : out[p]) slot = VkPipelineColorBlendAttachmentState{};
        out[p][0] = p ? last : first;
        out[p][7].blendEnable = uint32_t(kinds[p]);
        out[p][7].srcColorBlendFactor = VkBlendFactor(DUAL_PASS_MARK);
    }
    return true;
}
#endif

/* SPV_EXT_shader_tile_image. The offline modules are SPIR-V 1.6 with a single
 * fragment entry point. Color reads are coherent by default. Keep all execution
 * modes, including EarlyFragmentTests (only depth/stencil reads restrict it). */
inline bool tile_epilogue(std::vector<uint32_t>& code, DualPass pass, bool unorm, size_t end,
                          const uint32_t out[2], uint32_t v4) {
    if (code[1] < 0x10400 || code[1] > 0x10600) return false; // global variables in the entry interface
    size_t caps = 5, entry = 0, decor = 0, funcs = 0;
    uint32_t glsl = 0, fp = 0, component = 0;
    for (size_t i = 5; i < code.size();) {
        const auto* w = &code[i];
        const size_t n = w[0] >> 16;
        switch (w[0] & 65535) {
        case 17: caps = i + n; break;
        case 11: if (n == 6 && !memcmp(w + 2, "GLSL.std.450", 13)) glsl = w[1]; break;
        case 15: if (entry || n >= 65535) return false; entry = i; break;
        case 16: if (n >= 3 && w[2] == 4169) return false; break; // NonCoherentColorAttachmentReadEXT
        case 71: if (!decor) decor = i; break;
        case 22: if (n == 3 && w[2] == 32) fp = w[1]; break;
        case 23: if (n == 4 && w[1] == v4) component = w[2]; break;
        case 54: if (!funcs) funcs = i; break;
        }
        i += n;
    }
    if (!glsl || !fp || component != fp || !(caps < entry && entry < decor && decor < funcs && funcs < end)) return false;

    uint32_t next = code[3];
    const uint32_t image = next++, ptr = next++, tile = next++;
    std::vector<uint32_t> decl = {
        9u << 16 | 25, image, fp, 4173, 0, 0, 0, 2, 0, // TileImageDataEXT, single sample, Unknown
        4u << 16 | 32, ptr, 4172, image,               // TileImageEXT
        4u << 16 | 59, ptr, tile, 4172
    };
    auto constant = [&](uint32_t bits) {
        const auto scalar = next++, vec = next++;
        decl.insert(decl.end(), {4u << 16 | 43, fp, scalar, bits, 7u << 16 | 44, v4, vec, scalar, scalar, scalar, scalar});
        return vec;
    };
    std::vector<uint32_t> body;
    auto emit = [&](uint32_t op, std::initializer_list<uint32_t> args, uint32_t type = 0) {
        const auto id = next++;
        body.insert(body.end(), {uint32_t(3 + args.size()) << 16 | op, type ? type : v4, id});
        body.insert(body.end(), args);
        return id;
    };
    const auto loaded = emit(61, {tile}, image);
    const auto d = emit(4160, {loaded}); // OpColorAttachmentReadEXT, implicit sample 0
    auto a = emit(61, {out[0]});
    auto b = emit(61, {out[1]});
    const auto one = unorm || pass != DualPass::TileGlass ? constant(0x3f800000) : 0u;
    if (unorm) {
        // Normalized destination is already in range. Work in linear space
        // (including sRGB views), with a single conversion on attachment write.
        const auto zero = constant(0);
        a = emit(12, {glsl, 43, a, zero, one}); // FClamp
        b = emit(12, {glsl, 43, b, zero, one});
    }
    auto src = a, factor = b;
    if (pass == DualPass::TileHair) {
        const auto weight = emit(79, {b, b, 3, 3, 3, 3});
        src = emit(133, {a, weight}); // FMul
        factor = emit(131, {one, weight}); // FSub
    } else if (pass == DualPass::TileGlassAlpha) {
        const auto inv = emit(131, {one, b});
        factor = emit(79, {b, inv, 0, 1, 2, 7});
    }
    const auto dst = emit(133, {d, factor});
    auto result = emit(129, {src, dst}); // FAdd
    if (pass != DualPass::TileGlassAlpha) {
        const auto minimum = emit(12, {glsl, 37, a, d}); // FMin ignores blend factors
        result = emit(79, {result, minimum, 0, 1, 2, 7});
    }
    body.insert(body.end(), {3u << 16 | 62, out[0], result});

    // Insert back to front so all offsets refer to the unmodified module.
    code[3] = next;
    code.insert(code.begin() + end, body.begin(), body.end());
    code.insert(code.begin() + funcs, decl.begin(), decl.end());
    code.insert(code.begin() + decor, {4u << 16 | 71, tile, 30, 0}); // Location 0
    const auto after = entry + (code[entry] >> 16);
    code[entry] += 1u << 16;
    code.insert(code.begin() + after, tile);
    const char name[] = "SPV_EXT_shader_tile_image";
    uint32_t ext[3 + (sizeof name + 3) / 4] = {2u << 16 | 17, 4166}; // TileImageColorReadAccessEXT
    ext[2] = uint32_t(sizeof(ext) / 4 - 2) << 16 | 10;
    memcpy(ext + 3, name, sizeof name);
    code.insert(code.begin() + caps, ext, ext + sizeof(ext) / 4);
    return true;
}

/* Rewrites output 0 at the end of the entry point; false when the shader lacks two four-component outputs. */
inline bool select_dual_pass(std::vector<uint32_t>& code, DualPass pass, bool unorm = false) {
    if (pass == DualPass::None) return true;
    if (code.size() < 5 || code[0] != 0x07230203) return false;
    uint32_t main = 0, out[2] = {}, type[2] = {}, pointee[2] = {}, function = 0;
    size_t end = 0, returns = 0;
    auto each = [&](auto visit) {
        for (size_t at = 5; at < code.size();) {
            const size_t words = code[at] >> 16;
            if (!words || words > code.size() - at) return false;
            visit(code[at] & 0xffff, &code[at], words, at);
            at += words;
        }
        return true;
    };
    std::vector<uint32_t> located[2];
    if (!each([&](uint32_t op, const uint32_t* w, size_t n, size_t) {
            if (op == 15 && n > 3 && w[1] == 4) main = w[2];                               /* OpEntryPoint Fragment */
            if (op == 71 && n == 4 && w[2] == 30 && w[3] < 2) located[w[3]].push_back(w[1]);   /* OpDecorate Location */
        })) return false;
    each([&](uint32_t op, const uint32_t* w, size_t n, size_t at) {
        if (op == 59 && n >= 4 && w[3] == 3)                                               /* OpVariable Output */
            for (int i = 0; i < 2; ++i)
                for (uint32_t id : located[i]) if (id == w[2]) { out[i] = w[2]; type[i] = w[1]; }
        if (op == 54 && n >= 3) function = w[2];                                          /* OpFunction */
        if (op == 253 && function == main) { end = at; ++returns; }                       /* OpReturn */
    });
    if (!main || !out[0] || !out[1] || !end) return false;
    uint32_t components[2] = {};
    each([&](uint32_t op, const uint32_t* w, size_t n, size_t) {
        if (op == 32 && n == 4) for (int i = 0; i < 2; ++i) if (w[1] == type[i]) pointee[i] = w[3];   /* OpTypePointer */
    });
    each([&](uint32_t op, const uint32_t* w, size_t n, size_t) {
        if (op == 23 && n == 4) for (int i = 0; i < 2; ++i) if (w[1] == pointee[i]) components[i] = w[3];   /* OpTypeVector */
    });
    if (components[0] != 4 || components[1] != 4 || pointee[0] != pointee[1]) return false;
    if (tile_pass(pass)) return returns == 1 && tile_epilogue(code, pass, unorm, end, out, pointee[0]);
    const uint32_t v4 = pointee[0], a = code[3], b = a + 1, c = a + 2;
    code[3] += 3;
    std::vector<uint32_t> add;
    auto load = [&](uint32_t id, uint32_t from) { add.insert(add.end(), {4u << 16 | 61, v4, id, from}); };
    auto shuffle = [&](uint32_t x, uint32_t y, uint32_t z, uint32_t w) { add.insert(add.end(), {9u << 16 | 79, v4, c, a, b, x, y, z, w}); };
    load(a, out[0]);
    load(b, out[1]);
    if (pass == DualPass::Second) shuffle(4, 5, 6, 7);
    else if (pass == DualPass::ColorSecondAlpha) shuffle(0, 1, 2, 7);
    else shuffle(3, 3, 3, 3);
    add.insert(add.end(), {3u << 16 | 62, out[0], c});
    code.insert(code.begin() + std::ptrdiff_t(end), add.begin(), add.end());
    return true;
}
} // namespace rdvk
