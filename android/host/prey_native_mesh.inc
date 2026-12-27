/* MNM tile queries. All fixed point subtractions/multiplies wrap in 32 bits.
 * The tree and geometry remain owned (and synchronized) by the caller. */
#define MESH_IDS HOT_VA(0x180642350ull, 0x18065D5C0ull)
#define MESH_CLOSEST HOT_VA(0x1806414E0ull, 0x18065C750ull)
/* These are raw callees, not hooks. Keep symbol suffixes as in the
 * edition tables so direct_calls.py won't mark every chkstk call hosted. */
#define MESH_HELPERS(X) \
    X(vertices_fn, 000180642AD0, 00018065DD40) \
    X(point_fn,    00018060C270, 000180626A60) \
    X(probe_fn,    000181B776E0, 000181CA6880)

#ifdef PREY_NATIVE_BASE
extern void L_000180642350(CPU *), L_0001806414E0(CPU *);
#define MESH_BIND(name, base, moon) extern void L_##base(CPU *); \
    static inline PreyGuestFn mesh_##name(void) { return L_##base; }
extern void __real_L_000180642350(CPU *) __attribute__((weak));
extern void __real_L_0001806414E0(CPU *) __attribute__((weak));
static PreyGuestFn mesh_raw(uint64_t va) {
    switch (va) {
    case MESH_IDS: return __real_L_000180642350 ? __real_L_000180642350 : L_000180642350;
    case MESH_CLOSEST: return __real_L_0001806414E0 ? __real_L_0001806414E0 : L_0001806414E0;
    default: abort();
    }
}
#else
static inline PreyGuestFn mesh_raw(uint64_t va) { return hot_raw(va); }
#define MESH_BIND(name, base, moon) static inline PreyGuestFn mesh_##name(void) { \
    return hot_raw(HOT_VA(UINT64_C(0x##base), UINT64_C(0x##moon))); }
#endif
MESH_HELPERS(MESH_BIND)
#undef MESH_BIND
#undef MESH_HELPERS

typedef struct {
    uint64_t grid, out, limit, count;
    float area;
} MeshQuery;

static inline int mesh_emit(MeshQuery *q, uint32_t tile, unsigned index) {
    uint32_t id = (tile << 10) | (index & 1023);
    if (q->area > 0) {
        /* Re-decode the packed ID, even when either field truncated. The
         * fallback area is -1 in both images. COMISS/JB rejects unordered. */
        uint32_t t = id >> 10;
        if (!t) return 0;
        uint64_t tris = rd64(rd64(q->grid) + 80ull * (t - 1) + 8);
        if (!tris) return 0;
        uint32_t island = rd32(tris + 20 * (id & 1023) + 12);
        uint64_t areas = rd64(q->grid + 0x48);
        if (!island || island > (uint64_t)((int64_t)(rd64(q->grid + 0x50) - areas) >> 3)
            || !(rdss(areas + 8ull * (island - 1) + 4) >= q->area)) return 0;
    }
    wr32(q->out + q->count * 4, id);
    return ++q->count == q->limit;
}

typedef struct { uint16_t lo[3], hi[3]; } MeshBox;

#ifdef __aarch64__
/* LD3 (lane) takes exactly six bytes, including for the last vertex.
 * Interleave three independent gathers to hide the lane dependencies. */
static inline unsigned mesh_mask8(uint64_t tr, uint64_t v, const MeshBox *box) {
    uint16x8x3_t a = {0}, b = {0}, c = {0};
#define MESH_LOAD(i, j, x) x = vld3q_lane_u16((const uint16_t *)(uintptr_t) \
    (v + 6u * rd16(tr + 20*(i) + 2*(j))), x, i)
#define MESH_LANE(i) MESH_LOAD(i, 0, a); MESH_LOAD(i, 1, b); MESH_LOAD(i, 2, c)
    MESH_LANE(0); MESH_LANE(1); MESH_LANE(2); MESH_LANE(3);
    MESH_LANE(4); MESH_LANE(5); MESH_LANE(6); MESH_LANE(7);
#undef MESH_LANE
#undef MESH_LOAD
    uint16x8_t hit = {1,2,4,8,16,32,64,128};
    for (unsigned k = 0; k < 3; ++k) {
        uint16x8_t lo = vminq_u16(vminq_u16(a.val[k], b.val[k]), c.val[k]);
        uint16x8_t hi = vmaxq_u16(vmaxq_u16(a.val[k], b.val[k]), c.val[k]);
        hit = vandq_u16(hit, vcleq_u16(lo, vdupq_n_u16(box->hi[k])));
        hit = vandq_u16(hit, vcgeq_u16(hi, vdupq_n_u16(box->lo[k])));
    }
    return vaddvq_u16(hit);
}
#endif

static inline int mesh_hit(uint64_t tr, uint64_t v, const MeshBox *box) {
    uint64_t a = v + 6u * rd16(tr), b = v + 6u * rd16(tr+2), c = v + 6u * rd16(tr+4);
    for (unsigned k = 0; k < 3; ++k) {
        unsigned x = rd16(a+2*k), y = rd16(b+2*k), z = rd16(c+2*k);
        unsigned lo = box->lo[k], hi = box->hi[k];
        if ((x < lo && y < lo && z < lo) || (x > hi && y > hi && z > hi)) return 0;
    }
    return 1;
}

static int mesh_tile(MeshQuery *q, uint32_t id, const uint32_t pos[3],
                     const uint32_t size[3], const uint32_t box[6]) {
    uint64_t tile = rd64(q->grid) + 80ull * (id-1);
    MeshBox local;
    for (unsigned k = 0; k < 3; ++k) {
        uint32_t origin = size[k] * pos[k];
        int32_t lo = (int32_t)(box[k] - origin), hi = (int32_t)(box[k+3] - origin);
        if (hi > (int32_t)size[k]) hi = (int32_t)size[k];
        /* Move the shift from each vertex to the query. Inverted boxes
         * are legal: do not discard them just because lo > hi. */
        if (hi < 0 || lo > 65535*16) return 0;
        local.lo[k] = lo <= 0 ? 0 : (lo + 15) >> 4;
        local.hi[k] = hi >= 65535*16 ? 65535 : hi >> 4;
    }
    unsigned n = rd16(tile+0x2c);
    if (n) {
        uint64_t nodes = rd64(tile+0x18);
        for (unsigned i = 0; i < n;) {
            uint64_t p = nodes + 14*i;
            unsigned tag = rd16(p);
            int hit = 1;
            for (unsigned k = 0; k < 3; ++k)
                if (rd16(p+8+2*k) < local.lo[k] || rd16(p+2+2*k) > local.hi[k]) hit = 0;
            if (hit && (tag & 1) && mesh_emit(q, id, tag >> 1)) return 1;
            i += hit || (tag & 1) ? 1 : tag >> 1;
        }
        return 0;
    }
    n = rd16(tile+0x28);
    if (!n) return 0;
    uint64_t tr = rd64(tile+8), v = rd64(tile+16);
    unsigned i = 0;
    /* No vertex-count clamp. Never gather across a possible early return. */
    while (i+8 <= n && q->limit - q->count >= 8) {
#ifdef __aarch64__
        unsigned mask = mesh_mask8(tr+20*i, v, &local);
#else
        unsigned mask = 0;
        for (unsigned j = 0; j < 8; ++j) mask |= mesh_hit(tr+20*(i+j), v, &local) << j;
#endif
        while (mask) {
            if (mesh_emit(q, id, i + __builtin_ctz(mask))) return 1;
            mask &= mask - 1;
        }
        i += 8;
    }
    for (; i < n; ++i)
        if (mesh_hit(tr+20*i, v, &local) && mesh_emit(q, id, i)) return 1;
    return 0;
}

static uint32_t mesh_lookup(uint64_t grid, uint32_t key) {
    uint64_t head = rd64(grid+0x38), best = head, p = rd64(head+8);
    while (!rd8(p+0x19)) {
        if (rd32(p+0x1c) < key) p = rd64(p+16);
        else { best = p; p = rd64(p); }
    }
    return best != head && rd32(best+0x1c) == key ? rd32(best+0x20) : 0;
}

/* Return false before writing anything for exceptional IDIV or wrapping
 * loop bounds. Let the original handle those, including its guest faults. */
static int mesh_query(MeshQuery *q, const uint32_t box[6]) {
    uint32_t size[3], first[3], last[3], p[3];
    for (unsigned k = 0; k < 3; ++k) {
        size[k] = rd32(q->grid+0x9c+4*k) << 15;
        if (!(int32_t)size[k]) return 0;
        int64_t lo = (int32_t)box[k], hi = (int32_t)box[k+3];
        first[k] = (int32_t)((lo < 0 ? 0 : lo << 15) / (int32_t)size[k]) >> 15;
        last[k] = (int32_t)((hi < 0 ? 0 : hi << 15) / (int32_t)size[k]) >> 15;
        if (last[k] == UINT32_MAX) return 0;
    }
    for (p[1] = first[1]; p[1] <= last[1]; ++p[1])
        for (p[0] = first[0]; p[0] <= last[0]; ++p[0])
            for (p[2] = first[2]; p[2] <= last[2]; ++p[2]) {
                uint32_t key = (p[2]<<22) | ((p[1]&2047)<<11) | (p[0]&2047);
                uint32_t id = mesh_lookup(q->grid, key);
                if (id && mesh_tile(q, id, p, size, box)) return 1;
            }
    return 1;
}

/* Each restoring sqrt loop consumes 40 bit pairs of 2*sum, then
 * discards one root bit. Equivalently floor(sqrt(sum << 15)).
 * sum <= 3*2^47. Correct the FP seed in integers even at square boundaries. */
static inline int32_t mesh_distance(uint64_t sum) {
    uint64_t n = sum << 15;
    uint64_t r = (uint64_t)sqrt((double)n);
    if (r*r > n) --r;
    else if ((r+1)*(r+1) <= n) ++r;
    return (int32_t)r;
}

static inline uint64_t mesh_square(int32_t d) {
    return ((int64_t)d * d) >> 15;
}

typedef struct {
    uint32_t id;
    int32_t distance;
    uint32_t xyz[3];
} MeshBest;

static void mesh_home(CPU *c) {
    wr64(c->rsp+32, c->r9);
    wr64(c->rsp+24, c->r8);
    wr64(c->rsp+16, c->rdx);
    wr64(c->rsp+8, c->rcx);
}

static inline int mesh_overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
    return n && m && (a <= b ? b-a < n : a-b < m);
}

/* Output is separately allocated from the navigation tree, tiles and geometry. */
static inline int mesh_ids_safe(const CPU *c) {
    uint64_t out = c->r8, n = c->r9, grid = c->rcx;
    if (!n || n > UINT64_MAX/4 || out > UINT64_MAX-4*n) return 0;
    n *= 4;
    if (mesh_overlap(out,n,c->rdx,24) || mesh_overlap(out,n,c->rsp-0x158,0x184) ||
        mesh_overlap(out,n,grid,0xa8) ||
        mesh_overlap(c->rsp+8,32,c->rdx,24) ||
        mesh_overlap(c->rsp+8,32,grid,0xa8)) return 0;
    uint64_t areas = rd64(grid+0x48), end = rd64(grid+0x50), head = rd64(grid+0x38);
    return end >= areas && !mesh_overlap(out,n,areas,end-areas) &&
        !mesh_overlap(out,n,head,40);
}

enum { MESH_FRAME = 0x10e8, MESH_MAX = 1024 };
static int mesh_closest(CPU *c, MeshBest *result, MeshQuery *q, uint8_t *stale) {
    uint64_t e = c->rsp, sp = e - MESH_FRAME;
    uint64_t grid = c->rcx, pos = c->rdx;
    uint32_t down = rd32(c->r8), up = rd32(c->r9), radius = rd32(rd64(e+40));
    uint32_t x = rd32(pos), y = rd32(pos+4), z = rd32(pos+8);
    uint32_t box[6] = {x-radius,y-radius,z-down, x+radius,y+radius,z+up};
    mesh_home(c);
    c->rsp = e-64;
    c->rax = 0x10a8;
    push64(c, MESH_CLOSEST+0x2a);
    mesh_probe_fn()(c);
    c->rsp = sp;
    /* A failed first vertex decode leaves B/C unchanged. Snapshot those
     * bytes only after chkstk has touched the guest pages. */
    if (stale) memcpy(stale, (void *)(uintptr_t)(sp+0x80), 32);
    memcpy((void *)(uintptr_t)(sp+0x50), box, sizeof box);
    *q = (MeshQuery){grid, sp+0xa0, MESH_MAX, 0, rdss(e+64)};
    if (!mesh_query(q, box)) return 0;
    wr64(sp+0x78, q->count);
    MeshBest inside = {.distance=INT32_MAX}, outside = {.distance=INT32_MAX};
    PreyGuestFn vertices = mesh_vertices_fn(), point = mesh_point_fn();
    for (unsigned i = 0; i < q->count; ++i) {
        uint32_t id = rd32(q->out+4*i);
        /* Keep both helpers and their exact guest scratch addresses. Like
         * the caller, ignore AL from the vertex decoder on an invalid ID. */
        c->rcx = grid; c->rdx = id; c->r8 = sp+0x50; c->r9 = sp+0x90;
        wr64(sp+0x20, sp+0x80);
        push64(c, MESH_CLOSEST+0xfd);
        vertices(c);
        c->rcx = sp+0x68; c->rdx = pos; c->r8 = sp+0x50; c->r9 = sp+0x90;
        wr64(sp+0x20, sp+0x80);
        push64(c, MESH_CLOSEST+0x124);
        point(c);
        uint32_t px = rd32(sp+0x68), py = rd32(sp+0x6c), pz = rd32(sp+0x70);
        int32_t dz = (int32_t)(pz-z);
        uint64_t xy = mesh_square(px-x) + mesh_square(py-y);
        int32_t d = mesh_distance(xy + mesh_square(dz));
        if (d < 0) continue;
        MeshBest *best = dz >= (int32_t)(0u-down) && dz <= (int32_t)up &&
                         mesh_distance(xy) <= (int32_t)radius ? &inside : &outside;
        if (d < best->distance) *best = (MeshBest){id, d, {px,py,pz}};
    }
    *result = inside.id ? inside : outside;
    c->rax = result->id;
    c->rsp = e+8;
    return 1;
}

static int mesh_ids(CPU *c, uint64_t out, MeshQuery *q) {
    uint32_t box[6];
    /* Dead saved-register spills and volatile state intentionally stay lifted. */
    mesh_home(c);
    memcpy(box, (const void *)(uintptr_t)c->rdx, sizeof box);
    *q = (MeshQuery){c->rcx, out, c->r9, 0, rdss(c->rsp+40)};
    if (!mesh_query(q, box)) return 0;
    c->rax = q->count;
    c->rsp += 8;
    return 1;
}

static void mesh_store(uint64_t e, const MeshBest *best) {
    if (best->id) {
        uint64_t distance = rd64(e+48);
        if (distance) wr32(distance, best->distance);
        uint64_t point = rd64(e+56);
        if (point) memcpy((void *)(uintptr_t)point, best->xyz, 12);
    }
}

/* Each entry qualifies independently. Only one verifier per entry at
 * a time. Contending calls use the oracle, never an unqualified kernel.
 * A mismatch disables both entries for the remainder of this process. */
enum { MESH_TRIALS = 32 };
static int mesh_trials[2], mesh_failed;
static _Thread_local int mesh_in_oracle;
static void mesh_original(CPU *c, int closest) {
    ++mesh_in_oracle;
    mesh_raw(closest ? MESH_CLOSEST : MESH_IDS)(c);
    --mesh_in_oracle;
}

static __attribute__((noinline)) void mesh_verify(CPU *c, int closest, int done) {
    uint64_t e = c->rsp, sp = e-MESH_FRAME;
    uint32_t ids[MESH_MAX];
    uint8_t stale[32];
    CPU trial = *c;
    MeshQuery q;
    MeshBest best;
    _Alignas(8) uint8_t outputs[64] = {0};
    uint32_t distance = 0, point[3] = {0};
    uint64_t d = closest ? rd64(e+48) : 0, p = closest ? rd64(e+56) : 0;
    wr64((uintptr_t)outputs+48, d ? (uintptr_t)&distance : 0);
    wr64((uintptr_t)outputs+56, p ? (uintptr_t)point : 0);
    int ran = closest ? mesh_closest(&trial, &best, &q, stale)
                      : mesh_ids(&trial, (uintptr_t)ids, &q);
    if (closest) {
        if (ran) memcpy(ids, (void *)(uintptr_t)q.out, q.count*4);
        memcpy((void *)(uintptr_t)(sp+0x80), stale, sizeof stale);
        if (ran) mesh_store((uintptr_t)outputs, &best);
    }
    uint64_t actual = closest ? sp+0xa0 : c->r8;
    mesh_original(c, closest);
    if (ran) {
        uint64_t count = closest ? rd64(sp+0x78) : c->rax;
        int ok = trial.rax == c->rax && test_same_exit(&trial, c) && count == q.count &&
                 (!count || !memcmp(ids, (void *)(uintptr_t)actual, count*4));
        if (closest && best.id) {
            if ((d && memcmp((void *)(uintptr_t)d, &distance, 4)) ||
                (p && memcmp((void *)(uintptr_t)p, point, 12))) ok = 0;
        }
        ++done;
        if (!ok) __atomic_store_n(&mesh_failed, 1, __ATOMIC_RELEASE);
        if (!ok || done == MESH_TRIALS)
            fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=MESH entry=0x%llX cases=%d %s\n",
                    (unsigned long long)(closest ? MESH_CLOSEST : MESH_IDS), done, ok ? "PASS" : "FAIL disabled");
    }
    __atomic_store_n(&mesh_trials[closest], done, __ATOMIC_RELEASE);
}

