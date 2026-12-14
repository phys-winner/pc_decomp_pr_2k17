#include "prey_pak.h"
#include <algorithm>
#include <cstring>
#include <zlib.h>
#ifdef __ANDROID__
#include "zipmount.h"
#endif
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace prey_pak {
namespace {
uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
}  // namespace

/* ------------------------------------------------------------------ File */
std::unique_ptr<File> File::open(const std::string& path, std::string& error, const Archive* archive) {
    std::unique_ptr<File> f(new File());
#ifdef _WIN32
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { error = "cannot open " + path; return nullptr; }
    LARGE_INTEGER size;
    FILETIME written;
    GetFileSizeEx(h, &size);
    GetFileTime(h, nullptr, nullptr, &written);
    f->handle_ = intptr_t(h);
    f->size_ = uint64_t(size.QuadPart);
    const uint64_t ticks = uint64_t(written.dwHighDateTime) << 32 | written.dwLowDateTime;
    f->mtime_ = int64_t(ticks / 10000000ull) - 11644473600ll;
#else
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
#ifdef __ANDROID__
    if (fd < 0 && errno == ENOENT && archive && path.compare(0, archive->root.size(), archive->root) == 0) {
        std::string key = archive->prefix + path.substr(archive->root.size());
        const zm_entry* e = zm_find(archive->mount, key.c_str());
        if (e && !(e->flags & ZM_SIDECAR)) {
            f->handle_ = fcntl(archive->fd, F_DUPFD_CLOEXEC, 0);
            if (f->handle_ < 0) { error = "cannot duplicate archive fd"; return nullptr; }
            f->offset_ = e->offset;
            f->size_ = e->size;
            f->mtime_ = int64_t(e->time / 1000);
            return f;
        }
    }
#endif
    if (fd < 0) { error = "cannot open " + path; return nullptr; }
    struct stat st;
    if (fstat(fd, &st)) { ::close(fd); error = "cannot stat " + path; return nullptr; }
    f->handle_ = fd;
    f->size_ = uint64_t(st.st_size);
    f->mtime_ = int64_t(st.st_mtime);
#endif
    return f;
}

File::~File() {
#ifdef _WIN32
    if (handle_ != -1) CloseHandle(HANDLE(handle_));
#else
    if (handle_ >= 0) ::close(int(handle_));
#endif
}

bool File::read(uint64_t offset, void* buffer, size_t bytes) const {
    if (offset > size_ || bytes > size_ - offset) return false;
    uint8_t* p = static_cast<uint8_t*>(buffer);
    while (bytes) {
        const size_t chunk = std::min<size_t>(bytes, 1u << 30);
#ifdef _WIN32
        OVERLAPPED at{};
        at.Offset = DWORD(offset);
        at.OffsetHigh = DWORD(offset >> 32);
        DWORD got = 0;
        if (!ReadFile(HANDLE(handle_), p, DWORD(chunk), &got, &at) || got == 0) return false;
#else
        const ssize_t got = ::pread(int(handle_), p, chunk, off_t(offset_ + offset));
        if (got <= 0) return false;
#endif
        p += got; offset += uint64_t(got); bytes -= size_t(got);
    }
    return true;
}

/* ------------------------------------------------------------------ key */
bool key_from_dll(const std::string& dll, Key& key, std::string& error, const Archive* archive) {
    auto f = File::open(dll, error, archive);
    if (!f) return false;
    if (f->size() > (512ull << 20)) { error = "PreyDll.dll is too large"; return false; }
    std::vector<uint8_t> data(size_t(f->size()));
    if (!f->read(0, data.data(), data.size())) { error = "cannot read PreyDll.dll"; return false; }
    static const uint8_t der[7] = {0x30, 0x81, 0x89, 0x02, 0x81, 0x81, 0x00};
    auto key_at = data.end();
    for (auto it = std::search(data.begin(), data.end(), der, der + 7);
         it != data.end(); it = std::search(it + 1, data.end(), der, der + 7)) {
        if (data.end() - it < 140) continue;
        const uint8_t* exponent = &*it + 135;
        if (exponent[0] != 2 || exponent[1] != 3 || exponent[2] != 1 ||
            exponent[3] != 0 || exponent[4] != 1) continue;
        if (key_at != data.end()) { error = "multiple RSA public keys"; return false; }
        key_at = it;
    }
    if (key_at == data.end()) {
        error = "PreyDll.dll holds no single RSA public key";
        return false;
    }
    const uint8_t* p = &*key_at + 7;
    if (p[128] != 0x02 || p[129] != 0x03) { error = "unexpected RSA exponent field"; return false; }
    key.n.assign(p, p + 128);
    key.e = uint32_t(p[130]) << 16 | uint32_t(p[131]) << 8 | p[132];
    key.alternatives.clear();
    /* Fragment offsets are applied only to the exact reviewed DLL image. */
    uint8_t digest[32];
    prey_crypto::sha256(data.data(), data.size(), digest);
#include "prey_pak_key_recipes.inc"
    return key.e > 1;
}

/* ------------------------------------------------------------------ Pak */
bool Pak::tail(const File& f, std::vector<uint8_t>& end, uint64_t& end_at, std::string& error) {
    const uint64_t length = std::min<uint64_t>(f.size(), 65536 + 22 + 4096);
    end.resize(size_t(length));
    if (!f.read(f.size() - length, end.data(), end.size())) { error = "cannot read the end of the archive"; return false; }
    for (size_t pos = end.size() >= 22 ? end.size() - 22 : 0;; --pos) {
        if (!std::memcmp(&end[pos], "PK\x05\x06", 4)) {
            const size_t comment = u16(&end[pos + 20]);
            if (pos + 22 + comment > end.size()) { error = "truncated end record"; return false; }
            end_at = f.size() - length + pos;
            end.erase(end.begin(), end.begin() + ptrdiff_t(pos));
            end.resize(22 + comment);
            return true;
        }
        if (!pos) break;
    }
    error = "no ZIP end record";
    return false;
}

bool Pak::source_digest(const std::string& path, uint8_t out[32], uint64_t& size, int64_t& mtime, std::string& error, const Archive* archive) {
    auto f = File::open(path, error, archive);
    if (!f) return false;
    std::vector<uint8_t> end;
    uint64_t end_at;
    if (!tail(*f, end, end_at, error)) return false;
    const uint32_t cd_size = u32(&end[12]), cd_off = u32(&end[16]);
    if (uint64_t(cd_off) + cd_size > end_at) { error = "central directory out of range"; return false; }
    std::vector<uint8_t> cdr(cd_size);
    if (!f->read(cd_off, cdr.data(), cdr.size())) { error = "cannot read the central directory"; return false; }
    prey_crypto::Sha256 h;
    h.update(cdr.data(), cdr.size());
    h.update(end.data(), end.size());
    h.final(out);
    size = f->size();
    mtime = f->mtime();
    return true;
}

bool Pak::open(const std::string& path, const Key* key, std::string& error, const Archive* archive) {
    file_ = File::open(path, error, archive);
    if (!file_) return false;
    std::vector<uint8_t> end;
    uint64_t end_at;
    if (!tail(*file_, end, end_at, error)) return false;
    const uint32_t total = u16(&end[10]), cd_size = u32(&end[12]), cd_off = u32(&end[16]);
    const size_t clen = u16(&end[20]);
    if (uint64_t(cd_off) + cd_size > end_at) { error = "central directory out of range"; return false; }
    std::vector<uint8_t> cdr(cd_size);
    if (!file_->read(cd_off, cdr.data(), cdr.size())) { error = "cannot read the central directory"; return false; }
    {
        prey_crypto::Sha256 h;
        h.update(cdr.data(), cdr.size());
        h.update(end.data(), end.size());
        h.final(digest_);
    }
    plain_ = clen == 0;
    if (!plain_) {
        const uint8_t* c = &end[22];
        if (clen < 16 || u32(c) != 8 || u16(c + 4) != 3) { error = "unknown PAK encryption header"; return false; }
        if (!key) { error = "encrypted PAK without the game's key"; return false; }
        size_t p = 8;
        const uint32_t signed_size = u32(c + p);
        p += signed_size;
        if (p + 4 > clen) { error = "truncated PAK header"; return false; }
        const uint32_t enc_size = u32(c + p);
        if (p + enc_size > clen || enc_size < 4 + 17 * 128) { error = "truncated PAK key table"; return false; }
        const uint8_t* blocks = c + p + 4;
        std::vector<uint8_t> iv, keys[16];
        auto open_block = [&](const Key& candidate, const uint8_t* b, std::vector<uint8_t>& out) {
            std::vector<uint8_t> m = prey_crypto::rsa_public(b, 128, candidate.n.data(), candidate.n.size(), candidate.e);
            return prey_crypto::oaep_decode(m, out) && out.size() == 16;
        };
        std::vector<const Key*> candidates{key};
        for (const Key& alternative : key->alternatives) candidates.push_back(&alternative);
        bool decoded = false;
        for (const Key* candidate : candidates) {
            if (!open_block(*candidate, blocks, iv)) continue;
            decoded = true;
            for (int i = 0; i < 16; ++i)
                if (!open_block(*candidate, blocks + 128 + 128 * i, keys[i])) { decoded = false; break; }
            if (decoded) break;
        }
        if (!decoded) { error = "PAK RSA key candidates did not decode all 17 key blocks"; return false; }
        ciphers_.clear();
        ciphers_.reserve(16);
        for (int i = 0; i < 16; ++i) ciphers_.emplace_back(keys[i].data());
        ciphers_[0].ctr(iv.data(), cdr.data(), cdr.size());
    }
    entries_.clear();
    entries_.reserve(total);
    size_t q = 0;
    for (uint32_t i = 0; i < total; ++i) {
        if (q + 46 > cdr.size() || std::memcmp(&cdr[q], "PK\x01\x02", 4)) { error = "bad central directory entry"; return false; }
        Entry e;
        e.method = u16(&cdr[q + 10]);
        e.crc = u32(&cdr[q + 16]); e.csize = u32(&cdr[q + 20]); e.usize = u32(&cdr[q + 24]);
        e.nlen = u16(&cdr[q + 28]); e.xlen = u16(&cdr[q + 30]);
        const uint16_t mlen = u16(&cdr[q + 32]);
        e.local = u32(&cdr[q + 42]);
        if (q + 46 + e.nlen + e.xlen + mlen > cdr.size()) { error = "truncated central directory"; return false; }
        e.name.assign(reinterpret_cast<const char*>(&cdr[q + 46]), e.nlen);
        q += 46 + size_t(e.nlen) + e.xlen + mlen;
        entries_.push_back(std::move(e));
    }
    return true;
}

bool Pak::read(const Entry& e, std::vector<uint8_t>& out, std::string& error) const {
    uint64_t offset;
    if (plain_) {
        uint8_t head[30];
        if (!file_->read(e.local, head, sizeof head) || std::memcmp(head, "PK\x03\x04", 4)) { error = "bad local header: " + e.name; return false; }
        offset = uint64_t(e.local) + 30 + u16(head + 26) + u16(head + 28);
    } else {
        /* the local headers of the encrypted archives are scrambled: data follows 30 bytes and the name */
        offset = uint64_t(e.local) + 30 + e.nlen;
    }
    std::vector<uint8_t> raw(e.csize);
    if (!file_->read(offset, raw.data(), raw.size())) { error = "cannot read " + e.name; return false; }
    if (e.method == 13 || e.method == 14 || e.method == 12) {
        if (ciphers_.size() != 16) { error = "encrypted entry in a plain archive: " + e.name; return false; }
        const uint32_t cs = e.csize, us = e.usize;
        const uint32_t v[4] = {us ^ (cs << 12), uint32_t(!cs), e.crc ^ (cs << 12), uint32_t(!us) ^ cs};
        uint8_t iv[16];
        for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) iv[4 * i + j] = uint8_t(v[i] >> (8 * j));
        ciphers_[(~(e.crc >> 2)) & 15].ctr(iv, raw.data(), raw.size());
    }
    if (e.method == 8 || e.method == 14 || e.method == 12 || e.method == 11) {
        out.resize(e.usize);
        z_stream s{};
        if (inflateInit2(&s, -15) != Z_OK) { error = "inflateInit2 failed"; return false; }
        s.next_in = raw.data(); s.avail_in = uInt(raw.size());
        s.next_out = out.data(); s.avail_out = uInt(out.size());
        const int r = inflate(&s, Z_FINISH);
        const uLong produced = s.total_out;
        inflateEnd(&s);
        if (r != Z_STREAM_END || produced != e.usize) { error = "inflate failed: " + e.name; return false; }
    } else if (e.method == 0 || e.method == 13) {
        if (e.csize != e.usize) { error = "stored size mismatch: " + e.name; return false; }
        out.swap(raw);
    } else {
        error = "unknown PAK method " + std::to_string(e.method) + ": " + e.name;
        return false;
    }
    if (uint32_t(crc32(0, out.data(), uInt(out.size()))) != e.crc) { error = "CRC-32 mismatch: " + e.name; return false; }
    return true;
}

