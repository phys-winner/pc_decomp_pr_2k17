/* The >10000-node fallback of the volume path search. The real open
 * vector, clock budget, map updates and path reconstruction stay lifted.
 * Keep no pointers or cached costs across queries: the job can migrate,
 * and a relaxation may lower a cost without changing the map size. */
#define PATH_WALK   HOT_VA(0x1805FA161ull, 0x1806146E1ull)
#define PATH_INSERT HOT_VA(0x1805FC560ull, 0x180616AE0ull)
#define PATH_RESUME (PATH_WALK + 0x163)

#ifdef PREY_NATIVE_BASE
extern void L_0001805FA161(CPU *), L_0001805FC560(CPU *), L_0001805FA2C4(CPU *);
extern void __real_L_0001805FA161(CPU *) __attribute__((weak));
extern void __real_L_0001805FC560(CPU *) __attribute__((weak));
static inline PreyGuestFn path_raw(uint64_t va) {
    if (va == PATH_WALK) return __real_L_0001805FA161 ? __real_L_0001805FA161 : L_0001805FA161;
    if (va == PATH_INSERT) return __real_L_0001805FC560 ? __real_L_0001805FC560 : L_0001805FC560;
    return L_0001805FA2C4;
}
#else
#define path_raw hot_raw
#endif

typedef struct { uint64_t node, rank; } PathVisit;
typedef struct { uint64_t value; float cost; } PathPick;

/* Give the root rank 1/2 of the unsigned range and halve the spacing
 * at each level. All left descendants sort before their parent, all
 * right descendants after it. This lets us issue independent loads for
 * a batch of nodes instead of serially chasing inorder successors.
 *
 * COMISS/JAE changes the pointer on strict improvement only. MINSS
 * takes the *last* equal operand (observable for +/-0). An unordered
 * pair resets both, so leave NaNs to the actual ordered walk. All exits
 * to the lift are before any guest write. */
static __attribute__((noinline)) int path_minimum(uint64_t head, uint64_t count,
                                                  float seed, PathPick *pick) {
    enum { BATCH = 24, CAP = 512 };
    PathVisit stack[CAP], batch[BATCH];
    if (!head) return 0;
    uint64_t root = rd64(head+8);
    if (!count || !root || root == head || __builtin_isnan(seed)) return 0;
    stack[0] = (PathVisit){root, UINT64_C(1)<<63};
    unsigned pending = 1;
    uint64_t winner = 0, first = 0, last = 0;
    float best = seed;
    while (pending) {
        unsigned n = pending < BATCH ? pending : BATCH;
        if (count < n || pending + n > CAP) return 0;
        count -= n;
        pending -= n;
        memcpy(batch, stack+pending, n*sizeof(*batch));
        for (unsigned i = 0; i < n; ++i) {
            uint64_t node = batch[i].node, rank = batch[i].rank;
            uint64_t delta = (rank & (0-rank)) >> 1;
            if (!node || rd8(node+0x19) || !delta) return 0;
            uint64_t left = rd64(node), right = rd64(node+16);
            if (!left || !right) return 0;
            float cost = rdss(node+0xe0);
            if (__builtin_isnan(cost)) return 0;
            /* Both children are valid pointers, including the shared nil
             * sentinel. The node header and the cost are separate lines. */
            __builtin_prefetch((void *)(uintptr_t)left, 0, 3);
            __builtin_prefetch((void *)(uintptr_t)right, 0, 3);
            if (left != head) {
                __builtin_prefetch((void *)(uintptr_t)(left+0xe0), 0, 3);
                stack[pending++] = (PathVisit){left, rank-delta};
            }
            if (right != head) {
                __builtin_prefetch((void *)(uintptr_t)(right+0xe0), 0, 3);
                stack[pending++] = (PathVisit){right, rank+delta};
            }
            if (cost < best) {
                first = last = rank;
                winner = node+0x40;
                best = cost;
            } else if (cost == best) {
                if (rank < first) { first = rank; winner = node+0x40; }
                if (rank > last) { last = rank; best = cost; }
            }
        }
    }
    if (count || !winner) return 0;
    *pick = (PathPick){winner, best};
    return 1;
}

enum { PATH_TRIALS = 32, PATH_SHADOW = 4096 };
static int path_trials; /* -1 verifying, -2 failed */
static _Thread_local struct {
    uint64_t sp, base, size, value;
    PathPick pick;
    CPU entry, trial, inserted, inserting;
    _Alignas(16) uint8_t frame[PATH_SHADOW], output[48];
    int seen;
} path_check;

static uint64_t path_shadow_address(uint64_t a) {
    return a-path_check.base < path_check.size ?
        (uintptr_t)path_check.frame+a-path_check.base : a;
}

