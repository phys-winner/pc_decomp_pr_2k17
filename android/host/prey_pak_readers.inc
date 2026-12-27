/* Pack reads by thread, for PREY_HITCH. A thread takes a slot with its first
 * pack read and after that only adds to four counters. The writer thread looks
 * up the thread's name when it prints a line. */
#ifndef PAK_READER_COMM
#define PAK_READER_COMM "/proc/self/task/%d/comm"
#endif
#define PAK_READERS 12 /* the last slot is shared by every later thread */
typedef struct { uint64_t reads[2], bytes, ns; } PakReader; /* reads: ReadFile, fread */
static struct { _Atomic int tid; _Atomic uint64_t reads[2], bytes, ns; } pak_readers[PAK_READERS];
static _Atomic unsigned pak_reader_count;
static void pak_reader_add(int crt, uint64_t bytes, uint64_t ns) {
    static _Thread_local unsigned slot; /* 1 + index */
    if (!slot) {
        unsigned i = atomic_fetch_add_explicit(&pak_reader_count, 1, memory_order_relaxed);
        slot = i < PAK_READERS ? i + 1 : PAK_READERS;
        atomic_store_explicit(&pak_readers[slot - 1].tid, slot < PAK_READERS ? (int)gettid() : -1, memory_order_relaxed);
    }
    ADD(pak_readers[slot - 1].reads[!!crt], 1);
    ADD(pak_readers[slot - 1].bytes, bytes);
    ADD(pak_readers[slot - 1].ns, ns);
}
static void pak_readers_snapshot(PakReader *out) {
    unsigned used = LOAD(pak_reader_count);
    memset(out, 0, PAK_READERS * sizeof *out);
    for (unsigned i = 0; i < PAK_READERS && i < used; ++i)
        out[i] = (PakReader){{LOAD(pak_readers[i].reads[0]), LOAD(pak_readers[i].reads[1])},
                             LOAD(pak_readers[i].bytes), LOAD(pak_readers[i].ns)};
}
/* " pak_by=<thread>:<n>r+<n>f/<MB>/<ms>,..." for the four slowest readers since
 * base; r = ReadFile, f = fread. "-" means no thread read a pack. */
static void pak_readers_text(char *out, size_t cap, const PakReader *now, const PakReader *base) {
    int used = snprintf(out, cap, " pak_by=");
    unsigned done = 0, shown = 0;
    while (shown < 4) {
        int best = -1;
        for (int i = 0; i < PAK_READERS; ++i) {
            if (done >> i & 1 || now[i].reads[0] + now[i].reads[1] == base[i].reads[0] + base[i].reads[1]) continue;
            if (best < 0 || now[i].ns - base[i].ns > now[best].ns - base[best].ns) best = i;
        }
        if (best < 0 || used < 0 || (size_t)used >= cap) break;
        done |= 1u << best;
        char name[32] = "others", path[64];
        int tid = LOAD(pak_readers[best].tid);
        if (tid > 0) {
            snprintf(path, sizeof path, PAK_READER_COMM, tid);
            FILE *f = fopen(path, "r");
            if (!f || !fgets(name, sizeof name, f)) snprintf(name, sizeof name, "gone@%d", tid);
            if (f) fclose(f);
            name[strcspn(name, "\n")] = 0;
            token(name);
        }
        used += snprintf(out + used, cap - (size_t)used, "%s%s:%" PRIu64 "r+%" PRIu64 "f/%.3f/%.2f", shown++ ? "," : "", name,
                         now[best].reads[0] - base[best].reads[0], now[best].reads[1] - base[best].reads[1],
                         (now[best].bytes - base[best].bytes) / 1048576., (now[best].ns - base[best].ns) / 1e6);
    }
    if (!shown && used > 0 && (size_t)used < cap) snprintf(out + used, cap - (size_t)used, "-");
}
