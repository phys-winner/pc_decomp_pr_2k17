/* Optional --wrap bindings for pre-existing direct-call objects. Undefined weak
 * __real symbols keep ordinary builds linkable; wrapped builds always expose
 * their unwrapped originals through the descriptor to avoid fallback recursion.
 * See build/ak/hot1-report.md for the linker flags (no lifted rebuild needed). */
extern void prey_native_hot_entry(CPU *, unsigned);
#ifdef PREY_HOT_BASE
#define PREY_HOT_ENTRY(kind, base, moon) \
    extern void __real_L_##base(CPU *) __attribute__((weak)); \
    void __wrap_L_##base(CPU *c) { prey_native_hot_entry(c, kind); }
#else
#define PREY_HOT_ENTRY(kind, base, moon) \
    extern void __real_L_##moon(CPU *) __attribute__((weak)); \
    void __wrap_L_##moon(CPU *c) { prey_native_hot_entry(c, kind); }
#endif
#include "native_hot_addresses.inc"
#undef PREY_HOT_ENTRY
static PreyGuestFn prey_hot_original(uint64_t va) {
#ifdef PREY_HOT_BASE
#define PREY_HOT_ENTRY(kind, base, moon) \
    if (va == UINT64_C(0x##base) && __real_L_##base) return __real_L_##base;
#else
#define PREY_HOT_ENTRY(kind, base, moon) \
    if (va == UINT64_C(0x##moon) && __real_L_##moon) return __real_L_##moon;
#endif
#include "native_hot_addresses.inc"
#undef PREY_HOT_ENTRY
    return NULL;
}
