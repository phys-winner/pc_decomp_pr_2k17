#include "zip_files.h"
#include "zipmount.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <unistd.h>

/* Launch.attach owns the seekable descriptor. The immutable ZMI1 index contains
 * 64-bit local data offsets computed by the launcher's ZIP64 reader. */
static pthread_once_t once = PTHREAD_ONCE_INIT;
static zm_mount *mount;
static int archive_fd;
static char canonical_root[PATH_MAX];
static char mount_prefix[PATH_MAX];
static int normalize_path(const char *path, char out[PATH_MAX]) {
    char prefix[PATH_MAX], tail[PATH_MAX] = "";
    if (!path || snprintf(prefix, sizeof prefix, "%s", path) >= PATH_MAX) return 0;
    while (!realpath(prefix, out)) {
        char *slash = strrchr(prefix, '/');
        if (!slash) return 0;
        char next[PATH_MAX];
        if (snprintf(next, sizeof next, "/%s%s", slash + 1, tail) >= PATH_MAX) return 0;
        strcpy(tail, next);
        if (slash == prefix) { prefix[1] = 0; if (!realpath(prefix, out)) return 0; break; }
        *slash = 0;
    }
    if (strlen(out) + strlen(tail) >= PATH_MAX) return 0;
    strcat(out, tail);
    return 1;
}
static const char *mount_path(const char *relative, char buffer[PATH_MAX]) {
    if (!mount_prefix[0]) return relative;
    if (snprintf(buffer,PATH_MAX,"%s%s%s",mount_prefix,*relative ? "/" : "",relative)>=PATH_MAX) return "";
    return buffer;
}

static int count_sidecars(const zm_entry *entry, void *count) {
    if (entry->flags & ZM_SIDECAR) ++*(size_t *)count;
    return 0;
}

static void initialize(void) {
    mount = zm_from_env("GAME");
    if (mount) {
        archive_fd = atoi(getenv("PORT_MOUNT_FD_GAME"));
        const char *root = getenv("PORT_PART_GAME");
        if (!root || !realpath(root, canonical_root)) canonical_root[0] = 0;
        size_t sidecars = 0;
        zm_list(mount, "", count_sidecars, &sidecars);
        fprintf(stderr, "PREY_ZIP_MOUNT files=%zu extraction=%zu\n", zm_count(mount), sidecars);
    } else if (getenv("PORT_MOUNT_GAME") && *getenv("PORT_MOUNT_GAME")) {
        fprintf(stderr, "PREY_ZIP_MOUNT failed to open index or archive\n");
    }
}

void fp_data_set_subroot(const char *relative) {
    pthread_once(&once,initialize);
    if (mount_prefix[0] || !relative || strcasecmp(relative,"Whiplash")) abort();
    snprintf(mount_prefix,sizeof mount_prefix,"%s",relative);
    if (mount && canonical_root[0]) {
        size_t n=strlen(canonical_root);
        if (snprintf(canonical_root+n,sizeof(canonical_root)-n,"/%s",relative)>=(int)(sizeof(canonical_root)-n)) abort();
    }
}
int fp_data_root_matches(const char *path) {
    pthread_once(&once, initialize);
    char normalized[PATH_MAX];
    return mount && normalize_path(path, normalized) && !strcmp(normalized, canonical_root);
}

static void entry_stat(const zm_entry *e, int directory, struct stat *st) {
    memset(st, 0, sizeof *st);
    st->st_mode = directory ? S_IFDIR | 0555 : S_IFREG | 0444;
    st->st_size = directory ? 0 : (off_t)e->size;
    st->st_dev = (dev_t)0x505a;
    st->st_ino = (ino_t)(e->offset + 1);
    st->st_nlink = 1;
    st->st_mtim.tv_sec = (time_t)(e->time / 1000);
    st->st_mtim.tv_nsec = (long)(e->time % 1000) * 1000000;
    st->st_atim = st->st_ctim = st->st_mtim;
}

int fp_data_open(const char *relative, fp_data_file *file) {
    pthread_once(&once, initialize);
    char key[PATH_MAX];
    const zm_entry *e = zm_find(mount, mount_path(relative,key));
    if (!e || (e->flags & ZM_SIDECAR)) { errno = ENOENT; return 0; }
    file->fd = fcntl(archive_fd, F_DUPFD_CLOEXEC, 0);
    if (file->fd < 0) return 0;
    file->size = e->size;
    file->offset = e->offset;
    entry_stat(e, 0, &file->stat);
    char resolved[PATH_MAX];
    if (snprintf(resolved,sizeof resolved,"%s/%s",canonical_root,relative)<(int)sizeof resolved)
        prey_file_trace(resolved,file->size,0);
    return 1;
}

void fp_data_close(fp_data_file *file) { close(file->fd); file->fd = -1; }

