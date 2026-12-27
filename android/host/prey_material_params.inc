/* Material constants by name. Every frame the render thread refills the constant buffer of each
 * material with animated parts (CShaderResources::UpdateConstants), and for every float of every
 * shader parameter the guest prints "__%u", searches it in the parameter's name, copies the
 * component name behind it and compares it with each public parameter by _stricmp: 3.5 % of the
 * render thread in a fight. The two leaf functions are done here:
 *   MAT_NAME(param, i, string)        name of component i: the text behind "__i" up to "__", a
 *                                     blank or the end; an empty string when there is none
 *   MAT_FIND(name, params, out, i)    value of the parameter with that name, 0 = there is none
 * debug.prey.native_off=MATPARAM keeps the lifted functions. */
#define MAT_NAME HOT_VA(0x1810561C0ull, 0x181079920ull)
#define MAT_FIND HOT_VA(0x181044440ull, 0x1810678D0ull)
enum { MAT_KIND_NAME, MAT_KIND_FIND, MAT_KINDS, MAT_TRIALS = 256, MAT_PARAM_BYTES = 72, MAT_PARAM_TYPE = 32, MAT_PARAM_VALUE = 40 };

static inline uint32_t mat_u32(uint64_t p) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)p, 4); return v; }
static inline uint64_t mat_u64(uint64_t p) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)p, 8); return v; }
/* ASCII letters of eight bytes to lower case, every other byte as it is (_stricmp of this port). */
static inline uint64_t mat_fold(uint64_t w) {
    const uint64_t one = UINT64_C(0x0101010101010101), low = w & (one * 0x7F);
    const uint64_t upper = ((low + one * (0x80 - 'A')) ^ (low + one * (0x7F - 'Z'))) & ~w & (one * 0x80);
    return w | upper >> 2;
}
static inline unsigned mat_fold1(unsigned char a) { return a >= 'A' && a <= 'Z' ? a + 32u : a; }

/* The first parameter with this name, or 0. params -> array, its length in the word before it. */
static uint64_t mat_find(uint64_t name, uint64_t params) {
    const uint64_t array = mat_u64(params);
    const uint32_t count = mat_u32(array - 4) & 0x7FFFFFFFu;
    const unsigned char *want = (const unsigned char *)(uintptr_t)name;
    uint64_t head = 0, mask = 0;
    unsigned n = 0;
    for (; n < 8; ++n) {
        head |= (uint64_t)mat_fold1(want[n]) << (8 * n);
        mask |= UINT64_C(0xFF) << (8 * n);
        if (!want[n]) break;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint64_t p = array + (uint64_t)i * MAT_PARAM_BYTES;
        const uint64_t w = mat_u64(p);
        if ((w ^ head) & mask & ~UINT64_C(0x2020202020202020)) continue;     /* more than the case differs */
        if ((mat_fold(w) ^ head) & mask) continue;
        if (n < 8) return p;
        const unsigned char *have = (const unsigned char *)(uintptr_t)p;
        for (size_t k = 8;; ++k) {
            if (mat_fold1(have[k]) != mat_fold1(want[k])) break;
            if (!want[k]) return p;
        }
    }
    return 0;
}

/* Writes the value the way the guest does and returns its result. */
static uint32_t mat_value(uint64_t p, uint32_t *out, int64_t component) {
    if (!p) return 0;
    float number;
    switch (mat_u32(p + MAT_PARAM_TYPE)) {
    case 0: case 7: return 0;                                               /* unknown, string */
    case 3: number = (float)(int16_t)mat_u32(p + MAT_PARAM_VALUE); memcpy(out + component, &number, 4); break;
    case 4: case 10: number = (float)(int32_t)mat_u32(p + MAT_PARAM_VALUE); memcpy(out + component, &number, 4); break;
    case 5: case 6: out[component] = mat_u32(p + MAT_PARAM_VALUE); break;
    case 8: memcpy(out, (const void *)(uintptr_t)(p + MAT_PARAM_VALUE), 16); break;
    case 9: memcpy(out, (const void *)(uintptr_t)(p + MAT_PARAM_VALUE), 12); break;
    default: break;
    }
    return 1;
}

static int native_mat_find(CPU *c) {
    if (!c->rcx) return 0;
    c->rax = mat_value(mat_find(c->rcx, c->rdx), (uint32_t *)(uintptr_t)c->r8, (int32_t)c->r9);
    c->rsp += 8;
    return 1;
}

/* Text of component i behind "__i"; NULL without one. */
static const char *mat_component(const char *p, unsigned component, uint32_t *length) {
    if (p) for (; *p; ++p) {
        if (p[0] != '_' || p[1] != '_' || p[2] != (char)('0' + component)) continue;
        p += 3;
        uint32_t n = 0;
        while ((signed char)p[n] > 32 && !(p[n] == '_' && p[n + 1] == '_')) ++n;
        *length = n;
        return p;
    }
    return NULL;
}

