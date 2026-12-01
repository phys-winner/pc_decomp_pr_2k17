#include "dxbc/dxbc_module.h"
#include "../../android/vulkan/lib/input_signature.h"
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace rdvk {
void log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
}
}

namespace fs = std::filesystem;
using namespace dxvk;

uint64_t hash_bytes(const std::vector<char>& data, uint64_t seed) {
    for (unsigned char c : data) seed = (seed ^ c) * 1099511628211ull;
    return seed;
}

bool translate(const fs::path& input, const fs::path& output, const std::string& key, uint32_t alignment) {
    std::ifstream in(input, std::ios::binary | std::ios::ate);
    auto length = in.tellg();
    if (length < 32 || length > UINT32_MAX) throw std::runtime_error("missing or invalid DXBC");
    std::vector<char> data(static_cast<size_t>(length));
    in.seekg(0);
    if (!in.read(data.data(), length)) throw std::runtime_error("DXBC read failed");
    uint64_t hash = hash_bytes(data, 1469598103934665603ull);
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash));
    if (key != hex) throw std::runtime_error("DXBC filename/hash mismatch");

    DxbcReader reader(data.data(), data.size());
    DxbcModule module(reader);
    auto program = module.programInfo();
    // DxbcProgramType order; numbers and names from RDVK Kind and kind_name().
    struct Kind { uint32_t id; const char* name; };
    constexpr Kind kinds[] = {{20,"PixelShader"}, {16,"VertexShader"}, {19,"GeometryShader"},
                              {17,"HullShader"}, {18,"DomainShader"}, {21,"ComputeShader"}};
    if (!program || unsigned(program->type()) >= std::size(kinds))
        throw std::runtime_error("unsupported shader stage");
    auto kind = kinds[unsigned(program->type())];
    if (!alignment) {
        if (kind.id != 16) return false;
        rdvk::InputSignature signature;
        auto reference = module.isgn();
        if (!signature.read(data.data(), data.size()) || !reference.ptr()
            || size_t(reference->end() - reference->begin()) != signature.entries.size())
            throw std::runtime_error("input signature count mismatch");
        size_t i = 0;
        for (const auto& e : *reference.ptr()) {
            const auto& actual = signature.entries[i++];
            auto match = signature.find(e.semanticName.c_str(), e.semanticIndex, e.streamId);
            auto old = reference->find(e.semanticName, e.semanticIndex, e.streamId);
            if (actual.name != e.semanticName || actual.index != e.semanticIndex || actual.stream != e.streamId
                || actual.registerId != e.registerId || !match || match->registerId != old->registerId)
                throw std::runtime_error("input signature entry mismatch");
        }
        return true;
    }
    DxbcModuleInfo info{};
    auto& o = info.options;
    o.useDepthClipWorkaround = false;
    o.supportsClipDistance = false;
    o.supportsCullDistance = false;
    o.supportsTypedUavLoadR32 = true;
    o.supportsRawAccessChains = false;
    o.emulateRobustness2 = false;
    o.zeroInitWorkgroupMemory = true;
    o.invariantPosition = true;
    o.forceVolatileTgsmAccess = false;
    o.disableMsaa = false;
    o.forceSampleRateShading = false;
    o.enableSampleShadingInterlock = false;
    o.minSsboAlignment = alignment;
    DxbcTessInfo tess{64.0f};
    info.tess = &tess;
    info.xfb = nullptr;
    auto shader = module.compile(info, kind.name + std::string("_") + key);
    const auto& ci = shader->info();
    const auto& code = shader->code();
    uint64_t second = hash_bytes(data, 0x84222325cbf29ce4ull)
                    ^ ((kind.id + 1ull) * 0x9E3779B97F4A7C15ull);

    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(output, std::ios::binary);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    u32(uint32_t(data.size()));
    out.write(reinterpret_cast<const char*>(&second), 8);
    u32(ci.stage);
    u32(ci.inputMask);
    u32(ci.outputMask);
    u32(ci.patchVertexCount);
    u32(ci.bindingCount);
    for (const auto& b : shader->bindings()) {
        u32(b.descriptorType);
        u32(b.resourceBinding);
        u32(b.viewType);
    }
    u32(ci.uniformSize);
    if (ci.uniformSize) out.write(ci.uniformData, ci.uniformSize);
    u32(uint32_t(code.dwords()));
    out.write(reinterpret_cast<const char*>(code.data()), code.dwords() * 4);
    out.close();
    return true;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: shaderlib.exe ALIGNMENT DXBC_DIR PAYLOAD_DIR < keys.txt\n";
        return 2;
    }
    uint32_t alignment = 0;
    std::string_view arg(argv[1]);
    auto parsed = std::from_chars(arg.begin(), arg.end(), alignment);
    if (arg != "signatures" && (parsed.ec != std::errc() || parsed.ptr != arg.end() || !alignment || (alignment & (alignment - 1))))
        return 2;
    if (alignment) fs::create_directories(argv[3]);
    unsigned failures = 0, checked = 0;
    for (std::string key; std::getline(std::cin, key);) {
        try {
            if (key.size() != 16 || key.find_first_not_of("0123456789abcdef") != std::string::npos)
                throw std::runtime_error("expected a lowercase 16-digit hex key");
            checked += translate(fs::path(argv[2]) / (key + ".dxbc"), fs::path(argv[3]) / (key + ".rspv"), key, alignment);
        } catch (const DxvkError& e) {
            std::cerr << key << ": " << e.message() << '\n';
            ++failures;
        } catch (const std::exception& e) {
            std::cerr << key << ": " << e.what() << '\n';
            ++failures;
        }
    }
    if (!alignment) std::cout << "vertex_signatures=" << checked << " failures=" << failures << std::endl;
    return failures || std::cin.bad() ? 1 : 0;
}
