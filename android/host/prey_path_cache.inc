/* Included by win64_kernel.c after path translation. Only the immutable physical
 * layer goes here. A missing physical name still has to consult the ZIP index.
 *
 * A multi-component openat(..., O_NOFOLLOW) follows intermediate symlinks,
 * even if a listing once said they were directories. Keep a bounded set of
 * anchored directory descriptors instead. Every openat takes ONE component.
 * The table holds one reference, each reader/find handle holds another.
 * Publish only complete listings, in readdir order, with a folded hash index.
 * No kernel or table lock during fills, stat calls or file opens. */
enum { PC_SETS = 32, PC_WAYS = 4, PC_LIMIT = 16 * 1024 * 1024 };
typedef struct pc_entry {
    struct pc_entry *next, *chain;
    struct stat *metadata;
    unsigned char type;
    char name[];
} pc_entry;
typedef struct pc_dir {
    _Atomic unsigned refs;
    int fd, loading;
    size_t bytes, mask;
    pc_entry *first, **buckets;
    uint64_t used, epoch;
    char path[];
} pc_dir;
typedef struct {
    pc_dir *dir;
    pc_entry *entry;
    int missing; /* ERROR_FILE_NOT_FOUND or ERROR_PATH_NOT_FOUND */
} pc_match;
static pc_dir *pc_table[PC_SETS][PC_WAYS];
static pthread_mutex_t pc_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pc_ready = PTHREAD_COND_INITIALIZER;
static uint64_t pc_tick, pc_epoch;
static _Atomic size_t pc_bytes;
static _Atomic uint64_t pc_lookups, pc_hits, pc_negative, pc_reads, pc_ns, pc_stats, pc_fallback;
static int pc_enabled, pc_mounted;
static const char *pc_root;
static char pc_profile[PATH_MAX], pc_diagnostics[PATH_MAX];

void prey_pathcache_report(const char *event) {
    fprintf(stderr, "PREY_PATHCACHE event=%s enabled=%d lookups=%" PRIu64 " hits=%" PRIu64
            " negative_hits=%" PRIu64 " directories=%" PRIu64 " stats=%" PRIu64
            " fallback=%" PRIu64 " miss_ms=%.3f bytes=%zu cumulative=1\n",
            event, pc_enabled, atomic_load(&pc_lookups), atomic_load(&pc_hits),
            atomic_load(&pc_negative), atomic_load(&pc_reads), atomic_load(&pc_stats),
            atomic_load(&pc_fallback), atomic_load(&pc_ns) / 1e6, atomic_load(&pc_bytes));
}

static int pc_subtree(char *out, const char *root) {
    char real[PATH_MAX];
    if (!root) return 1;
    if (!realpath(root, real)) return 0;
    if (!prefix(real, game_root, 1)) return 1;
    size_t n = strlen(game_root);
    if (!real[n]) return 0; /* Shared writable and game roots are ambiguous. */
    strcpy(out, real + n + 1);
    return 1;
}

