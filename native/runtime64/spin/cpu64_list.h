/* The engine's lock-free growing lists: an index is claimed with lock xadd and, below the limit, the entry is written
 * without the lock.  A thread that finds the list full stores the new size in the "growing" field, issues a full fence,
 * copies the old array and only then switches the pointer and the size.  A writer held up between reading the pointer
 * and storing writes into the old array after the copy: its entry is lost, and the slot keeps an entry of an earlier frame.
 * The writer checks for that after its store (Dekker with the grower's fence): either the copy saw the store, or this
 * load sees a growing size that differs from the size read BEFORE the limit and the pointer.  Then the entry is written
 * again under the lock.  The old array stays allocated until the list's next use, so the first store is harmless. */
#ifndef RECOMP_CPU64_LIST_H
#define RECOMP_CPU64_LIST_H
#include "cpu64_spin.h"
/* An `if` with a goto would change the function's profile hash (front-end PGO) and drop its counts; asm goto does not. */
#if defined(__aarch64__)
#define LIST_BRANCH_IF_DIFFERENT(a, b, label) __asm__ goto("cmp %w0, %w1\n\tb.ne %l[" #label "]" : : "r"(a), "r"(b) : "cc" : label)
#else
#define LIST_BRANCH_IF_DIFFERENT(a, b, label) __asm__ goto("cmpl %0, %1\n\tjne %l[" #label "]" : : "r"(a), "r"(b) : "cc" : label)
#endif
static inline __attribute__((always_inline)) uint32_t list_growing(uint64_t field) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return __atomic_load_n((const uint32_t *)(uintptr_t)field, __ATOMIC_RELAXED);
}
#define LIST_AGAIN_IF_MOVED(field, size_before, label) LIST_BRANCH_IF_DIFFERENT(list_growing(field), size_before, label)
#endif