static void path_shadow_insert(CPU *c) {
    const CPU *actual = &path_check.inserting;
    int ok = c->r9 == actual->r9 && c->r9 == path_check.pick.value &&
        c->xmm[9].u32[0] == actual->xmm[9].u32[0] &&
        c->rcx == actual->rcx && c->rdx == path_shadow_address(actual->rdx) &&
        c->r8 == path_shadow_address(actual->r8) && c->rax == actual->rax &&
        c->r13 == actual->r13 && c->r15 == actual->r15 &&
        !memcmp(&c->xmm[0], &actual->xmm[0], sizeof(XMM)) &&
        !memcmp((void *)(uintptr_t)c->rsp, (void *)(uintptr_t)actual->rsp, 8) &&
        !memcmp((void *)(uintptr_t)(c->rsp+0x60),
                (void *)(uintptr_t)(actual->rsp+0x60), 0x24);
    path_check.seen = ok ? 1 : -1;
    /* Replay only the oracle's insert result. Allocation and map mutation
     * happen once, in the oracle, never from the shadow execution. */
    *c = path_check.inserted;
    memcpy(path_check.frame, (void *)(uintptr_t)path_check.base, path_check.size);
    c->rsp = path_shadow_address(c->rsp);
    c->rbp = path_shadow_address(c->rbp);
    wr64(c->rbp-0x78, (uintptr_t)path_check.output);
}

/* 1806147A4..180614843. Pass the selected value in R9 exactly as the
 * guest does. The insert routine consumes the temporary goal key in RDX.
 * In particular it does NOT replace that key with the selected node. */
static void path_finish(CPU *c, PathPick pick) {
    uint64_t sp = c->rsp, bp = c->rbp;
    c->rip = PATH_WALK;
    c->r15 = c->xmm[10].u32[0];
    c->r13 = 0;
    c->r9 = pick.value;
    c->xmm[9].f32[0] = pick.cost;
    c->r8 = bp-0x78;
    c->rdx = sp+0x58;
    c->rcx = c->r14;
    wr32(sp+0x60, rd32(bp-0x80));
    c->rax = rd32(bp+0xa8);
    wr32(sp+0x64, c->xmm[10].u32[3]);
    wr32(sp+0x6c, c->xmm[11].u32[1]);
    c->xmm[0] = (XMM){0};
    c->xmm[0].u64[0] = rd64(bp+0xa0);
    wr64(sp+0x70, c->xmm[0].u64[0]);
    wr32(sp+0x68, c->xmm[11].u32[0]);
    wr64(bp-0x78, 0);
    wr64(sp+0x58, c->xmm[10].u64[0]);
    wr32(sp+0x78, c->rax);
    push64(c, PATH_WALK+0x125);
    if (c == &path_check.trial) path_shadow_insert(c);
    else path_raw(PATH_INSERT)(c);

    c->rax = rd64(bp-0x78);
    uint64_t xy = rd64(sp+0x70);
    c->rcx = rd32(sp+0x78);
    c->rdx = rd32(bp-0x48);
    c->xmm[1] = rdxm(sp+0x68);
    wr32(bp-0x48, c->rcx);
    memcpy((void *)(uintptr_t)(c->rax+0x24), &xy, sizeof xy);
    c->xmm[0] = rdxm(sp+0x58);
    wr32(c->rax+0x2c, c->rcx);
    wrxm(c->rax, c->xmm[10]);
    wrxm(bp-0x68, c->xmm[0]);
    c->r8 = rd32(bp-0x60);
    wrxm(c->rax+0x10, c->xmm[11]);
    wr32(c->rax+0x20, c->rdx);
    wrxm(bp-0x58, c->xmm[1]);
    if (c != &path_check.trial) path_raw(PATH_RESUME)(c);
}

/* Replay the finish into a private frame/value at the insert boundary,
 * then compare the final bytes after the oracle returns. The oracle alone
 * performs allocation and continuation; a missing insert hook fails closed. */
static void path_insert_entry(CPU *c) {
    if (path_check.sp && c->rsp == path_check.sp && rd64(c->rsp) == PATH_WALK+0x125) {
        path_check.inserting = *c;
        path_raw(PATH_INSERT)(c);
        path_check.inserted = *c;
        path_check.value = rd64(c->rbp-0x78);
        memcpy(path_check.output, (void *)(uintptr_t)path_check.value, sizeof path_check.output);
        path_check.trial = path_check.entry;
        path_check.trial.rsp = path_shadow_address(path_check.trial.rsp);
        path_check.trial.rbp = path_shadow_address(path_check.trial.rbp);
        path_finish(&path_check.trial, path_check.pick);
        return;
    }
    path_raw(PATH_INSERT)(c);
}

/* The sampling profile has no entity IDs. Only the known two-call chain
 * has the enclosing job layout (entity at +9c, path +188, work +220).
 * Check the saved return addresses and both arguments before reading it. */
