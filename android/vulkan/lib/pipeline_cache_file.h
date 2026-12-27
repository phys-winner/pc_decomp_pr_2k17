/* The driver's VkPipelineCache data on disk.
 *
 * The data is an input from an earlier run: a torn or damaged file must not reach the driver, and data the
 * driver accepted can still break a later start (seen on Mali in a sibling port), so a device loss empties the
 * file.  It is emptied, not removed: app.c copies the APK's seed whenever the file is missing.
 *
 * One file per driver, because the launcher offers several (system, Turnip, PanVK) and each refuses the
 * others' data.  "rdvk-pipeline-cache.bin", the only file up to 0.2-dev, stays with the driver it belongs to;
 * another driver uses "rdvk-pipeline-cache-<VkDriverId>.bin".
 *
 * Layout: Header, then the data as vkGetPipelineCacheData gave it.  Files up to 0.2-dev and the APK's seed are
 * the bare data; they are read once and written back with the header.  No Vulkan calls (tests/test_pipeline_cache_file.py). */
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

namespace rdvk::cache_file {

struct Header {
    char magic[8];
    uint32_t driver, mark;       /* VkDriverId; what the caller knows about this data (0: nothing) */
    uint64_t size, sum;          /* of the data that follows */
};
static_assert(sizeof(Header) == 32);
inline constexpr char MAGIC[9] = "RDVKPC01";
inline constexpr uint64_t LARGEST = 256ull << 20;

/* The device of this session, as Vulkan's own cache header names it, and its driver. */
struct Owner {
    uint32_t vendor, device, driver;
    uint8_t uuid[16];
};

/* VkPipelineCacheHeaderVersionOne */
struct Body { uint32_t size, version, vendor, device; uint8_t uuid[16]; };
static_assert(sizeof(Body) == 32);
inline bool vulkan_data(const Body& b) { return b.size >= sizeof(Body) && b.version == 1; }

inline uint64_t checksum(const uint8_t* data, size_t n) {
    uint64_t sum = 0xcbf29ce484222325ull ^ n, word;
    for (; n >= 8; data += 8, n -= 8) { memcpy(&word, data, 8); sum = (sum ^ word) * 0x100000001b3ull; sum ^= sum >> 32; }
    word = 0;
    memcpy(&word, data, n);
    sum = (sum ^ word) * 0x100000001b3ull;
    return sum ^ sum >> 32;
}

inline uint64_t file_size(FILE* f) {
    if (fseek(f, 0, SEEK_END)) return 0;
    long n = ftell(f);
    return fseek(f, 0, SEEK_SET) || n < 0 ? 0 : uint64_t(n);
}

/* The file this driver reads and writes. */
inline std::string choose(const std::string& dir, const Owner& owner) {
    const std::string first = dir + "/rdvk-pipeline-cache.bin", own = dir + "/rdvk-pipeline-cache-" + std::to_string(owner.driver) + ".bin";
    if (access(own.c_str(), F_OK) == 0) return own;
    union { Header header; Body body; } head{};
    size_t n = 0;
    if (FILE* f = fopen(first.c_str(), "rb")) { n = fread(&head, 1, sizeof head, f); fclose(f); }
    if (n < sizeof head) return first;
    if (!memcmp(head.header.magic, MAGIC, 8)) return head.header.driver == owner.driver ? first : own;
    /* Bare data: no driver is named.  Another GPU vendor's (the APK's seed) serves nobody here. */
    if (!vulkan_data(head.body) || head.body.vendor != owner.vendor) return first;
    return head.body.device == owner.device && !memcmp(head.body.uuid, owner.uuid, 16) ? first : own;
}

/* The data for vkCreatePipelineCache, empty when there is none to trust.  *state names what was found. */
inline std::vector<uint8_t> load(const std::string& path, const Owner& owner, const char** state, uint32_t* mark = nullptr) {
    if (mark) *mark = 0;
    std::vector<uint8_t> data;
    unlink((path + ".part").c_str());   /* a save that did not finish */
    *state = "none";
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return data;
    uint64_t n = file_size(f);
    Header header{};
    if (n == 0) *state = "empty";
    else if (n > LARGEST || n < sizeof header || fread(&header, 1, sizeof header, f) != sizeof header) *state = "torn";
    else if (!memcmp(header.magic, MAGIC, 8)) {
        if (header.size != n - sizeof header) *state = "torn";
        else if (header.driver != owner.driver) *state = "foreign";
        else {
            data.resize(size_t(header.size));
            bool whole = fread(data.data(), 1, data.size(), f) == data.size() && checksum(data.data(), data.size()) == header.sum;
            *state = whole ? "ok" : "torn";
            if (!whole) data.clear();
            else if (mark) *mark = header.mark;
        }
    } else {
        Body body;
        memcpy(&body, &header, sizeof body);
        if (!vulkan_data(body)) *state = "torn";
        else if (body.vendor != owner.vendor || body.device != owner.device || memcmp(body.uuid, owner.uuid, 16)) *state = "foreign";
        else {
            data.resize(size_t(n));
            bool whole = !fseek(f, 0, SEEK_SET) && fread(data.data(), 1, data.size(), f) == data.size();
            *state = whole ? "bare" : "torn";
            if (!whole) data.clear();
        }
    }
    fclose(f);
    /* Bare data has no length check. Remove it before the driver can crash.
     * Keep an empty file so the APK cannot seed the same bytes again. */
    if (!strcmp(*state, "bare")) {
        FILE* empty = fopen(path.c_str(), "wb");
        if (!empty || fclose(empty)) { *state = "torn"; data.clear(); }
    }
    return data;
}

/* Empties the file, also over a save that ends at the same time (it looks at `dropped` again after its rename). */
inline void drop(const std::string& path, std::atomic<bool>& dropped) {
    dropped = true;
    unlink((path + ".part").c_str());
    if (FILE* f = fopen(path.c_str(), "wb")) fclose(f);
}

/* Whole or not at all: a temporary file, renamed over the old one.  No fsync: it stops every other write to the storage
 * for as long as it takes, and a file torn by a power cut is recognised by its checksum. */
inline bool save(const std::string& path, const Owner& owner, const uint8_t* data, size_t n, std::atomic<bool>& dropped, uint32_t mark = 0) {
    if (dropped || !n) return false;
    const std::string part = path + ".part";
    Header header{{}, owner.driver, mark, n, checksum(data, n)};
    memcpy(header.magic, MAGIC, 8);
    FILE* f = fopen(part.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(&header, 1, sizeof header, f) == sizeof header && fwrite(data, 1, n, f) == n && !fflush(f);
    ok = !fclose(f) && ok && !dropped && !rename(part.c_str(), path.c_str());
    if (!ok) unlink(part.c_str());
    if (dropped) { drop(path, dropped); return false; }
    return ok;
}

}  // namespace rdvk::cache_file
