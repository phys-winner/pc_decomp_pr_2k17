/* Native log for the lifetime of the game process. Only PreyLog touches the
 * file. PreyLogPipe must keep consuming even when writeback stops completely.
 * The pipe stays blocking: O_NONBLOCK here would lose arbitrary fragments of
 * stdio output on EAGAIN. Neither the reader nor producers wait for PreyLog. */
#include <errno.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#ifndef PREY_LOG_CAPACITY
#define PREY_LOG_CAPACITY (8u * 1024 * 1024)
#endif
#ifndef PREY_LOG_WRITE
#define PREY_LOG_WRITE write
#endif
#define LOG_LIMIT (16u * 1024 * 1024)
_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "signal handler requires lock-free atomics");
enum { LOG_NEW, LOG_STARTING, LOG_RUNNING, LOG_FINISHING, LOG_OFF };
static struct {
    int input, output, pipe_capacity;
    unsigned char data[PREY_LOG_CAPACITY];
    /* Single producer and consumer. Only complete lines are published until
     * a drain explicitly asks for an unterminated final fragment. */
    _Atomic uint64_t head, tail, dropped, write_failures;
    atomic_uint requested, published, done;
    atomic_int state;
} log_queue;

static int64_t log_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

/* Also called by the wrapper around the SIGSEGV/SIGBUS handler's _Exit.
 * No stdio, locks, heap, TLS or blocking pipe writes here. Concurrent callers
 * can share a barrier. A failed logger or a fault on either helper times out. */
void prey_log_drain(int timeout_ms) {
    int state = atomic_load(&log_queue.state);
    if ((state != LOG_RUNNING && state != LOG_FINISHING) || timeout_ms <= 0) return;
    int64_t deadline = log_ns() + (int64_t)timeout_ms * 1000000;
    unsigned ticket = atomic_fetch_add(&log_queue.requested, 1) + 1;
    while ((int32_t)(atomic_load(&log_queue.done) - ticket) < 0 &&
           atomic_load(&log_queue.state) != LOG_OFF && log_ns() < deadline)
        nanosleep(&(struct timespec){0, 1000000}, NULL);
}

typedef struct {
    uint64_t next, line;
    int skipping;
} LogReader;

static void log_enqueue(LogReader *r, const unsigned char *p, size_t n) {
    uint64_t tail = atomic_load(&log_queue.tail);
    while (n) {
        const unsigned char *lf = memchr(p, '\n', n);
        size_t len = lf ? (size_t)(lf - p) + 1 : n;
        if (r->skipping || r->next - tail + len > PREY_LOG_CAPACITY) {
            /* Roll back the unpublished prefix, then discard through LF even
             * if the writer catches up in the middle of this line. */
            atomic_fetch_add(&log_queue.dropped, r->next - r->line + len);
            r->next = r->line;
            r->skipping = !lf;
        } else {
            size_t pos = r->next % PREY_LOG_CAPACITY;
            size_t first = PREY_LOG_CAPACITY - pos;
            if (first > len) first = len;
            memcpy(log_queue.data + pos, p, first);
            if (len > first) memcpy(log_queue.data, p + first, len - first);
            r->next += len;
            if (lf) r->line = r->next;
        }
        p += len;
        n -= len;
    }
    atomic_store(&log_queue.head, r->line);
}

static void log_restore(int fd) {
    unsigned retries = 0;
    while (dup2(log_queue.output, fd) < 0) {
        if ((errno == EINTR || errno == EBUSY) && retries++ < 32) continue;
        /* Even if the retained descriptor is bad, never leave a dead pipe. */
        close(fd);
        break;
    }
}

static int log_retry(unsigned *retries) {
    /* A persistent resource failure must not park producers indefinitely. */
    if (++*retries > 32) return 0;
    if (errno == EINTR) return 1;
    if (errno != EAGAIN && errno != ENOMEM) return 0;
    nanosleep(&(struct timespec){0, 1000000}, NULL);
    return 1;
}

