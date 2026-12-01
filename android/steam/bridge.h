#pragma once
#include "cpu64.h"
#ifdef __cplusplus
extern "C" {
#endif
int win64_steam_configure(void *native_dso);
int win64_steam_import(CPU *cpu, const char *dll, const char *name);
int win64_steam_dispatch(CPU *cpu, uint64_t target);
void win64_steam_self_test(void);
void prey_steam_set_language(const char *language);
#ifdef __cplusplus
}
#endif
