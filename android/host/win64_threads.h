#pragma once
#include "win64.h"
typedef struct {
    int (*attach)(CPU *cpu,uint64_t stack_low,size_t stack_bytes);
    void (*detach)(CPU *cpu);
    uint64_t (*call)(CPU *cpu,uint64_t target,uint64_t parameter);
    void *(*teb_current)(void);
} win64_thread_hooks;
/* Configure before any guest TLS API. process_ready is called only after the
 * real process/DLL attachment callbacks have completed. */
void win64_threads_configure(const win64_thread_hooks *hooks,size_t default_stack);
/* Adopt an already attached main guest context; does not declare readiness. */
void win64_threads_adopt_current(CPU *cpu);
void win64_threads_process_ready(void);
void win64_threads_watch_spins(void);
/* Diagnostic: rip and likely return addresses of every live guest thread. */
void win64_threads_dump_guest(const char *tag);
int win64_threads_call(CPU *c,const char *name);
/* Direct handler for a hot critical-section import, or NULL. */
void *win64_threads_fast_import(const char *name);
/* Kernel-only MSVC thread-name exception adapter; unrelated codes are unhandled. */
int win64_threads_raise_exception(CPU *cpu);
void win64_threads_self_test(void);
void win64_threads_name_self_test(void);
void win64_thread_id_self_test(void);
/* Drop every recursion this thread owns, then acquire that many times again. */
int win64_critical_release_depth(uint64_t address);
void win64_critical_restore_depth(uint64_t address, int depth);
/* CreateThread parameter of the one guest start at 0x181A20D60. 0 if none. */
uint64_t win64_threads_bank_parameter(void);
void win64_threads_note_bank_thread(uint64_t start, uint64_t parameter);