static void pc_init(void) {
    char value[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.prey.pathcache", value);
    if (!roots_configured || !strcmp(value, "0")) return;
    pc_root = game_root;
    pc_mounted = fp_data_root_matches(game_root);
    if (!pc_subtree(pc_profile, profile_root) || !pc_subtree(pc_diagnostics, diagnostics_root)) return;
    pc_enabled = 1;
}

static int game_mounted(void) {
    return pc_enabled && pc_root == game_root ? pc_mounted : fp_data_root_matches(game_root);
}

static int pc_content(const path_info *path) {
    if (!pc_enabled || game_root != pc_root || path->profile || path->diagnostic) return 0;
    const char *p = path->relative;
    if (!*p || (*pc_profile && prefix(p, pc_profile, 1)) ||
        (*pc_diagnostics && prefix(p, pc_diagnostics, 1))) return 0;
    static const char *const live[] = {
        "userdata", "user", "profile", "profile-qa", "Saved Games", "saves", "logs",
        "LogBackups", "screenshots", "cache", "shadercache", "prey-texture-cache", "config"
    };
    for (size_t i = 0; i < sizeof live / sizeof *live; ++i)
        if (prefix(p, live[i], 1)) return 0;
    const char *ext = strrchr(p, '.');
    return !ext || (strcasecmp(ext, ".log") && strcasecmp(ext, ".cfg"));
}

static uint32_t pc_hash(const char *p) {
    uint32_t h = 2166136261u;
    for (; *p; ++p) h = (h ^ (unsigned char)tolower((unsigned char)*p)) * 16777619u;
    return h;
}

/* Bound even concurrent, unpublished fills and directories pinned by Find. */
static void *pc_alloc(size_t bytes) {
    if (atomic_fetch_add(&pc_bytes, bytes) + bytes <= PC_LIMIT) {
        void *p = calloc(1, bytes);
        if (p) return p;
    }
    atomic_fetch_sub(&pc_bytes, bytes);
    return NULL;
}

static void pc_release(pc_dir *d) {
    if (!d || atomic_fetch_sub(&d->refs, 1) != 1) return;
    if (d->fd >= 0) close(d->fd);
    while (d->first) {
        pc_entry *e = d->first;
        d->first = e->next;
        if (e->metadata) { free(e->metadata); d->bytes += sizeof(struct stat); }
        free(e);
    }
    free(d->buckets);
    atomic_fetch_sub(&pc_bytes, d->bytes);
    free(d);
}

static int pc_fill(pc_dir *d, pc_dir *parent, const char *name) {
    int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
    int fd = parent ? openat(parent->fd, name, flags) : open(game_root, flags);
    if (fd < 0) return 0;
    DIR *stream = fdopendir(fd);
    if (!stream) { close(fd); return 0; }
    d->fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (d->fd < 0) { closedir(stream); return 0; }
    size_t count = 0;
    /* Prepend twice, so both listing and collision chains are in disk order. */
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(stream);
        if (!item) {
            int err = errno;
            closedir(stream);
            if (err) return 0;
            break;
        }
        size_t n = strlen(item->d_name) + 1;
        pc_entry *e = n <= NAME_MAX + 1 ? pc_alloc(sizeof(*e) + n) : NULL;
        if (!e) { closedir(stream); return 0; }
        d->bytes += sizeof(*e) + n;
        memcpy(e->name, item->d_name, n);
        e->type = item->d_type;
        e->next = d->first;
        d->first = e;
        ++count;
    }
    size_t bins = 8;
    while (bins < count) bins *= 2;
    d->mask = bins - 1;
    d->buckets = pc_alloc(bins * sizeof(*d->buckets));
    if (!d->buckets) return 0;
    d->bytes += bins * sizeof(*d->buckets);
    pc_entry *list = d->first;
    d->first = NULL;
    while (list) {
        pc_entry *e = list;
        list = list->next;
        e->next = d->first;
        d->first = e;
        pc_entry **head = &d->buckets[pc_hash(e->name) & d->mask];
        e->chain = *head;
        *head = e;
    }
    ++pc_reads;
    return 1;
}

static pc_dir *pc_get(pc_dir *parent, const char *name, const char *path, int *cold) {
    pc_dir **set = pc_table[pc_hash(path) % PC_SETS];
    pthread_mutex_lock(&pc_lock);
    for (;;) {
        /* A reader pinned before resume must not publish old descendants. */
        if (parent && parent->epoch != pc_epoch) {
            pthread_mutex_unlock(&pc_lock);
            return NULL;
        }
        pc_dir **slot = NULL;
        int waiting = 0;
        for (int i = 0; i < PC_WAYS; ++i) {
            pc_dir *d = set[i];
            if (d && !strcmp(d->path, path)) {
                if (d->loading) { waiting = 1; break; }
                d->used = ++pc_tick;
                ++d->refs;
                pthread_mutex_unlock(&pc_lock);
                return d;
            }
            if (!d || (!d->loading && d->refs == 1 && (!slot || (*slot && d->used < (*slot)->used))))
                slot = &set[i];
        }
        if (waiting) { pthread_cond_wait(&pc_ready, &pc_lock); continue; }
        size_t bytes = sizeof(pc_dir) + strlen(path) + 1;
        pc_dir *d = slot ? pc_alloc(bytes) : NULL;
        if (!d) { pthread_mutex_unlock(&pc_lock); return NULL; }
        d->bytes = bytes;
        d->fd = -1;
        strcpy(d->path, path);
        d->refs = 2;
        d->loading = 1;
        d->epoch = pc_epoch;
        d->used = ++pc_tick;
        pc_dir *old = *slot;
        *slot = d;
        pthread_mutex_unlock(&pc_lock);
        *cold = 1;
        uint64_t start = io_clock();
        pc_release(old);
        int ok = pc_fill(d, parent, name);
        pc_ns += io_clock() - start;
        pthread_mutex_lock(&pc_lock);
        d->loading = 0;
        int remove = !ok && *slot == d;
        if (remove) *slot = NULL;
        pthread_cond_broadcast(&pc_ready);
        pthread_mutex_unlock(&pc_lock);
        if (remove) pc_release(d);
        if (ok) return d;
        pc_release(d);
        return NULL;
    }
}

