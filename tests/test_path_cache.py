"""Run the production resolver with a counted, case-sensitive filesystem on Windows.

The fixture implements the POSIX *at interface (including d_type and NOFOLLOW)
over a small tree. The game path translator, walk, cache and ZIP index are real.
"""
import shutil
import struct
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "android/host"
NATIVE = ROOT / "android/launcher/native"


def section(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


def test_path_cache(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("requires Zig")
    kernel = (HOST / "win64_kernel.c").read_text(encoding="utf-8")
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    assert "if (resumed) prey_pathcache_resume();" in section(
        app, "int resumed = value == APP_CMD_RESUME;", "pad_lifecycle(-1, resumed)")
    zip_c = (HOST / "zip_files.c").read_text(encoding="utf-8")
    source = (
        SHIM
        + section(zip_c, "static const char *mount_path(", "static int count_sidecars(")
        + section(zip_c, "static void entry_stat(", "int fp_data_open(")
        + section(zip_c, "static int directory_stat(", "typedef struct { fp_data_file")
        + section(kernel, "static const char guest_game", "static int bo_misscache")
        + section(kernel, "typedef struct {int profile,diagnostic;", "int win64_kernel_configure_roots(")
        + section(kernel, '#include "prey_path_cache.inc"', "/* QA diagnostic only:")
        + section(kernel, "static int resolve_component(", "static int guest_path(")
        + section(kernel, "static int content_lookup(", "/* Launcher switch")
        + FIND_SHIM
        + section(kernel, "static int fold_equal(", "static int find_next(")
        + """
static uint64_t mapping_size(int fd,struct stat snapshot) {
    struct {struct {struct {int fd,zipped;struct {struct stat stat;} data;} file;} u;} handle={0},*file=&handle;
    handle.u.file.fd=fd;handle.u.file.data.stat=snapshot;
    char *name=NULL;
    uint64_t bytes=0;
"""
        + section(kernel[kernel.index("static uint64_t create_mapping("):],
                  "struct stat st;", "if(!bytes){free(name);")
        + "return bytes;\n}\n"
        + MAIN
    )
    (tmp_path / "test.c").write_text(source, encoding="utf-8")
    (tmp_path / "archive").write_bytes(b"abcdef")
    for edition in (b"", b"Whiplash/"):
        entries = [(b"Data/Side.bin", 1), (b"Data/Zip.bin", 0), (b"Virtual/Zip.bin", 0),
                   (b"Data/Twin", 0), (b"Data/Absent.bin", 1)]
        data = bytearray(struct.pack("<4sIQ32x", b"ZMI1", len(entries), 6))
        for path, flags in entries:
            path = edition + path
            data.extend(struct.pack("<QQIIQH", 0, 6, 0, flags, 100000, len(path)))
            data.extend(path)
        (tmp_path / ("nested" if edition else "base")).write_bytes(data)
    exe = tmp_path / "test.exe"
    subprocess.run([zig, "cc", "-std=c11", "-O1", "-I", HOST, "-I", NATIVE,
                    "test.c", NATIVE / "zipmount.c", "-o", exe], cwd=tmp_path, check=True)
    for edition in ("base", "nested"):
        subprocess.run([exe, edition], cwd=tmp_path, check=True, timeout=30)


def test_shader_seed_requires_complete_read(tmp_path):
    from test_fx2 import compile_run

    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    copy = section(app, 'FILE *f = fopen(part, "wb");', 'else unlink(part);')
    compile_run(tmp_path, r"""
#include <assert.h>
#include <stdio.h>
static int published, discarded;
#define fopen(a,b) tmpfile()
#define AAsset_read(a,b,c) (calls++ ? end : 4)
#define AAsset_getLength64(a) length
#define AAsset_close(a) ((void)0)
#define rename(a,b) (++published,0)
#define unlink(a) (++discarded)
static void extract(int length,int end){
    const char *seeds[]={"cache"};
    int calls=0,i=0;
""" + copy + r"""else unlink(part);
}
int main(void){
    extract(8,-1);
    extract(8,0);
    extract(4,-1);
    assert(!published && discarded==3);
    extract(4,0);
    assert(published==1 && discarded==3);
}
""")


SHIM = r"""
#define _GNU_SOURCE
#undef NDEBUG
#include <assert.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>
#include "zipmount.h"
#undef assert
#define assert(x) do { if(!(x)){fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);exit(1);} } while(0)
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#define pthread_mutex_t SRWLOCK
#define pthread_cond_t CONDITION_VARIABLE
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define PTHREAD_COND_INITIALIZER CONDITION_VARIABLE_INIT
#define pthread_mutex_lock AcquireSRWLockExclusive
#define pthread_mutex_unlock ReleaseSRWLockExclusive
#define pthread_cond_broadcast WakeAllConditionVariable
#define pthread_cond_wait(c,m) SleepConditionVariableSRW(c,m,INFINITE,0)
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <pthread.h>
#include <strings.h>
enum { ERROR_FILE_NOT_FOUND=2, ERROR_PATH_NOT_FOUND=3, ERROR_ACCESS_DENIED=5,
       ERROR_NOT_SUPPORTED=50, ERROR_FILENAME_EXCED_RANGE=206 };
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#ifndef NAME_MAX
#define NAME_MAX 255
#endif
#define stat fixture_stat
struct stat { uint64_t st_mode, st_size, st_dev, st_ino, st_nlink;
              struct timespec st_mtim,st_atim,st_ctim; };
#ifndef S_IFDIR
#define S_IFDIR 0040000
#define S_IFREG 0100000
#endif
#define DT_DIR 4
#define DT_UNKNOWN 0
#define DT_LNK 10
#define DT_REG 8
#define S_ISLNK(m) (((m)&0170000)==0120000)
#define S_ISREG(m) (((m)&0170000)==S_IFREG)
#define S_ISDIR(m) (((m)&0170000)==S_IFDIR)
#define PROP_VALUE_MAX 92
static int enabled;
#define __system_property_get(k,v) strcpy(v,enabled?"1":"0")
#define realpath(a,b) strcpy(b,a)
#define O_DIRECTORY 2
#define O_NOFOLLOW 4
#define O_CLOEXEC 8
#define O_RDONLY 0
#define O_NONBLOCK 16
#define AT_SYMLINK_NOFOLLOW 1
#define F_DUPFD_CLOEXEC 1
#define pthread_once(a,b) ((void)0)
#define io_diag_on 0
#define io_scan_success(...) ((void)0)
static int bo_misscache=1,roots_configured=1;
static int (*frostpunk_switch_ui)(void);
static const char *game_root="/game",*profile_root="/game/userdata/profile",*diagnostics_root="/game/userdata";
static pthread_mutex_t kernel_mutex=PTHREAD_MUTEX_INITIALIZER;
static _Thread_local int error;
static void win64_set_error(int e){error=e;}
static int win64_get_error(void){return error;}
static int error_value(int e,int v){error=e;return v;}
static int posix_error(int e){return e==ENOENT?2:e==ENOTDIR?3:5;}
static uint64_t io_clock(void){return (uint64_t)clock()*1000000000/CLOCKS_PER_SEC;}
static zm_mount *mount;
static char mount_prefix[PATH_MAX];
static int fp_data_root_matches(const char *p){return mount!=NULL;}
static _Atomic unsigned opens,stats,scans,reads;
static struct node {int parent,type,size;char name[48];} nodes[10060];
static int count, replacement;
static int add(int parent,const char *name,int type,int size) {
    int i=++count;nodes[i]=(struct node){parent,type,size};strcpy(nodes[i].name,name);return i;
}
static int child(int fd,const char *name) {
    assert(!strchr(name,'/'));
    for(int i=1;i<=count;i++)if(nodes[i].parent==fd&&!strcmp(name,nodes[i].name))return i;
    errno=ENOENT;return -1;
}
static int root_open(const char *path,int flags) {
    ++opens;assert(flags&O_NOFOLLOW);
    if(!strcmp(path,game_root))return 1;
    if(!strcmp(path,profile_root))return 3;
    assert(!strcmp(path,diagnostics_root));return 2;
}
static int fixture_openat(int fd,const char *name,int flags) {
    ++opens;assert(flags&O_NOFOLLOW);
    int i=child(fd,name);if(i<0)return -1;
    if(nodes[i].type==DT_LNK||((flags&O_DIRECTORY)&&nodes[i].type!=DT_DIR)){errno=ENOTDIR;return -1;}
    return i;
}
static int fixture_fstat(int fd,struct stat *st) {
    ++stats;struct node *n=nodes+fd;
    *st=(struct stat){.st_mode=(n->type==DT_DIR?S_IFDIR:n->type==DT_LNK?0120000:S_IFREG)|0444,
       .st_size=n->size,.st_ino=fd,.st_mtim={fd==replacement?456:123,456}};return 0;
}
static int fixture_fstatat(int fd,const char *name,struct stat *st,int flags) {
    assert(flags==AT_SYMLINK_NOFOLLOW);
    int i=child(fd,name);if(i<0){++stats;return -1;}return fixture_fstat(i,st);
}
struct dirent {int d_type;char d_name[48];};
typedef struct {int fd,index;struct dirent entry;} DIR;
static DIR *fdopendir(int fd){++scans;DIR *d=calloc(1,sizeof *d);d->fd=fd;return d;}
static struct dirent *readdir(DIR *d){
    ++reads;
    while(++d->index<=count){
        struct node *n=nodes+d->index;
        if(n->parent!=d->fd)continue;
        d->entry.d_type=n->type;strcpy(d->entry.d_name,n->name);return &d->entry;
    }
    return NULL;
}
#define open root_open
#define openat fixture_openat
#define fstat fixture_fstat
#define fstatat fixture_fstatat
#define fcntl(fd,cmd,arg) (fd)
#define close(fd) ((void)(fd))
#define dup(fd) (fd)
#define closedir free
#define rewinddir(d) ((d)->index=0)
"""

FIND_SHIM = r"""
typedef struct {struct {struct {
    DIR *directory;char *pattern,*archive_folder;int all,directories,sensitive,parent,physical_done;
    size_t zip_cursor;pc_dir *cached;pc_entry *cursor;
} find;} u;} object;
#define dirfd(d) ((d)->fd)
#define readonly_at(...) 0
#define write_crt_find(...) 0
#define put32(...) ((void)0)
#define stat_times(...) ((void)0)
#define encode_find_name(p,n,w) (strcpy((char *)(p),n)!=NULL)
#define win64_pointer(p,n,w) ((void *)(uintptr_t)(p))
typedef char find_data_w[592],find_data_a[320];
"""

MAIN = r"""
static int probe(const char *name,int expected) {
    path_info path;struct stat st={0};error=0;
    pthread_mutex_lock(&kernel_mutex);
    int ok=translate_path(name,&path,0)&&stat_path(&path,&st);
    pthread_mutex_unlock(&kernel_mutex);
    if(expected>=0)assert(ok&&st.st_size==expected);
    else assert(!ok&&error==-expected);
    return st.st_mtim.tv_sec;
}
static void changed(const char *name){
    path_info path;assert(translate_path(name,&path,0));pc_changed(&path);
}
static void load(int on){
    enabled=on;pc_init();assert(pc_enabled==on);
    opens=stats=scans=reads=0;
    for(int i=0;i<1000;i++)
        if(i%2)probe("Data/Levels/A/B/C/Map.pak",7);
        else probe("Data/Levels/A/B/C/Missing.pak",-2);
    printf("cache=%d 1000 probes open/openat=%u stat=%u fdopendir=%u readdir=%u\n",
           on,(unsigned)opens,(unsigned)stats,(unsigned)scans,(unsigned)reads);
    if(!on)assert(opens==6000&&stats==7500);
    else assert(opens==6&&stats==1&&scans==6);
}
#ifdef _WIN32
static DWORD WINAPI reader(void *p)
#else
static void *reader(void *p)
#endif
{
    for(int i=0;i<1000;i++){probe("BIG/9999.PAK",9999);probe("Big/not-here",-2);}
    return 0;
}
int main(int argc,char **argv){
    assert(argc==2);
    FILE *f=fopen("archive","rb");assert(f);
    mount=zm_open(fileno(f),argv[1],NULL);assert(mount);
    if(!strcmp(argv[1],"nested"))strcpy(mount_prefix,"Whiplash");
    add(0,"game",DT_DIR,0);add(1,"userdata",DT_DIR,0);add(2,"profile",DT_DIR,0);
    int data=add(1,"Data",DT_DIR,0),d=data;
    const char *names[]={"Levels","A","B","C"};
    for(int i=0;i<4;i++)d=add(d,names[i],DT_DIR,0);
    int map=add(d,"Map.pak",DT_REG,7);
    add(data,"Side.bin",DT_REG,42);
    add(data,"Twin",DT_REG,11);add(data,"twin",DT_REG,12);
    add(data,"Link",DT_LNK,0);
    int big=add(1,"Big",DT_DIR,0);
    for(int i=0;i<10000;i++){char b[48];sprintf(b,"%d.pak",i);add(big,b,DT_REG,i);}
    load(0);load(1);
    opens=stats=scans=reads=0;
    assert(probe("c:/prey/dAtA/levels/a/b/c/map.PAK",7)==123);
    probe("Data/twin",12);probe("Data/TWIN",11);
    assert(probe("Data/Side.bin",42)==123);
    assert(probe("Data/Zip.bin",6)==100);probe("Virtual/Zip.bin",6);probe("Data/Absent.bin",-2);
    probe("Data/no/file",-3);probe("Data/Levels/../missing",-2);
    assert(!opens&&stats==3&&!scans&&!reads);
    path_info p;pc_match m;
    int fd=-1;struct stat st;
    nodes[map].parent=-1;
    replacement=add(d,"Map.pak",DT_REG,3);
    pthread_mutex_lock(&kernel_mutex);
    assert(translate_path("Data/Levels/A/B/C/MAP.PAK",&p,0)&&content_lookup(&p,&m,&st,&fd,O_RDONLY));
    pthread_mutex_unlock(&kernel_mutex);
    assert(fd==replacement&&opens==1&&stats==4);
    assert(st.st_ino==fd&&st.st_size==3&&st.st_mtim.tv_sec==456);
    assert(probe("Data/Levels/A/B/C/Map.pak",3)==456&&stats==4);
    nodes[fd].size=2;
    assert(mapping_size(fd,st)==2);
    assert(translate_path("Data",&p,0)&&pc_lookup(&p,1,&m));
    object o={0};char result[592];
    o.u.find.cached=m.dir;o.u.find.cursor=m.dir->first;
    o.u.find.pattern="*.bin";o.u.find.archive_folder="Data";
    assert(find_step(&o,(uintptr_t)result,0,1,0)&&!strcmp(result+44,"Side.bin"));
    assert(find_step(&o,(uintptr_t)result,0,0,0)&&!strcmp(result+44,"Zip.bin"));
    assert(!find_step(&o,(uintptr_t)result,0,0,0)&&error==18);
    o.u.find.zip_cursor=0;o.u.find.cursor=m.dir->first;o.u.find.pattern="twin";
    assert(find_step(&o,(uintptr_t)result,0,1,0)&&!strcmp(result+44,"Twin"));
    assert(find_step(&o,(uintptr_t)result,0,0,0)&&!strcmp(result+44,"twin"));
    assert(!find_step(&o,(uintptr_t)result,0,0,0)&&error==18);
    pc_release(m.dir);
    probe("Data/Link/file",-3);probe("Data/Link",-5);probe("Data/../../outside",-5);
    assert(!translate_path("C:/Prey/Data/Side.bin",&p,1)&&error==5);
    probe("Data/new",-2);int created=add(data,"new",DT_REG,10);
    changed("data/new");probe("Data/NEW",10);
    strcpy(nodes[created].name,"next");changed("Data/new");changed("Data/next");
    probe("Data/new",-2);probe("Data/next",10);
    nodes[created].parent=-1;changed("Data/next");probe("Data/next",-2);
    /* A directory recreated with the same spelling must get a fresh fd.
       An existing Find cursor still pins the removed listing. */
    assert(translate_path("Data/Levels/A/B/C",&p,0)&&pc_lookup(&p,1,&m));
    strcpy(nodes[d].name,"Moved");changed("Data/Levels/A/B/C");changed("Data/Levels/A/B/Moved");
    int fresh=add(nodes[d].parent,"C",DT_DIR,0);add(fresh,"Map.pak",DT_REG,55);
    probe("Data/Levels/A/B/C/Map.pak",55);probe("Data/Levels/A/B/Moved/Map.pak",2);
    assert(pc_find(m.dir,"Map.pak"));pc_release(m.dir);
    probe("Data/Extra.pak",-2);
    assert(translate_path("Data",&p,0)&&pc_lookup(&p,1,&m));
    add(data,"Extra.pak",DT_REG,13);
    strcpy(nodes[fresh].name,"Old");
    add(add(nodes[d].parent,"C",DT_DIR,0),"Map.pak",DT_REG,88);
    prey_pathcache_resume();
    int cold=0;
    assert(pc_find(m.dir,"Levels")&&!pc_get(m.dir,"Levels","Data/Levels",&cold));
    pc_release(m.dir);
    probe("Data/Extra.pak",13);
    probe("Data/Levels/A/B/C/Map.pak",88);
    probe("userdata/profile/save",-2);
    int save=add(3,"save",DT_REG,4);probe("userdata/profile/save",4);
    nodes[save].size=9;probe("C:/PreyProfile/save",9);probe("userdata/profile/save",9);
    int log=add(2,"native.log",DT_REG,8);probe("userdata/native.log",8);
    nodes[log].size=20;probe("userdata/native.log",20);
    const char *mutable[]={"C:/PreyProfile/slot","%USER%/slot","user/slot","userdata/x",
                           "Game.log","Screenshots/a","ShaderCache/b","Config/test","prey-texture-cache/a"};
    for(size_t i=0;i<sizeof mutable/sizeof *mutable;i++)
        assert(translate_path(mutable[i],&p,0)&&!pc_content(&p));
    unsigned before=scans;
#ifdef _WIN32
    HANDLE t[2];for(int i=0;i<2;++i)t[i]=CreateThread(NULL,0,reader,NULL,0,NULL);
    assert(WaitForMultipleObjects(2,t,TRUE,20000)==WAIT_OBJECT_0);
    for(int i=0;i<2;i++)CloseHandle(t[i]);
#else
    pthread_t t[2];for(int i=0;i<2;i++)assert(!pthread_create(t+i,NULL,reader,NULL));
    for(int i=0;i<2;i++)pthread_join(t[i],NULL);
#endif
    assert(scans==before+1);
    assert(translate_path("BIG",&p,0)&&pc_lookup(&p,1,&m));
    size_t entries=0;
    for(pc_entry *e=m.dir->first;e;e=e->next){assert(pc_find(m.dir,e->name)==e);++entries;}
    assert(entries==10000&&pc_bytes<PC_LIMIT);
    pc_release(m.dir);prey_pathcache_report(argv[1]);zm_close(mount);fclose(f);
    return 0;
}
"""