static int path_trace;
static void path_trace_job(const CPU *c) {
    static unsigned samples;
    uint64_t e = c->rbp+0x3f8, w = c->r14;
    if (rd64(e) != HOT_VA(0x1805FF727ull, 0x180619AE7ull) ||
        rd64(e+0xf0) != HOT_VA(0x180631FDEull, 0x18064D68Eull) ||
        rd64(e+0x18)+0x18 != w || rd64(e+0x20)+0xb0 != w) return;
    unsigned n = __atomic_fetch_add(&samples, 1, __ATOMIC_RELAXED);
    if (n >= 128) return;
    fprintf(stderr, "PREY_PATHFINDER case=%u entity=%u goal=%u/%u/%u steps=%u nodes=%llu open=%llu "
                    "used=%lld budget=%lld\n", n, rd32(w-0x238+0x9c), rd32(c->r12+0x14),
            rd32(c->r12+0x18), rd32(c->r12+0x1c), rd32(w+0x24),
            (unsigned long long)rd64(w+0x58),
            (unsigned long long)((rd64(w+0x40)-rd64(w+0x38))/56),
            (long long)rd64(w+8), (long long)rd64(w));
}

static void path_walk_entry(CPU *c) {
    int done = __atomic_load_n(&path_trials, __ATOMIC_ACQUIRE);
    int use_path = !native_testing && native_use(K_PATHFINDER);
    if (!native_testing && path_trace) path_trace_job(c);
    if (done < 0 || !use_path ||
        (c->xmm[10].u32[0] == rd32(c->r12+0x14) &&
         c->xmm[10].u32[1] == rd32(c->r12+0x18) &&
         (uint32_t)c->r8 == rd32(c->r12+0x1c))) {
        path_raw(PATH_WALK)(c);
        return;
    }
    PathPick pick;
    if (!path_minimum(rd64(c->r14+0x50), rd64(c->r14+0x58), c->xmm[9].f32[0], &pick)) {
        path_raw(PATH_WALK)(c);
        return;
    }
    if (done == PATH_TRIALS) {
        path_finish(c, pick);
        return;
    }
    if (!__atomic_compare_exchange_n(&path_trials, &done, -1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        path_raw(PATH_WALK)(c);
        return;
    }
    path_check.pick = pick;
    path_check.sp = c->rsp-8;
    path_check.base = c->rsp-8 < c->rbp-0x80 ? c->rsp-8 : c->rbp-0x80;
    uint64_t end = c->rsp+0x84 > c->rbp+0xac ? c->rsp+0x84 : c->rbp+0xac;
    path_check.size = end-path_check.base;
    if (path_check.size > sizeof path_check.frame) {
        memset(&path_check, 0, sizeof path_check);
        __atomic_store_n(&path_trials, done, __ATOMIC_RELEASE);
        path_raw(PATH_WALK)(c);
        return;
    }
    path_check.entry = *c;
    memcpy(path_check.frame, (void *)(uintptr_t)path_check.base, path_check.size);
    path_check.seen = 0;
    path_raw(PATH_WALK)(c);
    int ok = path_check.seen == 1 &&
        !memcmp(path_check.output, (void *)(uintptr_t)path_check.value, sizeof path_check.output) &&
        !memcmp((void *)(uintptr_t)(path_check.trial.rbp-0x68),
                (void *)(uintptr_t)(path_check.entry.rbp-0x68), 32) &&
        rd32(path_check.trial.rbp-0x48) == rd32(path_check.entry.rbp-0x48) &&
        /* These continuation inputs also have independent oracle-written
         * copies. Check the registers, not just the predicted stores. */
        path_check.trial.rax == (uintptr_t)path_check.output &&
        path_check.trial.rsp == path_shadow_address(path_check.entry.rsp) &&
        path_check.trial.r8 == rd32(path_check.entry.rbp-0x60) &&
        path_check.trial.rcx == rd32(path_check.entry.rbp-0x48) &&
        path_check.trial.rdx == rd32(path_check.value+0x20) &&
        !memcmp(&path_check.trial.xmm[0],
                (void *)(uintptr_t)(path_check.entry.rbp-0x68), sizeof(XMM)) &&
        !memcmp(&path_check.trial.xmm[1],
                (void *)(uintptr_t)(path_check.entry.rbp-0x58), sizeof(XMM));
    int observed = path_check.seen;
    memset(&path_check, 0, sizeof path_check);
    ++done;
    if (!ok || done == PATH_TRIALS)
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=PATHFINDER entry=0x%llX cases=%d observed=%d %s\n",
                (unsigned long long)PATH_WALK, done, observed, ok ? "PASS" : "FAIL disabled");
    __atomic_store_n(&path_trials, ok ? done : -2, __ATOMIC_RELEASE);
}
#undef path_raw
