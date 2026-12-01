#pragma once
#include <cstdint>
#include <cstring>
#include <strings.h>
#include <vector>

namespace rdvk {
struct SignatureEntry {
    const char* name;
    uint32_t index, registerId, stream;
};

// Names point into the supplied DXBC and live as long as its bytecode.
struct InputSignature {
    std::vector<SignatureEntry> entries;
    bool read(const void* bytes, size_t size) {
        entries.clear();
        auto data = static_cast<const uint8_t*>(bytes);
        auto word = [](const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; };
        if (!data || size < 32 || memcmp(data, "DXBC", 4)) return false;
        size_t length = word(data + 24);
        uint32_t chunks = word(data + 28);
        if (length > size || length < 32 || chunks > (length - 32) / 4) return false;
        for (uint32_t i = 0; i < chunks; ++i) {
            size_t offset = word(data + 32 + size_t(i) * 4);
            if (offset > length - 8) return false;
            const uint8_t* chunk = data + offset;
            size_t n = word(chunk + 4);
            if (n > length - offset - 8) return false;
            bool extended = !memcmp(chunk, "ISG1", 4);
            if (!extended && memcmp(chunk, "ISGN", 4)) continue;
            const uint8_t* p = chunk + 8;
            size_t stride = extended ? 32 : 24;
            if (n < 8 || word(p) > (n - 8) / stride) return false;
            entries.clear();
            for (uint32_t j = 0; j < word(p); ++j) {
                const uint8_t* row = p + 8 + size_t(j) * stride;
                uint32_t stream = extended ? word(row) : 0;
                if (extended) row += 4;
                size_t name = word(row);
                if (name >= n || !memchr(p + name, 0, n - name)) return false;
                entries.push_back({reinterpret_cast<const char*>(p + name), word(row + 4), word(row + 16), stream});
            }
        }
        return true;
    }

    const SignatureEntry* find(const char* name, uint32_t index, uint32_t stream) const {
        for (auto& e : entries)
            if (e.index == index && e.stream == stream && !strcasecmp(e.name, name)) return &e;
        return nullptr;
    }
};
} // namespace rdvk