static void pc_drop(const char *name) {
    const char *slash = name ? strrchr(name, '/') : NULL;
    size_t parent_len = slash ? (size_t)(slash - name) : 0;
    /* Also forget anchored descendants on a directory move, so a new
     * directory with the original name cannot inherit the old descriptor. */
    pc_dir *drop[PC_SETS * PC_WAYS];
    size_t count = 0;
    pthread_mutex_lock(&pc_lock);
    if (!name) ++pc_epoch;
    for (int i = 0; i < PC_SETS; ++i) {
        for (int j = 0; j < PC_WAYS; ++j) {
            pc_dir *d = pc_table[i][j];
            if (d && (!name || (strlen(d->path) == parent_len && !strncasecmp(d->path, name, parent_len)) ||
                      prefix(d->path, name, 1))) {
                drop[count++] = d;
                pc_table[i][j] = NULL;
            }
        }
    }
    if (count) pthread_cond_broadcast(&pc_ready);
    pthread_mutex_unlock(&pc_lock);
    while (count) pc_release(drop[--count]);
}

void prey_pathcache_resume(void) {
    pc_drop(NULL);
}

/* Writes are profile-only today. Invalidate the affected physical parent
 * (including a fill in progress) if a writable alias shares the tree. */
static void pc_changed(const path_info *path) {
    if (!pc_enabled || game_root != pc_root) return;
    const char *base = path->diagnostic ? pc_diagnostics : path->profile ? pc_profile : "";
    if (path->profile && !*base) return;
    char name[PATH_MAX];
    if (snprintf(name, sizeof name, "%s%s%s", base, *base ? "/" : "", path->relative) >= PATH_MAX) return;
    pc_drop(name);
}

static pc_entry *pc_find(pc_dir *d, const char *name) {
    pc_entry *first = NULL;
    for (pc_entry *e = d->buckets[pc_hash(name) & d->mask]; e; e = e->chain) {
        if (!strcmp(e->name, name)) return e;
        if (!first && !strcasecmp(e->name, name)) first = e;
    }
    return first;
}

/* A zero return asks the caller to use the original walk and its errors.
 * Input has already passed translate_path. Never interpret a separator or
 * traversal component supplied by the caller as part of a host filename. */
static int pc_lookup(const path_info *path, int listing, pc_match *m) {
    *m = (pc_match){0};
    if (!pc_content(path)) return 0;
    /* Keep enumerations of a writable root's immediate parent live too. */
    if (listing && (prefix(pc_profile, path->relative, 1) ||
                    prefix(pc_diagnostics, path->relative, 1))) return 0;
    ++pc_lookups;
    int cold = 0;
    char real[PATH_MAX] = "";
    size_t used = 0;
    pc_dir *d = pc_get(NULL, NULL, real, &cold);
    for (const char *p = path->relative; d;) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        char part[NAME_MAX + 1];
        if (!n || n > NAME_MAX) break;
        memcpy(part, p, n);
        part[n] = 0;
        if (!strcmp(part, ".") || !strcmp(part, "..")) break;
        pc_entry *e = pc_find(d, part);
        if (!e) {
            m->missing = slash || listing ? ERROR_PATH_NOT_FOUND : ERROR_FILE_NOT_FOUND;
            pc_release(d);
            if (!cold) ++pc_negative;
            return 1;
        }
        if (e->type == DT_LNK || (e->type != DT_REG && e->type != DT_DIR && e->type != DT_UNKNOWN)) break;
        if (!slash && !listing) {
            m->dir = d;
            m->entry = e;
            if (!cold) ++pc_hits;
            return 1;
        }
        if (e->type == DT_REG) break;
        if (used) real[used++] = '/';
        strcpy(real + used, e->name);
        used += n;
        pc_dir *child = pc_get(d, e->name, real, &cold);
        pc_release(d);
        d = child;
        if (!slash && d) {
            m->dir = d;
            if (!cold) ++pc_hits;
            return 1;
        }
        if (!slash) break;
        p = slash + 1;
    }
    pc_release(d);
    ++pc_fallback;
    return 0;
}

static void pc_save_stat(pc_entry *e, const struct stat *st, int opened) {
    pthread_mutex_lock(&pc_lock);
    /* A slow first stat must not overwrite an open that finished meanwhile. */
    if (!e->metadata || opened) {
        if (!e->metadata) e->metadata = pc_alloc(sizeof *st);
        if (e->metadata) *e->metadata = *st;
    }
    pthread_mutex_unlock(&pc_lock);
}

static int pc_stat(pc_dir *d, pc_entry *e, struct stat *st) {
    pthread_mutex_lock(&pc_lock);
    int saved = e->metadata != NULL;
    if (saved) *st = *e->metadata;
    pthread_mutex_unlock(&pc_lock);
    if (saved) return 0;
    uint64_t start = io_clock();
    int status = fstatat(d->fd, e->name, st, AT_SYMLINK_NOFOLLOW);
    int err = errno;
    ++pc_stats;
    pc_ns += io_clock() - start;
    if (status) { errno = err; return status; }
    if (!S_ISREG(st->st_mode) && !S_ISDIR(st->st_mode)) return 0;
    pc_save_stat(e, st, 0);
    return 0;
}
