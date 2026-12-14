/* Archive hot paths. The PE uses little-endian words and Win64 zlib uLong fields. */

static uint32_t twofish_g(uint64_t key, uint32_t x) {
    return rd32(key + 4 * (x & 255)) ^ rd32(key + 0x400 + 4 * ((x >> 8) & 255)) ^
           rd32(key + 0x800 + 4 * ((x >> 16) & 255)) ^ rd32(key + 0xc00 + 4 * (x >> 24));
}

static void native_181B68450(CPU *c) {
    uint64_t in = c->rcx, out = c->rdx, key = c->r8;
    if (!in || !out || !key) { (prey_edition()->originals.twofish_block)(c); return; }
    uint64_t k = key + 0x1000;
    uint32_t a = rd32(in) ^ rd32(k), b = rd32(in + 4) ^ rd32(k + 4);
    uint32_t x = rd32(in + 8) ^ rd32(k + 8), y = rd32(in + 12) ^ rd32(k + 12);
    for (unsigned round = 0; round < 16; ++round) {
        uint32_t t1 = twofish_g(key, (b << 8) | (b >> 24));
        uint32_t sum = twofish_g(key, a) + t1;
        uint32_t u = x ^ (sum + rd32(k + 32 + 8 * round));
        uint32_t v = ((y << 1) | (y >> 31)) ^ (sum + t1 + rd32(k + 36 + 8 * round));
        x = a; y = b; a = (u >> 1) | (u << 31); b = v;
        if (round == 12) c->r10 = a;
        if (round == 13) c->r11 = a;
    }
    c->rcx = x ^ rd32(k + 16); c->rdx = y ^ rd32(k + 20);
    c->r8 = a ^ rd32(k + 24); c->r9 = b ^ rd32(k + 28);
    wr32(out, c->rcx); wr32(out + 4, c->rdx); wr32(out + 8, c->r8); wr32(out + 12, c->r9);
    c->rip = prey_edition()->addresses.native_twofish_block;
    c->rax = 0;
    c->rsp += 8;
}

typedef struct { uint64_t in; uint32_t hold, bits; } PakBits;

static inline void pak_fill(PakBits *b) {
    if (b->bits < 15) {
        b->hold |= (uint32_t)rd16(b->in) << b->bits;
        b->bits += 16;
        b->in += 2;
    }
}

static inline uint32_t pak_mask(unsigned bits) { return (1u << bits) - 1; }

static inline unsigned pak_extra(PakBits *b, unsigned n) {
    while (b->bits < n) {
        b->hold |= (uint32_t)rd8(b->in++) << b->bits;
        b->bits += 8;
    }
    unsigned value = b->hold & pak_mask(n);
    b->hold >>= n;
    b->bits -= n;
    return value;
}

/* The guest table builder stores op, bit count and 16-bit value in each entry. */
static inline uint32_t pak_code(PakBits *b, uint64_t table, uint32_t mask) {
    pak_fill(b);
    unsigned index = b->hold & mask;
    for (;;) {
        uint32_t entry = rd32(table + index * 4);
        unsigned bits = (entry >> 8) & 255, op = entry & 255;
        b->hold >>= bits;
        b->bits -= bits;
        if (!op || (op & (16 | 64))) return entry;
        index = (entry >> 16) + (b->hold & pak_mask(op));
    }
}

static void native_180E68A40(CPU *c) {
    uint64_t z = c->rcx, state = rd64(z + 40);
    uint32_t avail = rd32(z + 24);
    PakBits b = {rd64(z), rd32(state + 56), rd32(state + 60)};
    uint64_t out = rd64(z + 16), end = out + avail, in_end = b.in + rd32(z + 8);
    uint64_t begin = out - ((uint32_t)c->rdx - avail);
    uint64_t lens = rd64(state + 80), dists = rd64(state + 88);
    uint32_t lmask = pak_mask(rd32(state + 96)), dmask = pak_mask(rd32(state + 100));
    uint64_t error = 0;
    do {
        uint32_t code = pak_code(&b, lens, lmask);
        unsigned op = code & 255;
        if (!op) {
            wr8(out++, code >> 16);
            continue;
        }
        if (!(op & 16)) {
            if (op & 32) wr32(state, 11);
            else error = GVA(prey_edition()->addresses.inflate_bad_distance);
            break;
        }
        unsigned len = (code >> 16) + pak_extra(&b, op & 15);
        code = pak_code(&b, dists, dmask);
        if (!(code & 16)) { error = GVA(prey_edition()->addresses.inflate_bad_code); break; }
        unsigned dist = (code >> 16) + pak_extra(&b, code & 15);
        unsigned produced = (uint32_t)(out - begin);
        if (dist > produced) {
            unsigned back = dist - produced, size = rd32(state + 32), write = rd32(state + 40);
            if (back > rd32(state + 36)) { error = GVA(prey_edition()->addresses.inflate_distance_too_far); break; }
            uint64_t window = rd64(state + 48);
            unsigned pos = write >= back ? write - back : size - back + write;
            unsigned n = len < back ? len : back;
            unsigned first = n < size - pos ? n : size - pos;
            memcpy((void *)(uintptr_t)out, (void *)(uintptr_t)(window + pos), first);
            memcpy((void *)(uintptr_t)(out + first), (void *)(uintptr_t)window, n - first);
            out += n; len -= n;
        }
        /* LZ copies may consume bytes just emitted, including distance one. */
        while (len--) { wr8(out, rd8(out - dist)); ++out; }
    } while (b.in < in_end - 5 && out < end - 257);
    if (error) { wr64(z + 32, error); wr32(state, 27); }
    b.in -= b.bits / 8;
    b.bits %= 8;
    wr64(z, b.in); wr32(z + 8, in_end - b.in);
    wr64(z + 16, out); wr32(z + 24, end - out);
    wr32(state + 56, b.hold & pak_mask(b.bits)); wr32(state + 60, b.bits);
    c->rax = (uint32_t)(end - out); c->rcx = b.bits; c->rdx = z;
    c->r8 = out - 1; c->r9 = state; c->r11 = b.bits;
    c->rip = prey_edition()->addresses.native_inflate_fast;
    c->rsp += 8;
}
