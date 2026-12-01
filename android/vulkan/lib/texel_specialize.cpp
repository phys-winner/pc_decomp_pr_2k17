#include "texel_specialize.h"
#include "rdvk_texel_fragments.h"
#include <spirv/unified1/spirv.hpp>
#include <algorithm>
#include <map>
#include <unordered_map>

namespace rdvk::texel {
namespace {
using Words = std::vector<uint32_t>;
using namespace spv;
void emit(Words& dst, Op op, std::initializer_list<uint32_t> operands) {
    dst.push_back((uint32_t(operands.size() + 1) << 16) | op);
    dst.insert(dst.end(), operands);
}
bool shared_type(Op op) {
    // Aggregate types may carry different Block/stride/member decorations.
    return (op >= OpTypeVoid && op <= OpTypeSampler) || op == OpTypePointer || op == OpTypeFunction;
}
struct Accessor {
    uint32_t function = 0, u32 = 0, vec = 0, local_uint = 0, local_vec = 0;
};
struct Resource {
    Slot slot;
    // The DXBC translator assigns one coherence scope per UAV declaration.
    uint32_t read_flags = 0, read_scope = 0, write_flags = 0, write_scope = 0;
    uint32_t var = 0;
    bool declared = false, written = false;
    Accessor fetch, put;
    std::vector<Resource> pages;
};

class Module {
  public:
    explicit Module(const Words& input) : base(input), next(input.at(3)) {}
    bool run(const std::vector<Slot>& slots, Words& result);