bool Pak::read_prefix(const Entry& e, size_t want, std::vector<uint8_t>& out) const {
    uint64_t offset;
    if (plain_) {
        uint8_t head[30];
        if (!file_->read(e.local, head, sizeof head) || std::memcmp(head, "PK\x03\x04", 4)) return false;
        offset = uint64_t(e.local) + 30 + u16(head + 26) + u16(head + 28);
    } else {
        offset = uint64_t(e.local) + 30 + e.nlen;
    }
    const bool deflated = e.method == 8 || e.method == 14 || e.method == 12 || e.method == 11;
    /* deflate rarely expands headers: read a margin, then more if the stream ends early */
    for (size_t take = std::min<size_t>(e.csize, deflated ? want * 2 + 256 : want);; take = std::min<size_t>(e.csize, take * 4)) {
        std::vector<uint8_t> raw(take);
        if (!file_->read(offset, raw.data(), raw.size())) return false;
        if (e.method == 13 || e.method == 14 || e.method == 12) {
            if (ciphers_.size() != 16) return false;
            const uint32_t cs = e.csize, us = e.usize;
            const uint32_t v[4] = {us ^ (cs << 12), uint32_t(!cs), e.crc ^ (cs << 12), uint32_t(!us) ^ cs};
            uint8_t iv[16];
            for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) iv[4 * i + j] = uint8_t(v[i] >> (8 * j));
            ciphers_[(~(e.crc >> 2)) & 15].ctr(iv, raw.data(), raw.size());
        }
        if (!deflated) {
            out.assign(raw.begin(), raw.begin() + ptrdiff_t(std::min(raw.size(), want)));
            return true;
        }
        out.assign(std::min<size_t>(want, e.usize), 0);
        z_stream s{};
        if (inflateInit2(&s, -15) != Z_OK) return false;
        s.next_in = raw.data(); s.avail_in = uInt(raw.size());
        s.next_out = out.data(); s.avail_out = uInt(out.size());
        const int r = inflate(&s, Z_SYNC_FLUSH);
        const size_t produced = s.total_out;
        inflateEnd(&s);
        if (produced == out.size()) return true;
        if ((r != Z_OK && r != Z_BUF_ERROR && r != Z_STREAM_END) || take >= e.csize) { out.resize(produced); return produced > 0; }
    }
}

}  // namespace prey_pak
