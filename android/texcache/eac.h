/* EAC R11 blocks (Khronos Data Format 1.3, "ETC2 / EAC R11"), unsigned and signed: the encoder of the
 * texture cache for BC4 / BC5 data (android/texcache/texcache_format.h) and the decoder its tests use.
 *
 * A block is 64 bits stored most significant byte first: base codeword (8 bits; signed: two's
 * complement, -128 read as -127), multiplier (4), table (4), then 16 three-bit indices with pixel
 * (x, y) at index x * 4 + y from the top.  Value = base * 8 (+ 4 unsigned) + modifier * multiplier * 8,
 * a multiplier of 0 counting as 1/8; clamped to [0, 2047] (unsigned) or [-1023, 1023] (signed). */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace prey_eac {

constexpr int8_t TABLE[16][8] = {
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12}, {-3, -6, -8, -12, 2, 5, 7, 11}, {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10}, {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9}, {-2, -4, -8, -10, 1, 3, 7, 9}, {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9}, {-1, -2, -3, -10, 0, 1, 2, 9}, {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8}};

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The 11-bit value of index k (signed: -1023..1023). */
inline int value(bool is_signed, int base, int mult, int table, int k) {
    const int mod = TABLE[table][k];
    if (is_signed) {
        const int b = base < -127 ? -127 : base;
        return clampi(b * 8 + (mult ? mod * mult * 8 : mod), -1023, 1023);
    }
    return clampi(base * 8 + 4 + (mult ? mod * mult * 8 : mod), 0, 2047);
}

/* Decodes one block into 16 values in pixel order y * 4 + x (11-bit units). */
inline void decode(const uint8_t* block, bool is_signed, int out[16]) {
    const int base = is_signed ? int(int8_t(block[0])) : int(block[0]);
    const int mult = block[1] >> 4, table = block[1] & 15;
    uint64_t bits = 0;
    for (int i = 2; i < 8; ++i) bits = bits << 8 | block[i];
    for (int i = 0; i < 16; ++i) {
        const int k = int(bits >> (45 - 3 * i)) & 7;
        const int x = i / 4, y = i % 4;
        out[y * 4 + x] = value(is_signed, base, mult, table, k);
    }
}

/* Encodes 16 target values (pixel order y * 4 + x, 11-bit units: unsigned 0..2047, signed
 * -1023..1023, fractions allowed) into one block.  For every table: the multiplier that spans the
 * block's range and the base that centres it; then the neighbouring bases and multipliers of the
 * best table, and the other tables at the best base and multiplier. */
