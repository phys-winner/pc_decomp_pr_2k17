#include "prey_boot.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
extern int frostpunk_android_prepare_exit(void) __attribute__((weak));
extern void frostpunk_android_exiting(uint32_t code) __attribute__((weak));
extern void prey_start_stopped(const char *reason) __attribute__((weak)); /* bootstrap.c; only before the first frame */
_Noreturn void prey_process_exit(uint32_t code) {
    extern void prey_pathcache_report(const char *) __attribute__((weak));
    if (prey_pathcache_report) prey_pathcache_report("exit");
    extern void (*prey_pak_reporter)(const char *) __attribute__((weak));
    void (*pak)(const char *) = &prey_pak_reporter ? __atomic_load_n(&prey_pak_reporter, __ATOMIC_ACQUIRE) : 0;
    if (pak) pak("exit");
    if (frostpunk_android_prepare_exit && frostpunk_android_prepare_exit() != 0 && code == 0) code = 74;
    if (fflush(NULL) != 0 && code == 0) code = 74;
    struct stat st;
    if (fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode) && fsync(STDERR_FILENO) != 0 && code == 0) code = 74;
    if (prey_start_stopped) {
        char reason[80];
        snprintf(reason, sizeof reason, "the game ended before its first picture (exit code %u)", code);
        prey_start_stopped(reason);
    }
    if (frostpunk_android_exiting) frostpunk_android_exiting(code);
    _exit((int)code); /* No TLS/atexit callback may enter destroyed guest objects. */
}