  private:
    const Words& base;
    uint32_t next;
    Words imports, annotations, globals, helpers, body, extra_vars;
    std::map<Words, uint32_t> shared;
    std::map<uint32_t, uint32_t> constants;
    std::unordered_map<uint32_t, uint32_t> literals;
    uint32_t glsl = 0, first_type = 0, first_func = 0;
    uint32_t id() { return next++; }
    uint32_t type(Op op, std::initializer_list<uint32_t> operands) {
        Words key{uint32_t(op)};
        key.insert(key.end(), operands);
        auto [it, added] = shared.emplace(key, next);
        if (added) {
            globals.push_back(((uint32_t(key.size()) + 1) << 16) | op);
            globals.push_back(id());
            globals.insert(globals.end(), key.begin() + 1, key.end());
        }
        return it->second;
    }
    uint32_t constant(uint32_t u32, uint32_t value) {
        auto [it, added] = constants.emplace(value, next);
        if (added)
            emit(globals, OpConstant, {u32, id(), value});
        return it->second;
    }
    uint32_t cast(Words& dst, uint32_t target, uint32_t val) {
        uint32_t out = id();
        emit(dst, OpBitcast, {target, out, val});
        return out;
    }
    bool link(Resource& r, bool write);
    bool link_pages(Resource& r, bool write);
    bool atomic(Resource& r, uint32_t index, const uint32_t* w, uint32_t n);
};

// Each page has a fixed descriptor binding. Divergent shader indices work without
// descriptor indexing features; only views larger than maxStorageBufferRange page.
bool Module::link_pages(Resource& r, bool write) {
    for (Resource& page : r.pages)
        if (!link(page, write))
            return false;
    Accessor& a = write ? r.put : r.fetch;
    a = write ? r.pages[0].put : r.pages[0].fetch;
    a.function = id();
    uint32_t ret = write ? type(OpTypeVoid, {}) : a.vec;
    uint32_t signature =
        write ? type(OpTypeFunction, {ret, a.local_uint, a.local_vec}) : type(OpTypeFunction, {ret, a.local_uint});
    uint32_t arg = id(), value = id(), local = id(), idx = id(), page = id(), within = id(), done = id();
    emit(helpers, OpFunction, {ret, a.function, 0, signature});
    emit(helpers, OpFunctionParameter, {a.local_uint, arg});
    if (write)
        emit(helpers, OpFunctionParameter, {a.local_vec, value});
    emit(helpers, OpLabel, {id()});
    emit(helpers, OpVariable, {a.local_uint, local, StorageClassFunction});
    emit(helpers, OpLoad, {a.u32, idx, arg});
    uint32_t size = constant(a.u32, r.slot.page_elements);
    emit(helpers, OpUDiv, {a.u32, page, idx, size});
    emit(helpers, OpUMod, {a.u32, within, idx, size});
    emit(helpers, OpStore, {local, within});
    emit(helpers, OpSelectionMerge, {done, 0});
    Words labels;
    helpers.insert(helpers.end(), {(uint32_t(3 + 2 * r.pages.size()) << 16) | OpSwitch, page, done});
    for (size_t i = 0; i < r.pages.size(); ++i) {
        labels.push_back(id());
        helpers.insert(helpers.end(), {uint32_t(i), labels.back()});
    }
    for (size_t i = 0; i < r.pages.size(); ++i) {
        emit(helpers, OpLabel, {labels[i]});
        uint32_t out = id();
        if (write) {
            emit(helpers, OpFunctionCall, {ret, out, r.pages[i].put.function, local, value});
            emit(helpers, OpReturn, {});
        } else {
            emit(helpers, OpFunctionCall, {ret, out, r.pages[i].fetch.function, local});
            emit(helpers, OpReturnValue, {out});
        }
    }
    emit(helpers, OpLabel, {done});
    if (write)
        emit(helpers, OpReturn, {});
    else {
        uint32_t zero = id();
        emit(globals, OpConstantNull, {a.vec, zero});
        emit(helpers, OpReturnValue, {zero});
    }
    emit(helpers, OpFunctionEnd, {});
    return true;
}

bool Module::link(Resource& r, bool write) {
    Accessor& a = write ? r.put : r.fetch;
    if (a.function)
        return true;
    if (!r.pages.empty())
        return link_pages(r, write);
    if (r.slot.format >= sizeof(offsets) / sizeof(*offsets) || !offsets[r.slot.format][write])
        return false;
    const uint32_t* h = fragments + offsets[r.slot.format][write];
    Words ids(h[0]);
    for (uint32_t& v : ids)
        v = id();
    ids[h[2]] = r.var;
    const uint32_t* start = h + 10;
    const uint32_t* end = start + h[9];
    auto relocate = [&](const uint32_t* w, uint32_t mask) {
        Words copy(w, w + (w[0] >> 16));
        for (size_t i = 1; i < copy.size(); ++i)
            if (mask & (1u << i))
                copy[i] = ids[copy[i]];
        return copy;
    };
    std::unordered_map<uint32_t, bool> word_pointers;
    bool in_function = false;
    for (const uint32_t* p = start; p < end;) {
        uint32_t mask = *p++;
        const uint32_t* w = p;
        p += w[0] >> 16;
        Op op = Op(w[0] & 65535);
        if (op == OpDecorate || op == OpMemberDecorate)
            continue;
        if (op == OpExtInstImport) {
            if (!glsl) {
                glsl = ids[w[1]];
                Words import = relocate(w, mask);
                imports.insert(imports.end(), import.begin(), import.end());
            }
            ids[w[1]] = glsl;
            continue;
        }
        Words copy = relocate(w, mask);
        if (op == OpAccessChain && w[3] == h[2])
            word_pointers[w[2]] = true;
        const bool load = op == OpLoad && word_pointers.count(w[3]);
        const bool store = op == OpStore && word_pointers.count(w[1]);
        if (load || store) {
            uint32_t flags = load ? r.read_flags : r.write_flags;
            uint32_t scope = load ? r.read_scope : r.write_scope;
            if (flags) {
                copy.push_back(flags);
                if (scope)
                    copy.push_back(scope);
                copy[0] = (uint32_t(copy.size()) << 16) | op;
            }
        }
        // Sub-word elements share a word. Carry the corresponding visibility or
        // availability into the precompiled atomic load / compare-and-swap.
        if (op == OpAtomicLoad && r.read_scope) {
            copy[4] = r.read_scope;
            copy[5] = constant(ids[h[5]], MemorySemanticsUniformMemoryMask | MemorySemanticsAcquireMask |
                                              MemorySemanticsMakeVisibleMask);
        }
        if (op == OpAtomicCompareExchange && r.write_scope) {
            copy[4] = r.write_scope;
            copy[5] = constant(ids[h[5]], MemorySemanticsUniformMemoryMask | MemorySemanticsReleaseMask |
                                              MemorySemanticsMakeAvailableMask);
        }
        if (shared_type(op)) {
            Words key{uint32_t(op)};
            key.insert(key.end(), copy.begin() + 2, copy.end());
            auto [it, added] = shared.emplace(key, copy[1]);
            if (!added) {
                ids[w[1]] = it->second;
                continue;
            }
        }
        if (op == OpSpecConstant && (w[2] == h[3] || w[2] == h[4])) {
            ids[w[2]] = constant(ids[h[5]], w[2] == h[3] ? r.slot.bias : r.slot.count);
            continue;
        }
        if (op == OpVariable && w[2] == h[2]) {
            if (r.declared)
                continue;
            r.declared = true;
        }
        in_function |= op == OpFunction;
        Words& dest = in_function ? helpers : globals;
        dest.insert(dest.end(), copy.begin(), copy.end());
    }
    // Decorations precede their targets in a module. Relocate them after type interning.
    for (const uint32_t* p = start; p < end;) {
        uint32_t mask = *p++;
        const uint32_t* w = p;
        p += w[0] >> 16;
        Op op = Op(w[0] & 65535);
        if (op != OpDecorate && op != OpMemberDecorate)
            continue;
        // A UAV can use both the fetch and the store helper on the same block.
        if (op == OpMemberDecorate && w[3] == DecorationNonWritable)
            continue;
        Words copy = relocate(w, mask);
        annotations.insert(annotations.end(), copy.begin(), copy.end());
    }
    a = {ids[h[1]], ids[h[5]], ids[h[6]], ids[h[7]], ids[h[8]]};
    return true;
}

// Preserve D3D out-of-bounds atomic semantics and the shader's original scope/order.
// Image atomics on D3D typed buffers use one 32-bit integer.
bool Module::atomic(Resource& r, uint32_t index, const uint32_t* w, uint32_t n) {
    Op op = Op(w[0] & 65535);
    if ((r.slot.format != 42 && r.slot.format != 43) || op < OpAtomicExchange || op > OpAtomicXor)
        return false;
    r.written = true;
    auto u = r.fetch.u32;
    uint32_t sem_count = (op == OpAtomicCompareExchange || op == OpAtomicCompareExchangeWeak) ? 2 : 1;
    if (n < 5 + sem_count)
        return false;
    Words sem;
    for (uint32_t i = 0; i < sem_count; ++i) {
        auto it = literals.find(w[5 + i]);
        if (it == literals.end())
            return false;
        uint32_t v = it->second;
        if (v & MemorySemanticsImageMemoryMask)
            v = (v & ~MemorySemanticsImageMemoryMask) | MemorySemanticsUniformMemoryMask;
        sem.push_back(constant(u, v));
    }
    const uint32_t args = n - 5 - sem_count;
    uint32_t ft = args == 0   ? type(OpTypeFunction, {u, u})
                  : args == 1 ? type(OpTypeFunction, {u, u, u})
                              : type(OpTypeFunction, {u, u, u, u});
    uint32_t fn = id(), idx = id(), entry = id(), good = id(), done = id(), zero = constant(u, 0);
    emit(helpers, OpFunction, {u, fn, 0, ft});
    emit(helpers, OpFunctionParameter, {u, idx});
    Words params;
    for (uint32_t i = 0; i < args; ++i) {
        params.push_back(id());
        emit(helpers, OpFunctionParameter, {u, params.back()});
    }
    emit(helpers, OpLabel, {entry});
    uint32_t inside = id();
    emit(helpers, OpULessThan, {type(OpTypeBool, {}), inside, idx, constant(u, r.slot.count)});
    emit(helpers, OpSelectionMerge, {done, 0});
    emit(helpers, OpBranchConditional, {inside, good, done});
    emit(helpers, OpLabel, {good});
    auto access = [&](uint32_t var, uint32_t within) {
        uint32_t word = id(), ptr = id(), val = id();
        emit(helpers, OpIAdd, {u, word, within, constant(u, r.slot.bias / 4)});
        emit(helpers, OpAccessChain, {type(OpTypePointer, {StorageClassStorageBuffer, u}), ptr, var, zero, word});
        helpers.insert(helpers.end(), {(n << 16) | uint32_t(op), u, val, ptr, w[4]});
        helpers.insert(helpers.end(), sem.begin(), sem.end());
        helpers.insert(helpers.end(), params.begin(), params.end());
        return val;
    };
    uint32_t val, from;
    if (r.pages.empty()) {
        val = access(r.var, idx);
        from = good;
    } else {
        uint32_t page = id(), within = id(), size = constant(u, r.slot.page_elements);
        emit(helpers, OpUDiv, {u, page, idx, size});
        emit(helpers, OpUMod, {u, within, idx, size});
        from = id();
        emit(helpers, OpSelectionMerge, {from, 0});
        helpers.insert(helpers.end(), {(uint32_t(3 + 2 * r.pages.size()) << 16) | OpSwitch, page, from});
        Words labels;
        for (size_t i = 0; i < r.pages.size(); ++i) {
            labels.push_back(id());
            helpers.insert(helpers.end(), {uint32_t(i), labels.back()});
        }
        Words phi{zero, good};
        for (size_t i = 0; i < r.pages.size(); ++i) {
            emit(helpers, OpLabel, {labels[i]});
            phi.insert(phi.end(), {access(r.pages[i].var, within), labels[i]});
            emit(helpers, OpBranch, {from});
        }
        emit(helpers, OpLabel, {from});
        val = id();
        helpers.insert(helpers.end(), {(uint32_t(3 + phi.size()) << 16) | OpPhi, u, val});
        helpers.insert(helpers.end(), phi.begin(), phi.end());
    }
    emit(helpers, OpBranch, {done});
    emit(helpers, OpLabel, {done});
    uint32_t merged = id();
    emit(helpers, OpPhi, {u, merged, zero, entry, val, from});
    emit(helpers, OpReturnValue, {merged});
    emit(helpers, OpFunctionEnd, {});
    Words call{((5 + args) << 16) | OpFunctionCall, u, id(), fn, cast(body, u, index)};
    for (uint32_t i = 0; i < args; ++i)
        call.push_back(cast(body, u, w[5 + sem_count + i]));
    body.insert(body.end(), call.begin(), call.end());
    emit(body, OpBitcast, {w[1], w[2], call[2]});
    return true;
}

bool Module::run(const std::vector<Slot>& slots, Words& result) {
    std::map<uint32_t, Resource> resources;
    std::unordered_map<uint32_t, Resource*> vars, images;
    struct AtomicPtr {
        Resource* r;
        uint32_t index;
    };
    std::unordered_map<uint32_t, AtomicPtr> ptrs;
    for (const Slot& slot : slots)
        resources.emplace(slot.binding, Resource{slot});
    for (size_t i = 5; i < base.size();) {
        auto w = &base[i];
        uint32_t n = w[0] >> 16;
        Op op = Op(w[0] & 65535);
        if (!n || n > base.size() - i)
            return false;
        if (op == OpDecorate && w[2] == DecorationBinding) {
            auto it = resources.find(w[3]);
            if (it != resources.end()) {
                it->second.var = w[1];
                vars[w[1]] = &it->second;
            }
        }
        if (op == OpExtInstImport && n >= 6 && w[2] == 0x4c534c47)
            glsl = w[1]; // "GLSL.std.450"
        if (!first_type && op >= OpTypeVoid && op <= OpTypeForwardPointer)
            first_type = uint32_t(i);
        if (op == OpFunction) {
            first_func = uint32_t(i);
            break;
        }
        if (shared_type(op)) {
            Words key{uint32_t(op)};
            key.insert(key.end(), w + 2, w + n);
            shared[key] = w[1];
        }
        if (op == OpConstant && n == 4)
            literals[w[2]] = w[3];
        i += n;
    }
    if (!first_type || !first_func || vars.size() != slots.size())
        return false;
    for (size_t i = first_func; i < base.size();) {
        const uint32_t* w = &base[i];
        uint32_t n = w[0] >> 16;
        if (!n || n > base.size() - i)
            return false;
        i += n;
        Op op = Op(w[0] & 65535);
        if (op == OpLoad && n >= 4 && vars.count(w[3]))
            images[w[2]] = vars[w[3]];
        const bool write = op == OpImageWrite;
        if (!(write || op == OpImageRead || op == OpImageFetch))
            continue;
        uint32_t mask_pos = write ? 4 : 5;
        if (n <= mask_pos)
            continue;
        auto it = images.find(w[write ? 1 : 3]);
        if (it == images.end())
            continue;
        uint32_t flags = w[mask_pos], memory = 0, scope = 0;
        if (flags & ImageOperandsNonPrivateTexelMask)
            memory |= MemoryAccessNonPrivatePointerMask;
        if (flags & ImageOperandsVolatileTexelMask)
            memory |= MemoryAccessVolatileMask;
        if (flags & (ImageOperandsMakeTexelAvailableMask | ImageOperandsMakeTexelVisibleMask)) {
            if (n != mask_pos + 2)
                return false;
            memory |= write ? MemoryAccessMakePointerAvailableMask : MemoryAccessMakePointerVisibleMask;
            scope = w[mask_pos + 1];
        }
        if (write) {
            it->second->write_flags = memory;
            it->second->write_scope = scope;
        } else {
            it->second->read_flags = memory;
            it->second->read_scope = scope;
        }
    }
    // A module may have only stores, atomics or queries. Import the read signature
    // once so every converted binding has a block and the same scalar/vector types.
    for (auto& [binding, r] : resources) {
        if (r.slot.page_elements) {
            for (uint32_t page = 0; page <= (r.slot.count - 1) / r.slot.page_elements; ++page) {
                Slot slot = r.slot;
                slot.binding = r.slot.page_binding(page);
                slot.count = std::min(slot.page_elements, slot.count - page * slot.page_elements);
                slot.page_elements = 0;
                r.pages.push_back(Resource{slot});
                r.pages.back().read_flags = r.read_flags;
                r.pages.back().write_flags = r.write_flags;
                r.pages.back().read_scope = r.read_scope;
                r.pages.back().write_scope = r.write_scope;
                uint32_t var = page ? id() : r.var;
                r.pages.back().var = var;
                if (page) {
                    extra_vars.push_back(var);
                    emit(annotations, OpDecorate, {var, DecorationDescriptorSet, 0});
                    emit(annotations, OpDecorate, {var, DecorationBinding, slot.binding});
                }
            }
        }
        if (!link(r, false))
            return false;
    }
    const Accessor& a = resources.begin()->second.fetch;
    uint32_t local_i = 0, local_v = 0;
    bool entry_label = false;
    for (size_t i = first_func; i < base.size();) {
        auto w = &base[i];
        uint32_t n = w[0] >> 16;
        Op op = Op(w[0] & 65535);
        i += n;
        if (op == OpFunction)
            entry_label = true;
        if (op == OpLabel && entry_label) {
            body.insert(body.end(), w, w + n);
            entry_label = false;
            local_i = id();
            local_v = id();
            emit(body, OpVariable, {a.local_uint, local_i, StorageClassFunction});
            emit(body, OpVariable, {a.local_vec, local_v, StorageClassFunction});
            continue;
        }
        if (op == OpLoad && vars.count(w[3])) {
            images[w[2]] = vars[w[3]];
            continue;
        }
        if (op == OpImageTexelPointer && vars.count(w[3])) {
            ptrs[w[2]] = {vars[w[3]], w[4]};
            continue;
        }
        if (op >= OpAtomicExchange && op <= OpAtomicXor && ptrs.count(w[3])) {
            const auto p = ptrs[w[3]];
            if (!atomic(*p.r, p.index, w, n))
                return false;
            continue;
        }
        if ((op == OpImageFetch || op == OpImageRead || op == OpImageQuerySize) && images.count(w[3])) {
            Resource& r = *images[w[3]];
            if (op == OpImageQuerySize)
                emit(body, OpBitcast, {w[1], w[2], constant(a.u32, r.slot.count)});
            else {
                emit(body, OpStore, {local_i, cast(body, a.u32, w[4])});
                uint32_t value = id();
                emit(body, OpFunctionCall, {a.vec, value, r.fetch.function, local_i});
                emit(body, OpBitcast, {w[1], w[2], value});
            }
            continue;
        }
        if (op == OpImageWrite && images.count(w[1])) {
            Resource& r = *images[w[1]];
            r.written = true;
            if (!link(r, true))
                return false;
            emit(body, OpStore, {local_i, cast(body, a.u32, w[2])});
            emit(body, OpStore, {local_v, cast(body, a.vec, w[3])});
            emit(body, OpFunctionCall, {type(OpTypeVoid, {}), id(), r.put.function, local_i, local_v});
            continue;
        }
        body.insert(body.end(), w, w + n);
    }
    result.assign(base.begin(), base.begin() + 5);
    for (size_t i = 5; i < first_type;) {
        const auto w = &base[i];
        uint32_t n = w[0] >> 16;
        Op op = Op(w[0] & 65535);
        if (op == OpMemoryModel)
            result.insert(result.end(), imports.begin(), imports.end());
        if (op == OpDecorate && vars.count(w[1]) && (w[2] == DecorationNonReadable || w[2] == DecorationNonWritable)) {
            i += n;
            continue;
        }
        const size_t start = result.size();
        result.insert(result.end(), w, w + n);
        if ((w[0] & 65535) == OpEntryPoint && base[1] >= 0x00010400) {
            result[start] += uint32_t(extra_vars.size()) << 16;
            result.insert(result.end(), extra_vars.begin(), extra_vars.end());
        }
        i += n;
    }
    for (const auto& [binding, r] : resources) {
        if (r.written)
            continue;
        if (r.pages.empty())
            emit(annotations, OpDecorate, {r.var, DecorationNonWritable});
        else
            for (const auto& page : r.pages)
                emit(annotations, OpDecorate, {page.var, DecorationNonWritable});
    }
    result.insert(result.end(), annotations.begin(), annotations.end());
    for (size_t i = first_type; i < first_func;) {
        auto w = &base[i];
        uint32_t n = w[0] >> 16;
        Op op = Op(w[0] & 65535);
        if (op != OpVariable || !vars.count(w[2]))
            result.insert(result.end(), w, w + n);
        i += n;
    }
    result.insert(result.end(), globals.begin(), globals.end());
    result.insert(result.end(), helpers.begin(), helpers.end());
    result.insert(result.end(), body.begin(), body.end());
    result[3] = next;
    return true;
}
} // namespace
bool specialize(const std::vector<uint32_t>& base, const std::vector<Slot>& slots, std::vector<uint32_t>& result) {
    return base.size() > 5 && !slots.empty() && Module(base).run(slots, result);
}
} // namespace rdvk::texel
