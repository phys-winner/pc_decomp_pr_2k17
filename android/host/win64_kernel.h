#pragma once
#include "win64.h"
#include <stdio.h>
int win64_kernel_call(CPU *c, const char *name);
int win64_quiet_file_traces(void);
void win64_kernel_self_test(void);
void win64_kernel_mutex_self_test(void);
/* Win64 _stat64i32 (size32) or _stat64. Returns 0 or -1 and writes *crt_error. */
int win64_kernel_crt_stat(uint64_t path, int wide, uint64_t buffer, int size32, int *crt_error);
void win64_kernel_crt_stat_self_test(void);
void win64_kernel_copy_self_test(void);
void win64_kernel_overlapped_self_test(void);
void win64_kernel_filetime_self_test(void);
void win64_kernel_iocp_self_test(void);
/* Socket handles are not kernel objects. Associate records the file value as
 * given. post enqueues one packet on the same queue as PostQueuedCompletionStatus. */
void win64_iocp_remember(uint64_t file, uint64_t port, uint64_t key);
void win64_iocp_forget(uint64_t file);
int win64_iocp_lookup(uint64_t file, uint64_t *port, uint64_t *key);
int win64_iocp_post(uint64_t port, uint32_t bytes, uint64_t key, uint64_t overlapped);
int win64_kernel_set_event(uint64_t id);
/* 1 if a thread is blocked on this event, 2 if it is already signaled, else 0. */
int win64_kernel_event_state(uint64_t id);
void win64_kernel_attr_self_test(void);
/* CRT _findfirst64/_findnext64/_findclose and _wfindfirst64/_wfindnext64. Returns 1 when handled. */
int win64_kernel_crt_find(CPU *c,const char *name);
/* Host paths must be existing, disjoint directories, set before the first API. */
int win64_kernel_configure_roots(const char *game,const char *profile);
void win64_kernel_roots_self_test(void);
/* A running native thread owns the token's internal reference independently of
 * guest handles. complete releases that reference; acquired refs protect API
 * users racing CloseHandle. Destructors must not re-enter kernel APIs. */
uint64_t win64_kernel_thread_create(void *payload,void (*destroy)(void *),int inherit,void **token);
void *win64_kernel_thread_acquire(uint64_t id,uint32_t any_access,void **token);
void win64_kernel_thread_release(void *token);
void win64_kernel_thread_complete(void *token,uint32_t exit_code);
uint32_t win64_kernel_thread_exit_code(void *token);
uint64_t win64_kernel_thread_duplicate(void *token,uint32_t access,int inherit);
/* Private manual event: no guest handle is created. The queue owns one token
 * reference; each wait retains its own reference until unregistering. */
void *win64_kernel_queue_event_create(void);
void win64_kernel_queue_event_set(void *token,int signaled);
void win64_kernel_queue_event_destroy(void *token);
uint32_t win64_kernel_queue_wait(const uint64_t *ids,unsigned count,void *token,uint32_t milliseconds);
/* Anchored secure binary CRT open. Caller owns returned duplicate fd and token;
 * token keeps the file's sharing reservation until stream_close. No guest
 * handle or raw host path is exposed. Returns Windows CRT errno (zero success). */
/* append: 0 none, 1 write-only, 2 read+append (fopen "a+"). share < 0 keeps the
 * historical exclusive write / shared read. */
int win64_kernel_stream_open(uint64_t path,int wide,int writing,int append,int share,int *fd,void **token);
struct stat;
int win64_kernel_stream_zip_fd(void *token);
int win64_kernel_fd_stat(int fd,struct stat *st);
FILE *win64_kernel_stream_file(int fd,void *token,const char *mode);
void win64_kernel_stream_close(void *token);

/* Lock-free semaphores (PERF-PLAN 1.1): direct import handlers and counters. */
int win64_kernel_fast_sem_enabled(void);
int win64_kernel_fast_release_semaphore(CPU *c);
int win64_kernel_fast_wait_single(CPU *c);
int win64_kernel_fast_wait_single_ex(CPU *c);
void win64_kernel_sem_stats(uint64_t out[8]);
uint64_t win64_kernel_sem_objects(void);
void win64_kernel_semaphore_self_test(void);
