#include "zip_files.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

typedef struct trace_path { struct trace_path *next; char path[]; } trace_path;
static trace_path *paths[4096];
static pthread_mutex_t trace_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t trace_once = PTHREAD_ONCE_INIT;
static int enabled;
static void trace_init(void) {
    const char *option = getenv("PORT_OPTION_FILE_TRACE");
    enabled = option && !strcmp(option,"1");
#ifdef __ANDROID__
    char prop[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.prey.filetrace",prop)>0 && !strcmp(prop,"1")) enabled=1;
#endif
}
void prey_file_trace(const char *path, uint64_t size, int writing) {
    int saved=errno;
    pthread_once(&trace_once,trace_init);
    if (!enabled || !path) { errno=saved; return; }
    char resolved[PATH_MAX];
    const char *key=realpath(path,resolved) ? resolved : path;
    unsigned hash=2166136261u;
    for (const unsigned char *p=(const unsigned char *)key; *p; ++p) hash=(hash^*p)*16777619u;
    unsigned slot=hash%4096;
    pthread_mutex_lock(&trace_lock);
    trace_path *entry=paths[slot];
    while (entry && strcmp(entry->path,key)) entry=entry->next;
    if (!entry) {
        entry=malloc(sizeof(*entry)+strlen(key)+1);
        if (entry) {
            strcpy(entry->path,key); entry->next=paths[slot]; paths[slot]=entry;
            fprintf(stderr,"PREY_FILE_OPEN %s size=%llu mode=%c\n",key,(unsigned long long)size,writing?'w':'r');
        }
    }
    pthread_mutex_unlock(&trace_lock);
    errno=saved;
}
void prey_file_trace_fd(int fd, int writing) {
    int saved=errno;
    pthread_once(&trace_once,trace_init);
    if (enabled && fd>=0) {
        char link[64],path[PATH_MAX]; struct stat st;
        snprintf(link,sizeof link,"/proc/self/fd/%d",fd);
        ssize_t n=readlink(link,path,sizeof(path)-1);
        if (n>0 && !fstat(fd,&st)) { path[n]=0; prey_file_trace(path,(uint64_t)st.st_size,writing); }
    }
    errno=saved;
}
