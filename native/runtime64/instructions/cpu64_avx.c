#include "instructions/cpu64_avx.h"
#include <pthread.h>
/* Guest CPUs are thread-owned. Distinct contexts on one host thread must keep
 * distinct upper halves, including calls between separate translation units. */
typedef struct YMMContext {
    CPU *owner;
    XMM upper[16];
    struct YMMContext *next;
} YMMContext;
static _Thread_local YMMContext *contexts;
static pthread_once_t cleanup_once=PTHREAD_ONCE_INIT;
static pthread_key_t cleanup_key;
static void cleanup_contexts(void *head) {
    YMMContext *p=head;
    while(p){YMMContext *next=p->next;free(p);p=next;}
}
static void create_cleanup_key(void) {if(pthread_key_create(&cleanup_key,cleanup_contexts))abort();}
XMM *guest_ymm_upper(CPU *c) {
    for(YMMContext *p=contexts;p;p=p->next)if(p->owner==c)return p->upper;
    YMMContext *p=(YMMContext*)calloc(1,sizeof(*p));
    if(!p)abort();
    p->owner=c;p->next=contexts;contexts=p;
    if(pthread_once(&cleanup_once,create_cleanup_key) || pthread_setspecific(cleanup_key,contexts))abort();
    return p->upper;
}