/* The string: length, capacity, pointer (to the bytes behind it or to the heap). A name without the component clears
 * it (0x1810562C9), a found text is appended (0x181056414 -> 0x1810610E0), an empty one changes nothing. A text that
 * does not fit is the guest's business. */
static int native_mat_name(CPU *c) {
    if ((uint32_t)c->rdx > 3) return 0;
    uint64_t *s = (uint64_t *)(uintptr_t)c->r8;
    char *to = (char *)(uintptr_t)s[2];
    uint32_t n = 0;
    const char *text = mat_component((const char *)(uintptr_t)mat_u64(c->rcx), (uint32_t)c->rdx, &n);
    if (!text) { s[0] = 0; to[0] = 0; }
    else if (n) {
        if (s[0] + n > s[1]) return 0;
        memcpy(to + s[0], text, n);
        s[0] += n;
        to[s[0]] = 0;
    }
    c->rax = c->r8;
    c->rsp += 8;
    return 1;
}

static int mat_trials[MAT_KINDS], mat_failed;
#ifdef PREY_NATIVE_BASE
extern void L_0001810561C0(CPU *), L_000181044440(CPU *);
extern void __real_L_0001810561C0(CPU *) __attribute__((weak));
extern void __real_L_000181044440(CPU *) __attribute__((weak));
static PreyGuestFn mat_lifted(unsigned kind) {
    if (kind == MAT_KIND_NAME) return __real_L_0001810561C0 ? __real_L_0001810561C0 : L_0001810561C0;
    return __real_L_000181044440 ? __real_L_000181044440 : L_000181044440;
}
#else
static PreyGuestFn mat_lifted(unsigned kind) { return hot_raw(kind == MAT_KIND_NAME ? MAT_NAME : MAT_FIND); }
#endif

/* The first real calls run the lifted function; the kernel only says beforehand what must come out.
 * One disagreement keeps the lifted functions for this process. */
static __attribute__((noinline)) void mat_verify(CPU *c, unsigned kind, int done) {
    int ran = 0, ok = 1;
    const CPU before = *c;
    if (kind == MAT_KIND_FIND) {
        const int32_t component = (int32_t)c->r9;
        uint32_t *out = (uint32_t *)(uintptr_t)c->r8, want[4], result = 0;
        ran = component >= 0 && component < 4 && c->rcx;
        if (ran) { memcpy(want, out, 16); result = mat_value(mat_find(c->rcx, c->rdx), want, component); }
        mat_lifted(kind)(c);
        if (ran) ok = (uint32_t)c->rax == result && !memcmp(want, out, 16);
    } else {
        uint64_t *s = (uint64_t *)(uintptr_t)c->r8;
        const uint64_t capacity = s[1], pointer = s[2];
        uint32_t n = 0;
        const char *text = mat_component((const char *)(uintptr_t)mat_u64(c->rcx), (uint32_t)c->rdx, &n);
        ran = (uint32_t)c->rdx <= 3 && !s[0] && n <= capacity;
        mat_lifted(kind)(c);
        if (ran) ok = s[0] == n && s[1] == capacity && s[2] == pointer && !(n && memcmp((void *)(uintptr_t)pointer, text, n)) &&
                      !((const char *)(uintptr_t)pointer)[n];
    }
    if (ran) {
        if (c->rsp != before.rsp + 8) ok = 0;
        ++done;
        if (!ok) __atomic_store_n(&mat_failed, 1, __ATOMIC_RELEASE);
        if (!ok || done == MAT_TRIALS)
            fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=MATPARAM entry=0x%llX cases=%d %s\n",
                    (unsigned long long)(kind == MAT_KIND_NAME ? MAT_NAME : MAT_FIND), done, ok ? "PASS" : "FAIL disabled");
    }
    __atomic_store_n(&mat_trials[kind], done, __ATOMIC_RELEASE);
}

static void mat_entry(CPU *c, unsigned kind) {
    if (native_testing || !native_use(K_MATPARAM) || __atomic_load_n(&mat_failed, __ATOMIC_ACQUIRE)) { mat_lifted(kind)(c); return; }
    int done = __atomic_load_n(&mat_trials[kind], __ATOMIC_ACQUIRE);
    if (__builtin_expect(done != MAT_TRIALS, 0)) {
        if (done >= 0 && __atomic_compare_exchange_n(&mat_trials[kind], &done, -1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            mat_verify(c, kind, done);
        else mat_lifted(kind)(c);
        return;
    }
    if (!(kind == MAT_KIND_NAME ? native_mat_name(c) : native_mat_find(c))) mat_lifted(kind)(c);
}
