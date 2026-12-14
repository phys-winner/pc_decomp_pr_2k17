#include "prey_boot.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
extern int frostpunk_android_prepare_exit(void) __attribute__((weak));
extern void frostpunk_android_exiting(uint32_t code) __attribute__((weak));
_Noreturn void prey_process_exit(uint32_t code) {
    if (frostpunk_android_prepare_exit && frostpunk_android_prepare_exit() != 0 && code == 0) code = 74;
    if (fflush(NULL) != 0 && code == 0) code = 74;
    struct stat st;
    if (fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode) && fsync(STDERR_FILENO) != 0 && code == 0) code = 74;
    if (frostpunk_android_exiting) frostpunk_android_exiting(code);
    _exit((int)code); /* No TLS/atexit callback may enter destroyed guest objects. */
}