static void *log_reader(void *unused) {
    (void)unused;
    pthread_setname_np(pthread_self(), "PreyLogPipe");
    /* Startup owns both descriptors until the last dup2 and thread creation
     * succeed. On rollback it closes them after joining us. */
    while (atomic_load(&log_queue.state) == LOG_STARTING)
        nanosleep(&(struct timespec){0, 1000000}, NULL);
    if (atomic_load(&log_queue.state) != LOG_RUNNING) return NULL;
    unsigned char buf[32768];
    LogReader reader = {0};
    struct pollfd fd = {log_queue.input, POLLIN, 0};
    for (;;) {
        unsigned ticket = atomic_load(&log_queue.requested);
        int barrier = ticket != atomic_load(&log_queue.published);
        /* After seeing a ticket, either observing an empty pipe or consuming
         * one full pipe capacity covers every pre-ticket byte, even under
         * continuous traffic. Without a known capacity, drain to empty. */
        size_t bytes = 0;
        unsigned retries = 0;
        for (;;) {
            int ready = poll(&fd, 1, barrier ? 0 : 10);
            if (ready == 0) break;
            if (ready < 0) {
                if (log_retry(&retries)) continue;
                goto failed;
            }
            ssize_t got = read(fd.fd, buf, sizeof buf);
            if (got < 0 && log_retry(&retries)) continue;
            if (got <= 0) goto failed;
            retries = 0;
            log_enqueue(&reader, buf, (size_t)got);
            bytes += (size_t)got;
            if (!barrier || (log_queue.pipe_capacity > 0 && bytes >= (size_t)log_queue.pipe_capacity)) break;
        }
        if (barrier) {
            reader.line = reader.next;
            atomic_store(&log_queue.head, reader.line);
            atomic_store(&log_queue.published, ticket);
        }
    }
failed:
    /* No stdio or producer locks: a producer may already hold one inside
     * write(). Redirect future calls, then release any blocked pipe writers.
     * The writer gets one final snapshot, including any unfinished line. */
    log_restore(STDOUT_FILENO);
    log_restore(STDERR_FILENO);
    close(fd.fd);
    atomic_store(&log_queue.head, reader.next);
    atomic_store(&log_queue.state, LOG_FINISHING);
    return NULL;
}

typedef struct {
    uint64_t size;
    int64_t last_report, slow_ns;
    size_t slow_bytes;
} LogWriter;

static void log_block(LogWriter *w, const void *data, size_t bytes) {
    const unsigned char *p = data;
    while (bytes) {
        int64_t start = log_ns();
        ssize_t n = PREY_LOG_WRITE(log_queue.output, p, bytes);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            /* A discarded block is drained too. Count it separately. */
            ++log_queue.write_failures;
            return;
        }
        int64_t elapsed = log_ns() - start;
        if (elapsed > 250000000 && elapsed > w->slow_ns) {
            w->slow_ns = elapsed;
            w->slow_bytes = (size_t)n;
        }
        w->size += (size_t)n;
        p += n;
        bytes -= (size_t)n;
    }
}

/* All diagnostics here go straight to the retained descriptor via log_block.
 * Never call a logging helper or touch stdout/stderr from either log thread. */
