#include "win64_openal.h"
int win64_openal_configure(const char *dso_path, const char *config_root) { (void)dso_path; (void)config_root; return 1; }
int win64_openal_dispatch(CPU *cpu, uint64_t original_target) { (void)cpu; (void)original_target; return 0; }
int win64_openal_winmm_call(CPU *cpu, const char *name) { (void)cpu; (void)name; return 0; }
void win64_openal_shutdown(void) {}
void win64_openal_pause(int paused) { (void)paused; }
void win64_openal_self_test(void) {}
