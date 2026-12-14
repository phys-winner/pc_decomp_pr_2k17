#ifndef PREY_CPU64_CONTROL_H
#define PREY_CPU64_CONTROL_H
#include "cpu64.h"
#ifdef CPU_NOESCAPE
void guest_unsupported_cpu(CPU *c CPU_NOESCAPE,uint64_t va,const char *text);
#endif
/* This port's guest_cpuid exposes neither XSAVE nor OSXSAVE. Consequently
 * XGETBV always raises #UD, including for ECX=0; it must not invent AVX state. */
static inline void guest_xgetbv(CPU *c,uint64_t pc) {
    (void)c;RECOMP_TODO(pc,"xgetbv: #UD (CPUID.XSAVE=0)");
}
/* Windows' INT 29h is noncontinuable fast-fail. Use the existing fatal guest
 * exception path, preserving the guest registers (RCX is the reason code). */
static inline void guest_int29(CPU *c,uint64_t pc) {
    (void)c;RECOMP_TODO(pc,"int 0x29: noncontinuable fast fail");
}
#endif