static void *log_writer(void *unused) {
    (void)unused;
    pthread_setname_np(pthread_self(), "PreyLog");
    setpriority(PRIO_PROCESS, 0, 10);
    LogWriter w = {0};
    uint64_t tail = 0, lost = 0;
    int at_boundary = 1;
    for (;;) {
        nanosleep(&(struct timespec){0, 16000000}, NULL);
        int finishing = atomic_load(&log_queue.state) == LOG_FINISHING;
        /* Acquire the ticket first, so this batch covers its entire snapshot. */
        unsigned ticket = atomic_load(&log_queue.published);
        lost += atomic_exchange(&log_queue.dropped, 0);
        uint64_t head = atomic_load(&log_queue.head);
        if (!finishing && head != tail && at_boundary && w.size > LOG_LIMIT &&
            !ftruncate(log_queue.output, 0) && lseek(log_queue.output, 0, SEEK_SET) == 0) {
            static const char reset[] = "PREY_LOG capped_bytes=16777216 reset=1\n";
            w.size = 0;
            log_block(&w, reset, sizeof reset - 1);
        }
        while (tail != head) {
            size_t pos = tail % PREY_LOG_CAPACITY;
            size_t bytes = PREY_LOG_CAPACITY - pos;
            if (bytes > head - tail) bytes = (size_t)(head - tail);
            log_block(&w, log_queue.data + pos, bytes);
            at_boundary = log_queue.data[pos + bytes - 1] == '\n';
            tail += bytes;
            atomic_store(&log_queue.tail, tail);
        }
        char line[128];
        if (at_boundary && lost) {
            int n = snprintf(line, sizeof line, "PREY_LOG event=dropped bytes=%llu\n", (unsigned long long)lost);
            lost = 0;
            log_block(&w, line, (size_t)n);
        }
        if (at_boundary && w.slow_ns && (!w.last_report || log_ns() - w.last_report >= 1000000000)) {
            int n = snprintf(line, sizeof line, "PREY_LOG event=slow_write ms=%lld bytes=%zu\n",
                             (long long)(w.slow_ns / 1000000), w.slow_bytes);
            w.last_report = log_ns();
            w.slow_ns = 0;
            log_block(&w, line, (size_t)n);
        }
        atomic_store(&log_queue.done, ticket);
        if (finishing) break;
    }
    close(log_queue.output);
    atomic_store(&log_queue.state, LOG_OFF);
    return NULL;
}

/* Self-test children inherit the pipe but have no local reader/writer. The
 * parent consumes their messages. The private ends are close-on-exec. */
static void log_child(void) { atomic_store(&log_queue.state, LOG_OFF); }

/* Called once, with both standard descriptors already redirected to output.
 * Retain a private file descriptor only if both threads can be started. */
int prey_log_start(int output) {
    int expected = LOG_NEW;
    if (!atomic_compare_exchange_strong(&log_queue.state, &expected, LOG_STARTING)) return 0;
    int ends[2];
    if (pipe2(ends, O_CLOEXEC)) {
        atomic_store(&log_queue.state, LOG_OFF);
        return 0;
    }
    int capacity = fcntl(ends[1], F_SETPIPE_SZ, 1024 * 1024);
    log_queue.pipe_capacity = capacity > 0 ? capacity : fcntl(ends[0], F_GETPIPE_SZ);
    log_queue.input = ends[0];
    log_queue.output = output;
    pthread_t reader, writer;
    if (pthread_atfork(NULL, NULL, log_child) ||
        pthread_create(&reader, NULL, log_reader, NULL)) goto fail;
    if (dup2(ends[1], STDOUT_FILENO) < 0 || dup2(ends[1], STDERR_FILENO) < 0 ||
        pthread_create(&writer, NULL, log_writer, NULL)) {
        log_restore(STDOUT_FILENO);
        log_restore(STDERR_FILENO);
        atomic_store(&log_queue.state, LOG_OFF);
        pthread_join(reader, NULL);
        goto fail;
    }
    close(ends[1]);
    pthread_detach(reader);
    pthread_detach(writer);
    atomic_store(&log_queue.state, LOG_RUNNING);
    return 1;
fail:
    atomic_store(&log_queue.state, LOG_OFF);
    close(ends[0]);
    close(ends[1]);
    return 0;
}

#ifdef __ANDROID__
/* --wrap catches all native STOPs, including generated edition code and
 * bootstrap.c's fault handler. Do not acquire stdio locks on these paths. */
_Noreturn void __real__Exit(int);
_Noreturn void __real__exit(int);
_Noreturn void __real_exit(int);
_Noreturn void __real_abort(void);
_Noreturn void __wrap__Exit(int code) { prey_log_drain(2000); __real__Exit(code); }
_Noreturn void __wrap__exit(int code) { prey_log_drain(2000); __real__exit(code); }
_Noreturn void __wrap_exit(int code)  { prey_log_drain(2000); __real_exit(code); }
_Noreturn void __wrap_abort(void)     { prey_log_drain(2000); __real_abort(); }
#endif
