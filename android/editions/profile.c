/* PGO profile dump of an instrumented edition library (-fprofile-instr-generate in
 * PREY_LIFTED_EXTRA_FLAGS and PREY_LINK_EXTRA_FLAGS); inert in a normal build.
 * The profile runtime is private to each shared library, so the writer has to be linked into the
 * library that owns the counters.  QA stops the app with force-stop (no atexit): the cumulative
 * counters are rewritten every 30 s to files/pgo/prey-<pid>.profraw. */
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

extern int __llvm_profile_write_file(void) __attribute__((weak));
extern void __llvm_profile_set_filename(const char *) __attribute__((weak));

static int profile_snapshot(const char *path) {
    char temporary[740];
    if (snprintf(temporary, sizeof temporary, "%s.tmp", path) >= (int)sizeof temporary) return -1;
    /* LLVM appends cumulative raw records. Start fresh and publish only a complete snapshot. */
    if (unlink(temporary) && errno != ENOENT) return -1;
    __llvm_profile_set_filename(temporary);
    int status = __llvm_profile_write_file();
    if (!status) status = rename(temporary, path);
    if (status) unlink(temporary);
    return status;
}

static void *profile_thread(void *arg) {
    static char path[700];
    (void)arg;
    for (;;) {
        sleep(30);
        const char *base = getenv("PREY_PORT_DIR");
        if (!base) continue;
        if (!path[0]) {
            char dir[640];
            snprintf(dir, sizeof dir, "%s/pgo", base);
            mkdir(dir, 0770);
            snprintf(path, sizeof path, "%s/prey-%d.profraw", dir, (int)getpid());
        }
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        int status = profile_snapshot(path);
        clock_gettime(CLOCK_MONOTONIC, &b);
        fprintf(stderr, "PREY_PGO write status=%d ms=%.1f file=%s\n", status,
                (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6, path);
    }
    return NULL;
}

__attribute__((constructor)) static void profile_start(void) {
    pthread_t thread;
    if (!__llvm_profile_write_file || !__llvm_profile_set_filename) return;
    if (!pthread_create(&thread, NULL, profile_thread, NULL)) pthread_detach(thread);
}
