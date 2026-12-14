/* Oracle comparisons use identical addresses in both runs, including slab links
 * and guest stack spills. Never ask the engine allocator for test storage. */
static int hot_cpu_equal(const CPU *a, const CPU *b, unsigned kind) {
    /* localflags intentionally does not spill flags at a Win64 return. */
    return !memcmp(a, b, offsetof(CPU, cf)) &&
           !memcmp(a->xmm + (kind == 1 ? 4 : 0), b->xmm + (kind == 1 ? 4 : 0),
                   (kind == 1 ? 12 : 16)*sizeof(XMM)) && a->mxcsr == b->mxcsr;
}
static int hot_test_case(unsigned kind, unsigned seed) {
    enum { STACK = 8192, SLOTS = 4096, SIDE = 8 };
    struct fixture {
        _Alignas(16) uint8_t stack[STACK];
        float bounds[12];
        int32_t dims[3];
        float vertices[3][3];
        uint64_t dest[12], columns[SIDE*SIDE], spans[SIDE*SIDE][2];
        uint64_t slab_header[2];
        uint32_t slab[SLOTS][4];
        float dsp[96], samples[1056];
    };
    struct fixture *f = malloc(sizeof *f), *expected = malloc(sizeof *f);
    if (!f || !expected) { free(f); free(expected); return 0; }
    CPU reference = {0};
    int ok = 1;
    for (unsigned run = 0; run < 2; ++run) {
        CPU c = {0};
        uint32_t saved_rng = test_rng;
        test_rng = seed + 0x1234567u;
        memset(f, 0, sizeof *f);
        memset(f->stack, 0xa5, sizeof f->stack);
        for (unsigned r = 0; r < 16; ++r)
            for (unsigned lane = 0; lane < 4; ++lane) c.xmm[r].u32[lane] = test_next();
        c.rbx = 0x1234; c.rbp = 0x2345; c.rsi = 0x3456; c.rdi = 0x4567;
        c.r12 = 0x5678; c.r13 = 0x6789; c.r14 = 0x789a; c.r15 = 0x89ab;
        c.rsp = (uintptr_t)f->stack + STACK - 128;
        for (unsigned axis = 0; axis < 3; ++axis) {
            unsigned dim = axis == 2 ? 1u + seed%24u : SIDE;
            float step = (seed%4u == 0 ? 0.125f : seed%4u == 1 ? 0.5f : seed%4u == 2 ? 1.0f : 2.0f);
            f->bounds[axis] = -(float)(seed%5u)*step;
            f->bounds[axis+3] = f->bounds[axis] + dim*step;
            f->bounds[axis+6] = step; f->bounds[axis+9] = 1.0f/step;
            f->dims[axis] = dim;
            for (unsigned k = 0; k < 3; ++k)
                f->vertices[k][axis] = f->bounds[axis] + ((float)(test_next() % (dim*16+32)) / 16.0f - 1.0f)*step;
        }
        /* bounds+0x30 is the integer dimensions, contiguous after the floats. */
        f->dest[0] = SIDE;
        f->dest[3] = (uintptr_t)f->columns;
        f->dest[6] = (uintptr_t)f->slab_header;
        f->dest[8] = (uintptr_t)f->slab_header;
        f->dest[9] = (uintptr_t)(f->slab_header + 2);
        f->slab_header[0] = (uintptr_t)f->slab;
        f->slab_header[1] = (uint64_t)SLOTS << 32;
        for (unsigned j = 0; j < SLOTS; ++j) f->slab[j][0] = j+1;
        for (unsigned j = 0; j < SIDE*SIDE; ++j) {
            f->columns[j] = (uintptr_t)f->spans[j];
            f->spans[j][0] = 511u << 13;
        }
        if (kind == 0) {
            /* Empty/covered columns; repeated insert, split and coalescing. */
            for (unsigned j = 0; j < SIDE*SIDE; ++j)
                if (seed & 1u) f->columns[j] = 0;
            for (unsigned j = 0; j < 80; ++j) {
                c.rcx = (uintptr_t)f->dest;
                c.rdx = test_next() % SIDE;
                c.r8 = test_next() % SIDE;
                c.r9 = test_next() % 32;
                wr8(c.rsp+0x28, test_next() & 1u);
                if (run) hot_span(&c); else hot_raw(HOT_SPAN_ENTRY)(&c);
                c.rsp -= 8;
            }
            c.rsp += 8;
        } else if (kind == 1) {
            /* Alternate initially solid/empty grids; include degenerate and
             * exceptional triangles without creating unbounded dimensions. */
            if (seed & 1u) memset(f->columns, 0, sizeof f->columns);
            if (seed % 7u == 0) memcpy(f->vertices[1], f->vertices[0], 12);
            if (seed % 11u == 0) {
                const uint32_t edges[] = {0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff801234};
                memcpy(&f->vertices[2][seed % 3], &edges[(seed/11u)%6], 4);
            }
            c.rcx = (uintptr_t)f->bounds;
            c.rdx = (uintptr_t)f->vertices[0];
            c.r8 = (uintptr_t)f->vertices[1];
            c.r9 = (uintptr_t)f->vertices[2];
            wr64(c.rsp+0x28, (uintptr_t)f->dest);
            if (run) hot_voxel(&c); else hot_raw(HOT_VOXEL_ENTRY)(&c);
        } else {
            for (unsigned j = 0; j < 96; ++j)
                f->dsp[j] = (float)((int)(test_next()%2001)-1000) / 4096.0f;
            for (unsigned j = 0; j < 1056; ++j)
                f->samples[j] = (float)((int)(test_next()%2001)-1000) / 1024.0f;
            unsigned count = seed % 9u ? 1u + test_next()%512u : 0;
            c.rcx = (uintptr_t)f->dsp;
            c.rdx = (uintptr_t)(f->samples+8);
            c.r8 = (uintptr_t)(f->samples + (seed%3 == 0 ? 8 : seed%3 == 1 ? 9 : 528));
            c.r9 = count;
            if (seed % 13u == 0) {
                /* The clone must reject aliasing with its private guest frame. */
                c.r9 = 8;
                if (seed & 1u) c.rdx = c.rsp - 0x180u;
                else c.r8 = c.rsp - 0x110u;
            }
            if (seed%5 == 0) {
                const uint32_t edges[] = {0x80000000, 1, 0x7f800000, 0xff800000, 0x7fc12345, 0xff801234};
                memcpy(f->samples+8, &edges[(seed/5)%6], 4);
            }
            if (kind == 2) { if (run) hot_dsp(&c); else hot_raw(HOT_DSP_ENTRY)(&c); }
            else { if (run) hot_dsp_wrapper(&c); else hot_raw(HOT_DSP_WRAPPER_ENTRY)(&c); }
        }
        if (!run) { reference = c; memcpy(expected, f, sizeof *f); }
        else if (!hot_cpu_equal(&reference, &c, kind) || memcmp(expected, f, sizeof *f)) {
            fprintf(stderr, "PREY_NATIVE_HOT_MISMATCH kind=%u seed=%u cpu=%d memory=%d\n",
                    kind, seed, hot_cpu_equal(&reference, &c, kind), memcmp(expected, f, sizeof *f));
            ok = 0;
        }
        test_rng = saved_rng;
    }
    free(expected); free(f);
    return ok;
}
static unsigned hot_self_test(void) {
    unsigned passed = 0;
    const uint64_t va[] = {HOT_SPAN_ENTRY, HOT_VOXEL_ENTRY, HOT_DSP_WRAPPER_ENTRY};
    const unsigned counts[] = {48, 96, 48};
    const int old_mode = voxel_test_mode;
    voxel_test_mode = -1; /* Raw localflags oracle, without reentering pthread_once. */
    for (unsigned k = 0; k < 3; ++k) {
        unsigned failed = 0;
        for (unsigned i = 0; i < counts[k]; ++i)
            failed += !hot_test_case(k == 2 ? 2+(i&1u) : k, i);
        if (!failed) passed |= 1u << k;
        fprintf(stderr, "PREY_NATIVE_SELF_TEST kernel=0x%" PRIX64 " cases=%u failed=%u %s\n",
                va[k], counts[k], failed, failed ? "FAILED" : "passed");
    }
    voxel_test_mode = old_mode;
    return passed;
}