long long fp_data_read(const fp_data_file *file, void *buffer, size_t size, uint64_t at) {
    if (at >= file->size) return 0;
    if (size > file->size - at) size = (size_t)(file->size - at);
    size_t done = 0;
    while (done < size) {
        ssize_t n = pread(file->fd, (char *)buffer + done, size - done, (off_t)(file->offset + at + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { if (!n) errno = EIO; return -1; }
        done += (size_t)n;
    }
    return (long long)done;
}

static int directory_stat(const zm_entry *entry, void *st) { entry_stat(entry, 1, st); return 1; }

int fp_data_stat(const char *relative, struct stat *st) {
    pthread_once(&once, initialize);
    char key[PATH_MAX]; relative=mount_path(relative,key);
    const zm_entry *entry = zm_find(mount, relative);
    if (!entry) return zm_list(mount, relative, directory_stat, st);
    if (entry->flags & ZM_SIDECAR) return 0;
    entry_stat(entry, 0, st);
    return 1;
}

/* Index order groups all descendants of each immediate subdirectory. Skip
 * that group when advancing the cursor, including directories with no record. */
typedef struct {
    size_t prefix, skip, seen, capacity;
    char *name;
    struct stat *st;
    int found;
} listing;

static int visit(const zm_entry *e, void *opaque) {
    listing *l = opaque;
    if (l->seen < l->skip) { ++l->seen; return 0; }
    const char *child = e->path + l->prefix;
    size_t n = e->length - l->prefix;
    const char *slash = memchr(child, '/', n);
    if (slash) n = (size_t)(slash - child);
    if (l->found && (!slash || strlen(l->name) != n || strncasecmp(l->name, child, n))) return 1;
    ++l->seen;
    if (!n || n >= l->capacity || (!slash && (e->flags & ZM_SIDECAR))) return 0;
    if (!l->found) {
        memcpy(l->name, child, n);
        l->name[n] = 0;
        entry_stat(e, slash != NULL, l->st);
        l->found = 1;
    }
    return slash == NULL;
}

int fp_data_next(const char *folder, size_t *cursor, char *name, size_t capacity, struct stat *st) {
    pthread_once(&once, initialize);
    char key[PATH_MAX]; folder=mount_path(folder,key);
    listing l = {strlen(folder) + (*folder != 0), *cursor, 0, capacity, name, st, 0};
    zm_list(mount, folder, visit, &l);
    *cursor = l.seen;
    return l.found;
}

typedef struct { fp_data_file file; uint64_t position; } cookie;

static int stream_read(void *opaque, char *buffer, int size) {
    cookie *stream = opaque;
    long long n = fp_data_read(&stream->file, buffer, (size_t)size, stream->position);
    if (n > 0) stream->position += (uint64_t)n;
    return (int)n;
}
static fpos64_t stream_seek(void *opaque, fpos64_t delta, int origin) {
    cookie *stream = opaque;
    uint64_t base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? stream->position : stream->file.size;
    if (origin < SEEK_SET || origin > SEEK_END || (delta < 0 && (uint64_t)(-(delta + 1)) + 1 > base)
        || (delta >= 0 && (uint64_t)delta > INT64_MAX - base)) { errno = EINVAL; return -1; }
    stream->position = base + (uint64_t)delta;
    return (fpos64_t)stream->position;
}
static int stream_close(void *opaque) {
    cookie *stream = opaque;
    fp_data_close(&stream->file);
    free(stream);
    return 0;
}
FILE *fp_data_stream(const fp_data_file *file) {
    cookie *stream = malloc(sizeof *stream);
    if (!stream) return NULL;
    stream->position = 0;
    stream->file = *file;
    stream->file.fd = fcntl(file->fd, F_DUPFD_CLOEXEC, 0);
    if (stream->file.fd < 0) { free(stream); return NULL; }
    FILE *result = funopen64(stream, stream_read, NULL, stream_seek, stream_close);
    if (!result) stream_close(stream);
    return result;
}

FILE *fp_data_fopen(const char *path, const char *mode) {
    FILE *physical = fopen(path, mode);
    if (physical) { prey_file_trace_fd(fileno(physical),strpbrk(mode,"wa+")!=NULL); return physical; }
    if (errno != ENOENT || strcmp(mode, "rb")) return NULL;
    pthread_once(&once,initialize);
    char normalized[PATH_MAX];
    if (!normalize_path(path, normalized)) return NULL;
    path = normalized;
    const char *base = canonical_root;
    size_t n = strlen(base);
    if (!n || strncmp(path, base, n) || path[n] != '/') return NULL;
    fp_data_file file;
    if (!fp_data_open(path + n + 1, &file)) return NULL;
    FILE *stream = fp_data_stream(&file);
    fp_data_close(&file);
    return stream;
}

void *fp_data_map(const fp_data_file *file, uint64_t at, size_t size, int prot, void *requested, void **base, size_t *bytes) {
    if (!size || at > file->size || size > file->size - at) { errno = EINVAL; return MAP_FAILED; }
    uint64_t physical = file->offset + at;
    size_t delta = (size_t)(physical % (uint64_t)sysconf(_SC_PAGESIZE));
    if (!requested || !delta) {
        if (size > SIZE_MAX - delta) { errno = EOVERFLOW; return MAP_FAILED; }
        *bytes = size + delta;
        *base = mmap(requested, *bytes, prot, MAP_PRIVATE, file->fd, (off_t)(physical - delta));
        if (*base == MAP_FAILED) return MAP_FAILED;
        if (requested && requested != *base) { munmap(*base, *bytes); errno = EINVAL; return MAP_FAILED; }
        return (char *)*base + delta;
    }
    /* A fixed guest address and an unaligned member offset cannot share a file mapping. */
    *bytes = size;
    *base = mmap(requested, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (*base == MAP_FAILED) return MAP_FAILED;
    if (*base == requested && fp_data_read(file, *base, size, at) == (long long)size && !mprotect(*base, size, prot)) return *base;
    munmap(*base, size);
    errno = EINVAL;
    return MAP_FAILED;
}
