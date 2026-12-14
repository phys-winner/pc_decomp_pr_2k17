/* Read-only reader of Prey's CryEngine PAKs (the C++ form of tools/prey_pak.py, checked against it
 * byte for byte on real entries by tools/texcache_check.py): ZIP archives whose central directory and
 * files are Twofish-CTR encrypted with 16 keys and an IV that the end record's comment carries as
 * RSA-OAEP blocks, opened with the public key of PreyDll.dll.  Two localization PAKs are plain ZIPs.
 * Every decoded entry is checked against its CRC-32.  Reads are positional and thread-safe. */
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "prey_crypto.h"

struct zm_mount;
namespace prey_pak {

/* Borrows the launcher index and fd for one synchronous scan/conversion.
 * Worker threads use the duplicated descriptors held by their opened PAKs. */
struct Archive {
    zm_mount* mount;
    int fd;
    std::string root;
    std::string prefix; /* Archive-relative selected edition root, with trailing slash. */
};

class File {
public:
    static std::unique_ptr<File> open(const std::string& path, std::string& error, const Archive* archive = nullptr);
    ~File();
    bool read(uint64_t offset, void* buffer, size_t bytes) const;
    uint64_t size() const { return size_; }
    int64_t mtime() const { return mtime_; }

private:
    File() = default;
    intptr_t handle_ = -1;
    uint64_t offset_ = 0, size_ = 0;
    int64_t mtime_ = 0;
};

struct Key {
    std::vector<uint8_t> n;   /* modulus, big endian */
    uint32_t e = 0;
    std::vector<Key> alternatives; /* selected per PAK after all 17 blocks validate */
};
/* The RSA public key embedded in PreyDll.dll (one DER RSAPublicKey of a 1024-bit modulus). */
bool key_from_dll(const std::string& dll, Key& key, std::string& error, const Archive* archive = nullptr);

struct Entry {
    std::string name;
    uint16_t method = 0, nlen = 0, xlen = 0;
    uint32_t crc = 0, csize = 0, usize = 0, local = 0;
};

class Pak {
public:
    /* key may be null for a plain ZIP; an encrypted PAK then fails with a message. */
    bool open(const std::string& path, const Key* key, std::string& error, const Archive* archive = nullptr);
    const std::vector<Entry>& entries() const { return entries_; }
    /* The decoded bytes of an entry (CRC-32 checked). */
    bool read(const Entry& e, std::vector<uint8_t>& out, std::string& error) const;
    /* The first want decoded bytes of an entry (fewer when it is shorter); no CRC check. */
    bool read_prefix(const Entry& e, size_t want, std::vector<uint8_t>& out) const;
    bool plain() const { return plain_; }
    uint64_t size() const { return file_->size(); }
    int64_t mtime() const { return file_->mtime(); }
    const uint8_t* digest() const { return digest_; }

    /* SHA-256 of a PAK's central directory and end record as stored (with the comment that holds the
     * key table): what the cache keys a PAK by, without decrypting anything. */
    static bool source_digest(const std::string& path, uint8_t out[32], uint64_t& size, int64_t& mtime, std::string& error, const Archive* archive = nullptr);

private:
    std::unique_ptr<File> file_;
    std::vector<Entry> entries_;
    std::vector<prey_crypto::Twofish> ciphers_;
    bool plain_ = false;
    uint8_t digest_[32] = {};
    static bool tail(const File& f, std::vector<uint8_t>& end, uint64_t& end_at, std::string& error);
};

}  // namespace prey_pak
