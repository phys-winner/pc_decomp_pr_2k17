/* What reading Prey's PAKs needs (the C++ form of tools/prey_twofish.py and tools/prey_pak.py):
 * SHA-1 and SHA-256 (OAEP and the cache's source digest), RSA with the game's public key, OAEP
 * decoding, Twofish-128 encryption and libtomcrypt's little-endian CTR. */
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace prey_crypto {

/* ------------------------------------------------------------------ SHA-256 / SHA-1 */
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buf[64];
    size_t used = 0;
    uint64_t total = 0;
    static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const uint8_t* p) {
        static const uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
            0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
            0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
            0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = k + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
            const uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
    }
    void update(const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        total += n;
        while (n) {
            const size_t take = std::min(n, sizeof buf - used);
            std::memcpy(buf + used, p, take);
            used += take; p += take; n -= take;
            if (used == 64) { block(buf); used = 0; }
        }
    }
    void final(uint8_t out[32]) {
        const uint64_t bits = total * 8;
        const uint8_t pad = 0x80, zero = 0;
        update(&pad, 1);
        while (used != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = uint8_t(bits >> (56 - 8 * i));
        update(len, 8);
        for (int i = 0; i < 8; ++i) for (int j = 0; j < 4; ++j) out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
    }
};

struct Sha1 {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t buf[64];
    size_t used = 0;
    uint64_t total = 0;
    static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
    void block(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    void update(const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        total += n;
        while (n) {
            const size_t take = std::min(n, sizeof buf - used);
            std::memcpy(buf + used, p, take);
            used += take; p += take; n -= take;
            if (used == 64) { block(buf); used = 0; }
        }
    }
    void final(uint8_t out[20]) {
        const uint64_t bits = total * 8;
        const uint8_t pad = 0x80, zero = 0;
        update(&pad, 1);
        while (used != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = uint8_t(bits >> (56 - 8 * i));
        update(len, 8);
        for (int i = 0; i < 5; ++i) for (int j = 0; j < 4; ++j) out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
    }
};

inline void sha256(const void* data, size_t n, uint8_t out[32]) { Sha256 s; s.update(data, n); s.final(out); }

/* ------------------------------------------------------------------ RSA (public key operation) */
/* m = c^e mod n for a modulus of at most 2048 bits; numbers as big-endian bytes. */
struct Big {
    std::vector<uint32_t> d;   /* little-endian limbs */
    static Big from(const uint8_t* bytes, size_t n) {
        Big b;
        b.d.assign((n + 3) / 4, 0);
        for (size_t i = 0; i < n; ++i) b.d[(n - 1 - i) / 4] |= uint32_t(bytes[i]) << (8 * ((n - 1 - i) % 4));
        return b;
    }
};
inline int big_cmp(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    for (size_t i = a.size(); i-- > 0;) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}
/* (a * b) mod n, all with n.size() limbs. */
inline std::vector<uint32_t> big_mulmod(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, const std::vector<uint32_t>& n) {
    const size_t L = n.size();
    std::vector<uint32_t> prod(2 * L, 0);
    for (size_t i = 0; i < L; ++i) {
        uint64_t carry = 0;
        for (size_t j = 0; j < L; ++j) {
            const uint64_t t = uint64_t(a[i]) * b[j] + prod[i + j] + carry;
            prod[i + j] = uint32_t(t); carry = t >> 32;
        }
        prod[i + L] = uint32_t(carry);
    }
    /* bit-serial reduction: r = r * 2 + bit; r >= n ? r - n */
    std::vector<uint32_t> r(L + 1, 0), nn(n);
    nn.push_back(0);
    for (size_t bit = 2 * L * 32; bit-- > 0;) {
        uint32_t carry = (prod[bit / 32] >> (bit % 32)) & 1;
        for (size_t i = 0; i <= L; ++i) { const uint32_t next = r[i] >> 31; r[i] = r[i] << 1 | carry; carry = next; }
        if (big_cmp(r, nn) >= 0) {
            uint64_t borrow = 0;
            for (size_t i = 0; i <= L; ++i) {
                const uint64_t t = uint64_t(r[i]) - nn[i] - borrow;
                r[i] = uint32_t(t); borrow = (t >> 63) & 1;
            }
        }
    }
    r.resize(L);
    return r;
}
/* c^e mod n -> big-endian bytes of n's length. */
inline std::vector<uint8_t> rsa_public(const uint8_t* c, size_t c_len, const uint8_t* n_bytes, size_t n_len, uint32_t e) {
    Big n = Big::from(n_bytes, n_len), base = Big::from(c, c_len);
    base.d.resize(n.d.size(), 0);
    std::vector<uint32_t> result(n.d.size(), 0);
    result[0] = 1;
    std::vector<uint32_t> b = big_mulmod(base.d, result, n.d);   /* base mod n */
    uint32_t top = 0x80000000u;
    while (top > 1 && !(e & top)) top >>= 1;
    for (uint32_t bit = top; bit; bit >>= 1) {
        result = big_mulmod(result, result, n.d);
        if (e & bit) result = big_mulmod(result, b, n.d);
    }
    std::vector<uint8_t> out(n_len);
    for (size_t i = 0; i < n_len; ++i) out[n_len - 1 - i] = uint8_t(result[i / 4] >> (8 * (i % 4)));
    return out;
}

/* OAEP decoding (empty label) with SHA-256 or SHA-1; false when the block is not OAEP. */
template <class H, size_t HL>
inline bool oaep_decode_with(const std::vector<uint8_t>& em, std::vector<uint8_t>& out) {
    if (em.size() < 2 * HL + 2 || em[0] != 0) return false;
    auto mgf = [](const uint8_t* seed, size_t seed_len, size_t len) {
        std::vector<uint8_t> mask;
        for (uint32_t c = 0; mask.size() < len; ++c) {
            H h;
            h.update(seed, seed_len);
            const uint8_t counter[4] = {uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
            h.update(counter, 4);
            uint8_t digest[HL];
            h.final(digest);
            mask.insert(mask.end(), digest, digest + HL);
        }
        mask.resize(len);
        return mask;
    };
    std::vector<uint8_t> seed(em.begin() + 1, em.begin() + 1 + HL), db(em.begin() + 1 + HL, em.end());
    std::vector<uint8_t> seed_mask = mgf(db.data(), db.size(), HL);
    for (size_t i = 0; i < HL; ++i) seed[i] ^= seed_mask[i];
    std::vector<uint8_t> db_mask = mgf(seed.data(), HL, db.size());
    for (size_t i = 0; i < db.size(); ++i) db[i] ^= db_mask[i];
    uint8_t empty[HL];
    H h;
    h.final(empty);
    if (std::memcmp(db.data(), empty, HL)) return false;
    size_t i = HL;
    while (i < db.size() && db[i] == 0) ++i;
    if (i >= db.size() || db[i] != 1) return false;
    out.assign(db.begin() + i + 1, db.end());
    return true;
}
inline bool oaep_decode(const std::vector<uint8_t>& em, std::vector<uint8_t>& out) {
    return oaep_decode_with<Sha256, 32>(em, out) || oaep_decode_with<Sha1, 20>(em, out);
}

/* ------------------------------------------------------------------ Twofish-128 (encryption) */
class Twofish {
public:
    explicit Twofish(const uint8_t key[16]) { schedule(key); }
    void encrypt(const uint8_t in[16], uint8_t out[16]) const {
        uint32_t r0 = le(in) ^ K[0], r1 = le(in + 4) ^ K[1], r2 = le(in + 8) ^ K[2], r3 = le(in + 12) ^ K[3];
        for (int r = 0; r < 16; ++r) {
            const uint32_t t0 = G[0][r0 & 255] ^ G[1][(r0 >> 8) & 255] ^ G[2][(r0 >> 16) & 255] ^ G[3][r0 >> 24];
            const uint32_t x = (r1 << 8) | (r1 >> 24);
            const uint32_t t1 = G[0][x & 255] ^ G[1][(x >> 8) & 255] ^ G[2][(x >> 16) & 255] ^ G[3][x >> 24];
            const uint32_t f0 = t0 + t1 + K[2 * r + 8], f1 = t0 + 2 * t1 + K[2 * r + 9];
            r2 ^= f0;
            r2 = (r2 >> 1) | (r2 << 31);
            r3 = ((r3 << 1) | (r3 >> 31)) ^ f1;
            const uint32_t a = r2, b = r3;
            r2 = r0; r3 = r1; r0 = a; r1 = b;
        }
        put(out, r2 ^ K[4]); put(out + 4, r3 ^ K[5]); put(out + 8, r0 ^ K[6]); put(out + 12, r1 ^ K[7]);
    }
    /* libtomcrypt CTR, little-endian 128-bit counter, first pad = E(IV): XORs `n` bytes in place,
     * starting `block` blocks after the IV. */
    void ctr(const uint8_t iv[16], uint8_t* data, size_t n, uint64_t block = 0) const {
        uint8_t counter[16], pad[16];
        std::memcpy(counter, iv, 16);
        add(counter, block);
        for (size_t at = 0; at < n; at += 16) {
            encrypt(counter, pad);
            const size_t take = std::min<size_t>(16, n - at);
            for (size_t i = 0; i < take; ++i) data[at + i] ^= pad[i];
            add(counter, 1);
        }
    }

private:
    uint32_t K[40];
    uint32_t G[4][256];
    static uint32_t le(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
    static void put(uint8_t* p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }
    static void add(uint8_t c[16], uint64_t n) {
        for (int i = 0; i < 16 && n; ++i) { const uint64_t t = uint64_t(c[i]) + (n & 255); c[i] = uint8_t(t); n = (n >> 8) + (t >> 8); }
    }
    static uint8_t gfmul(uint8_t a, uint8_t b, unsigned poly) {
        unsigned r = 0, x = a;
        while (b) { if (b & 1) r ^= x; x <<= 1; if (x & 0x100) x ^= poly; b >>= 1; }
        return uint8_t(r);
    }
    static const uint8_t* q(int which) {
        static uint8_t Q[2][256];
        static bool ready = false;
        if (!ready) {
            static const uint8_t T[2][4][16] = {
                {{8, 1, 7, 13, 6, 15, 3, 2, 0, 11, 5, 9, 14, 12, 10, 4}, {14, 12, 11, 8, 1, 2, 3, 5, 15, 4, 10, 6, 7, 0, 9, 13},
                 {11, 10, 5, 14, 6, 13, 9, 0, 12, 8, 15, 3, 2, 4, 7, 1}, {13, 7, 15, 4, 1, 2, 6, 14, 9, 11, 3, 0, 8, 5, 12, 10}},
                {{2, 8, 11, 13, 15, 7, 6, 14, 3, 1, 9, 4, 0, 10, 12, 5}, {1, 14, 2, 11, 4, 12, 3, 7, 6, 13, 10, 5, 15, 9, 0, 8},
                 {4, 12, 7, 5, 1, 6, 9, 10, 0, 14, 13, 8, 2, 11, 3, 15}, {11, 9, 5, 1, 12, 3, 13, 14, 6, 4, 7, 15, 2, 0, 8, 10}}};
            auto ror4 = [](unsigned x, int n) { return ((x >> n) | (x << (4 - n))) & 15; };
            for (int t = 0; t < 2; ++t)
                for (unsigned x = 0; x < 256; ++x) {
                    unsigned a0 = x >> 4, b0 = x & 15, a1 = a0 ^ b0, b1 = a0 ^ ror4(b0, 1) ^ ((8 * a0) & 15);
                    unsigned a2 = T[t][0][a1], b2 = T[t][1][b1], a3 = a2 ^ b2, b3 = a2 ^ ror4(b2, 1) ^ ((8 * a2) & 15);
                    Q[t][x] = uint8_t((T[t][3][b3] << 4) | T[t][2][a3]);
                }
            ready = true;
        }
        return Q[which];
    }
    static uint32_t mds(int col, uint8_t y) {
        static const uint8_t M[4][4] = {{0x01, 0xEF, 0x5B, 0x5B}, {0x5B, 0xEF, 0xEF, 0x01}, {0xEF, 0x5B, 0x01, 0xEF}, {0xEF, 0x01, 0xEF, 0x5B}};
        uint32_t r = 0;
        for (int row = 0; row < 4; ++row) r |= uint32_t(gfmul(M[row][col], y, 0x169)) << (8 * row);
        return r;
    }
    static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
    static uint32_t h(uint32_t x, const uint8_t l0[4], const uint8_t l1[4]) {
        const uint8_t* Q0 = q(0);
        const uint8_t* Q1 = q(1);
        const uint8_t y0 = uint8_t(x), y1 = uint8_t(x >> 8), y2 = uint8_t(x >> 16), y3 = uint8_t(x >> 24);
        return mds(0, Q1[Q0[Q0[y0] ^ l1[0]] ^ l0[0]]) ^ mds(1, Q0[Q0[Q1[y1] ^ l1[1]] ^ l0[1]]) ^
               mds(2, Q1[Q1[Q0[y2] ^ l1[2]] ^ l0[2]]) ^ mds(3, Q0[Q1[Q1[y3] ^ l1[3]] ^ l0[3]]);
    }
    void schedule(const uint8_t key[16]) {
        static const uint8_t RS[4][8] = {{0x01, 0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E}, {0xA4, 0x56, 0x82, 0xF3, 0x1E, 0xC6, 0x68, 0xE5},
                                         {0x02, 0xA1, 0xFC, 0xC1, 0x47, 0xAE, 0x3D, 0x19}, {0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E, 0x03}};
        const uint8_t* me0 = key; const uint8_t* mo0 = key + 4; const uint8_t* me1 = key + 8; const uint8_t* mo1 = key + 12;
        uint8_t s[2][4];
        for (int i = 0; i < 2; ++i)
            for (int r = 0; r < 4; ++r) {
                uint8_t acc = 0;
                for (int c = 0; c < 8; ++c) acc ^= gfmul(RS[r][c], key[8 * i + c], 0x14D);
                s[i][r] = acc;
            }
        for (int i = 0; i < 20; ++i) {
            const uint32_t A = h(uint32_t(2 * i) * 0x01010101u, me0, me1);
            const uint32_t B = rol(h(uint32_t(2 * i + 1) * 0x01010101u, mo0, mo1), 8);
            K[2 * i] = A + B;
            K[2 * i + 1] = rol(A + 2 * B, 9);
        }
        /* S = (s1, s0): l0 = s1, l1 = s0 */
        const uint8_t* l0 = s[1];
        const uint8_t* l1 = s[0];
        const uint8_t* Q0 = q(0);
        const uint8_t* Q1 = q(1);
        for (unsigned y = 0; y < 256; ++y) {
            G[0][y] = mds(0, Q1[Q0[Q0[y] ^ l1[0]] ^ l0[0]]);
            G[1][y] = mds(1, Q0[Q0[Q1[y] ^ l1[1]] ^ l0[1]]);
            G[2][y] = mds(2, Q1[Q1[Q0[y] ^ l1[2]] ^ l0[2]]);
            G[3][y] = mds(3, Q0[Q1[Q1[y] ^ l1[3]] ^ l0[3]]);
        }
    }
};

/* Twofish-128 test vectors of the specification (zero key chain), as tools/prey_twofish.py checks. */
inline bool twofish_self_test() {
    auto hex = [](const char* s, uint8_t* out) { for (int i = 0; i < 16; ++i) { unsigned v; std::sscanf(s + 2 * i, "%2x", &v); out[i] = uint8_t(v); } };
    uint8_t key[16] = {0}, pt[16] = {0}, ct[16], ct2[16], ct3[16], want[16];
    Twofish(key).encrypt(pt, ct);
    hex("9F589F5CF6122C32B6BFEC2F2AE8C35A", want);
    if (std::memcmp(ct, want, 16)) return false;
    Twofish(key).encrypt(ct, ct2);
    hex("D491DB16E7B1C39E86CB086B789F5419", want);
    if (std::memcmp(ct2, want, 16)) return false;
    Twofish(ct).encrypt(ct2, ct3);
    hex("019F9809DE1711858FAAC3A3BA20FBC3", want);
    return !std::memcmp(ct3, want, 16);
}

}  // namespace prey_crypto
