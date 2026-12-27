#pragma once
#include "win64.h"
int win64_sync_call(CPU *cpu,const char *name);
/* Direct handler of an SRW lock call (chain step 34), or NULL. */
int (*win64_sync_fast_import(const char *name))(CPU *);
void win64_sync_self_test(void);
/* Fail closed before unwinding a live synchronous INIT_ONCE callback. */
void win64_sync_thread_exit(void);
