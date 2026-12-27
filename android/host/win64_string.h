#pragma once
#include "cpu64.h"
int win64_string_call(CPU *cpu,const char *name);
int win64_string_fast_stricmp(CPU *cpu);
/* Direct handler of a hot function (chain step 26), or NULL. */
int (*win64_string_fast_import(const char *name))(CPU *);
void win64_string_self_test(void);
void win64_string_span_self_test(void);
void win64_convert_self_test(void);