static void mesh_entry(CPU *c, int closest) {
    if (native_testing || mesh_in_oracle || !native_use(K_MESH) ||
        __atomic_load_n(&mesh_failed, __ATOMIC_ACQUIRE)) {
        mesh_original(c, closest);
        return;
    }
    uint64_t d = closest ? rd64(c->rsp+48) : 0, p = closest ? rd64(c->rsp+56) : 0;
    if (!closest ? !mesh_ids_safe(c) :
        (mesh_overlap(d,d ? 4 : 0,p,p ? 12 : 0) ||
         mesh_overlap(d,d ? 4 : 0,c->rsp-MESH_FRAME,MESH_FRAME+72) ||
         mesh_overlap(p,p ? 12 : 0,c->rsp-MESH_FRAME,MESH_FRAME+72))) {
        mesh_original(c, closest);
        return;
    }
    int done = __atomic_load_n(&mesh_trials[closest], __ATOMIC_ACQUIRE);
    if (done != MESH_TRIALS) {
        /* Zero is an unlimited writer in the guest. Never substitute a
         * bounded shadow buffer for that call, or for larger requests. */
        if (done >= 0 && (closest || (c->r9 && c->r9 <= MESH_MAX)) &&
            __atomic_compare_exchange_n(&mesh_trials[closest], &done, -1, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            mesh_verify(c, closest, done);
        else mesh_original(c, closest);
        return;
    }
    MeshQuery q;
    if (!closest) {
        if (!mesh_ids(c, c->r8, &q)) mesh_original(c, 0);
        return;
    }
    CPU original = *c;
    MeshBest best;
    if (!mesh_closest(c, &best, &q, NULL)) {
        *c = original;
        mesh_original(c, 1);
    } else mesh_store(original.rsp, &best);
}