inline void encode(const float in[16], bool is_signed, uint8_t* block) {
    /* Distinct values with their counts: BC4 data has at most eight. */
    float v[16];
    float count[16];
    int n = 0;
    for (int i = 0; i < 16; ++i) {
        int j = 0;
        while (j < n && v[j] != in[i]) ++j;
        if (j == n) { v[n] = in[i]; count[n++] = 1; } else count[j] += 1;
    }
    float lo = v[0], hi = v[0];
    for (int j = 1; j < n; ++j) { lo = std::min(lo, v[j]); hi = std::max(hi, v[j]); }
    const int bmin = is_signed ? -127 : 0, bmax = is_signed ? 127 : 255;
    const float offset = is_signed ? 0.f : 4.f;
    int best_base = 0, best_mult = 0, best_table = 13;
    float best = 1e30f;
    if (hi - lo < 0.5f) {
        /* flat block: table 13 has a zero modifier and steps of one at multiplier 0 (1/8) */
        best_base = clampi(int(std::lround((lo - offset) / 8.f)), bmin, bmax);
    } else {
        auto consider = [&](int base, int mult, int table) {
            base = clampi(base, bmin, bmax);
            mult = clampi(mult, 0, 15);
            float palette[8];
            for (int k = 0; k < 8; ++k) palette[k] = float(value(is_signed, base, mult, table, k));
            float total = 0;
            for (int j = 0; j < n && total < best; ++j) {
                float e = 1e30f;
                for (int k = 0; k < 8; ++k) { const float d = v[j] - palette[k]; e = std::min(e, d * d); }
                total += e * count[j];
            }
            if (total < best) { best = total; best_base = base; best_mult = mult; best_table = table; }
        };
        for (int t = 0; t < 16 && best > 0; ++t) {
            const int mmin = TABLE[t][3], mmax = TABLE[t][7];
            const float want = (hi - lo) / (float(mmax - mmin) * 8.f);
            const int m = want < 0.0625f ? 0 : std::max(1, int(std::lround(want)));
            const float scale = m ? float(m) * 8.f : 1.f;
            const float centre = (lo + hi) * 0.5f - float(mmax + mmin) * 0.5f * scale;
            consider(int(std::lround((centre - offset) / 8.f)), m, t);
        }
        const int b0 = best_base, m0 = best_mult, t0 = best_table;
        for (int db = -1; db <= 1 && best > 0; ++db)
            for (int dm = -1; dm <= 1; ++dm)
                if (db || dm) consider(b0 + db, m0 + dm, t0);
        const int b1 = best_base, m1 = best_mult, t1 = best_table;
        for (int t = 0; t < 16 && best > 0; ++t) if (t != t1) consider(b1, m1, t);
    }
    /* indices */
    float palette[8];
    for (int k = 0; k < 8; ++k) palette[k] = float(value(is_signed, best_base, best_mult, best_table, k));
    uint64_t bits = 0;
    for (int i = 0; i < 16; ++i) {
        const int x = i / 4, y = i % 4;
        const float target = in[y * 4 + x];
        int pick = 0;
        float pick_err = 1e30f;
        for (int k = 0; k < 8; ++k) {
            const float d = target - palette[k];
            if (d * d < pick_err) { pick_err = d * d; pick = k; }
        }
        bits = bits << 3 | uint64_t(pick);
    }
    block[0] = uint8_t(best_base);
    block[1] = uint8_t(best_mult << 4 | best_table);
    for (int i = 0; i < 6; ++i) block[2 + i] = uint8_t(bits >> (40 - 8 * i));
}

/* ------------------------------------------------------------------ BC4 / BC5 source channels */
/* One BC4 channel block (8 bytes) as 16 values in pixel order y * 4 + x: unsigned 0..255, signed
 * -127..127 (D3D: -128 reads as -127), with the palette's fractions kept. */
inline void bc4_channel(const uint8_t* block, bool is_signed, float out[16]) {
    float r0, r1;
    bool eight;
    if (is_signed) {
        int a = int8_t(block[0]), b = int8_t(block[1]);
        eight = a > b;
        r0 = float(std::max(a, -127)); r1 = float(std::max(b, -127));
    } else {
        eight = block[0] > block[1];
        r0 = block[0]; r1 = block[1];
    }
    float palette[8];
    palette[0] = r0; palette[1] = r1;
    if (eight) {
        for (int i = 1; i < 7; ++i) palette[1 + i] = ((7 - i) * r0 + i * r1) / 7.f;
    } else {
        for (int i = 1; i < 5; ++i) palette[1 + i] = ((5 - i) * r0 + i * r1) / 5.f;
        palette[6] = is_signed ? -127.f : 0.f;
        palette[7] = is_signed ? 127.f : 255.f;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(block[2 + i]) << (8 * i);
    for (int i = 0; i < 16; ++i) out[i] = palette[(bits >> (3 * i)) & 7];
}

/* Source BC4 value -> EAC 11-bit units (unsigned: 255 -> 2047; signed: 127 -> 1023). */
inline float to_eac(float v, bool is_signed) { return is_signed ? v * (1023.f / 127.f) : v * (2047.f / 255.f); }

/* One BC4 (8 bytes) or BC5 (16 bytes) block -> one or two EAC blocks. */
inline void bc_to_eac(const uint8_t* bc, int channels, bool is_signed, uint8_t* out) {
    for (int c = 0; c < channels; ++c) {
        float v[16];
        bc4_channel(bc + 8 * c, is_signed, v);
        for (float& x : v) x = to_eac(x, is_signed);
        encode(v, is_signed, out + 8 * c);
    }
}

}  // namespace prey_eac
