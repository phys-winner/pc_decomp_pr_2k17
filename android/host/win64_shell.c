/* Explicit Android guest known-folder redirection, backed by the configured
 * kernel profile anchor. SHGetFolderPath is a query; profile provisioning is
 * separate and queries without CSIDL_FLAG_CREATE never create directories. */
#include "win64_shell.h"
#include "win64.h"
#include "win64_kernel.h"
#include "win64_window.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define E_INVALIDARG UINT32_C(0x80070057)
#define E_NOTIMPL UINT32_C(0x80004001)
#define MAX_PATH_UNITS 260
static const char *const paths[]={"C:\\PreyProfile","C:\\PreyProfile\\AppData","C:\\PreyProfile\\Pictures","C:\\Users\\Android\\Saved Games"};
enum { PATH_PROFILE=0, PATH_APPDATA=1, PATH_PICTURES=2, PATH_SAVED_GAMES=3, PATH_COUNT=4 };
static uint16_t wide_paths[PATH_COUNT][MAX_PATH_UNITS];
static const unsigned char saved_games_guid[16]={0xff,0x32,0x5c,0x4c,0x9d,0xbb,0xb0,0x43,0xb5,0xb4,0x2d,0x72,0xe5,0x4e,0xaa,0xa4};
#define KF_FLAG_SUPPORTED (0x8000u|0x4000u|0x2000u|0x1000u|0x800u|0x400u|0x200u|0x100u)
#define E_OUTOFMEMORY UINT32_C(0x8007000e)
static pthread_once_t paths_once=PTHREAD_ONCE_INIT;
static uint32_t hresult_error(uint32_t error){return error?UINT32_C(0x80070000)|(error&0xffff):0;}
static _Noreturn void shell_stop(const char *reason){fprintf(stderr,"STOP Win64 shell %s\n",reason);fflush(stderr);_Exit(73);}
static void initialize_paths(void){
    for(unsigned n=0;n<PATH_COUNT;++n){size_t length=strlen(paths[n]);if(length>=MAX_PATH_UNITS)shell_stop("redirected MAX_PATH policy");
        for(size_t i=0;i<=length;++i)wide_paths[n][i]=(unsigned char)paths[n][i];
        win64_region_add((uintptr_t)wide_paths[n],sizeof(wide_paths[n]),0);
    }
}
static uint32_t kernel(const char *name,unsigned path){
    CPU c={0};c.rcx=(uintptr_t)wide_paths[path];
    if(!win64_kernel_call(&c,name))shell_stop("missing kernel filesystem provider");return(uint32_t)c.rax;
}
static uint32_t directory(unsigned path,int create){
    if(create && !kernel("CreateDirectoryW",path) && win64_get_error()!=183)return hresult_error(win64_get_error());
    uint32_t attributes=kernel("GetFileAttributesW",path);
    if(attributes==UINT32_MAX)return hresult_error(win64_get_error());
    return attributes&0x10?0:hresult_error(267);
}
int win64_shell_provision(void){
    if(pthread_once(&paths_once,initialize_paths))shell_stop("path initialization");uint32_t saved=win64_get_error();
    uint32_t result=directory(PATH_PROFILE,0);if(!result)result=directory(PATH_APPDATA,1);if(!result)result=directory(PATH_PICTURES,1);if(!result)result=directory(PATH_SAVED_GAMES,1);
    if(result){win64_set_error(result&0xffff);return 0;}win64_set_error(saved);return 1;
}
static uint32_t folder_path(CPU *c){
    uint32_t folder=(uint32_t)win64_argument(c,1),type=(uint32_t)win64_argument(c,3);uint64_t token=win64_argument(c,2),out=win64_argument(c,4);
    if(!out || (folder&~UINT32_C(0xffff)))return E_INVALIDARG;
    uint32_t id=folder&0xff;int create=(folder&0x8000)!=0;
    if(id>0x3d)return E_INVALIDARG;
    /* shortcut: only the two proven CURRENT folders, ordinary user token and
     * CREATE flag are supported; other shell namespaces need an actual caller. */
    if(token || type || (folder&~UINT32_C(0x80ff)) || (id!=26 && id!=39)){
        *(uint16_t*)win64_pointer(out,2,1)=0;return E_NOTIMPL;
    }
    uint16_t *buffer=win64_pointer(out,MAX_PATH_UNITS*2,1);
    if(pthread_once(&paths_once,initialize_paths))shell_stop("path initialization");
    unsigned path=id==26?1:2;uint32_t saved=win64_get_error(),result=directory(path,create);win64_set_error(saved);
    if(result){buffer[0]=0;return result;}
    memcpy(buffer,wide_paths[path],(strlen(paths[path])+1)*2);return 0;
}
static uint32_t known_folder_logged(uint32_t flags,int token,uint32_t hr){
    static unsigned logged;
    if(logged<8){fprintf(stderr,"SHELL_KNOWN_FOLDER flags=0x%x token=%d hr=0x%x\n",flags,token,hr);++logged;}
    return hr;
}
static void store_pointer(uint64_t address,uint64_t value){memcpy(win64_pointer(address,8,1),&value,8);}
/* FOLDERID_SavedGames is the CryEngine user-folder anchor. The returned
 * UTF-16 path is a CoTaskMemAlloc block; CoTaskMemFree releases it. */
static uint32_t known_folder_path(CPU *c){
    uint64_t rfid=c->rcx,token=c->r8,out=c->r9;uint32_t flags=(uint32_t)c->rdx;
    if(!rfid||!out)return known_folder_logged(flags,token!=0,E_INVALIDARG);
    if(token||(flags&~KF_FLAG_SUPPORTED)||memcmp(win64_pointer(rfid,16,0),saved_games_guid,16)){
        store_pointer(out,0);return known_folder_logged(flags,token!=0,token||(flags&~KF_FLAG_SUPPORTED)?E_NOTIMPL:E_INVALIDARG);
    }
    if(pthread_once(&paths_once,initialize_paths))shell_stop("path initialization");
    uint32_t saved=win64_get_error(),result=directory(PATH_SAVED_GAMES,(flags&0x8000)!=0);win64_set_error(saved);
    if(result){store_pointer(out,0);return known_folder_logged(flags,0,result);}
    size_t chars=strlen(paths[PATH_SAVED_GAMES])+1;uint64_t block=win64_alloc(chars*2,0);
    if(!block){win64_set_error(saved);store_pointer(out,0);return known_folder_logged(flags,0,E_OUTOFMEMORY);}
    memcpy((void *)(uintptr_t)block,wide_paths[PATH_SAVED_GAMES],chars*2);store_pointer(out,block);win64_set_error(saved);
    return known_folder_logged(flags,0,0);
}
static uint32_t extract_icon(CPU *c){
    /* shortcut: no PE icon provider. Only the proven SDL first-icon request
     * is accepted; add real extraction if a caller ever requires icon handles. */
    if((uint32_t)c->rdx || (uint32_t)win64_argument(c,4)!=1)shell_stop("unsupported ExtractIconExW index/count");
    size_t n=0;
    for(;n<MAX_PATH_UNITS;++n){uint16_t ch;memcpy(&ch,win64_pointer(c->rcx+n*2,2,0),2);if(!ch)break;}
    if(n==MAX_PATH_UNITS)shell_stop("ExtractIconExW filename exceeds proven MAX_PATH");
    void *large=c->r8?win64_pointer(c->r8,8,1):NULL,*small=c->r9?win64_pointer(c->r9,8,1):NULL;
    uint64_t zero=0;if(large)memcpy(large,&zero,8);if(small)memcpy(small,&zero,8);
    win64_set_error(50);return UINT32_MAX;
}
int win64_shell_call(CPU *c,const char *name){
    if(!strcmp(name,"DragAcceptFiles")){win64_window_drag_accept_files(c);return 1;}
    if(!strcmp(name,"ExtractIconExW")){c->rax=extract_icon(c);return 1;}
    if(!strcmp(name,"SHGetKnownFolderPath")){c->rax=known_folder_path(c);return 1;}
    if(strcmp(name,"SHGetFolderPathW"))return 0;c->rax=folder_path(c);return 1;
}
void win64_shell_self_test(void){
    uint32_t saved_error=win64_get_error();uint64_t stack=win64_alloc(64,1),out=win64_alloc(520,1);if(!stack||!out)shell_stop("self-test allocation");
    uint64_t *argument=win64_pointer(stack+40,8,1);*argument=out;
    CPU c={0};c.rsp=stack;c.rdx=UINT64_C(0x1001a);CPU saved=c;
    *(uint16_t*)win64_pointer(out,2,1)=0xa5a5;
    if(!win64_shell_call(&c,"SHGetFolderPathW") || c.rax!=E_INVALIDARG || *(uint16_t*)win64_pointer(out,2,0)!=0xa5a5)shell_stop("invalid-CSIDL/no-write ABI");
    c.rax=saved.rax;if(memcmp(&c,&saved,sizeof(c)))shell_stop("CPU/RSP preservation");
    c.rdx=0x801a;*argument=0;if(!win64_shell_call(&c,"SHGetFolderPathW") || c.rax!=E_INVALIDARG)shell_stop("NULL output HRESULT");
    const uint16_t filename[]={'x',0};memcpy(win64_pointer(out+32,sizeof(filename),1),filename,sizeof(filename));
    uint64_t canary=UINT64_MAX;memcpy(win64_pointer(out,8,1),&canary,8);memcpy(win64_pointer(out+8,8,1),&canary,8);
    memset(&c,0xa5,sizeof(c));c.rcx=out+32;c.rdx=0;c.r8=out;c.r9=out+8;c.rsp=stack;*argument=1;saved=c;
    int saved_errno=errno;errno=2718;
    if(!win64_shell_call(&c,"ExtractIconExW") || c.rax!=UINT32_MAX || win64_get_error()!=50 || errno!=2718 ||
       *(uint64_t*)win64_pointer(out,8,0) || *(uint64_t*)win64_pointer(out+8,8,0))shell_stop("icon-unavailable error/output ABI");
    c.rax=saved.rax;if(memcmp(&c,&saved,sizeof(c)))shell_stop("icon CPU/RSP preservation");errno=saved_errno;
    saved=c;if(win64_shell_call(&c,"UnknownShellFunction") || memcmp(&c,&saved,sizeof(c)))shell_stop("unknown import protocol");
    win64_free(out);win64_free(stack);win64_set_error(saved_error);
    fprintf(stderr,"WIN64_SHELL_SELF_TEST invalid_CSIL_NULL_HRESULT=1 icon_unavailable50=1 no_filesystem_write=1 no_rsp_pop=1 passed\n");
}
static int wide_equals(uint64_t address,const char *text){
    for(size_t i=0;;++i){uint16_t unit;memcpy(&unit,win64_pointer(address+i*2,2,0),2);unsigned char expected=(unsigned char)text[i];if(unit!=expected)return 0;if(!expected)return 1;}
}
void win64_shell_saved_games_self_test(void){
    unsigned char guid[16],other[16];memcpy(guid,saved_games_guid,16);memset(other,0,16);
    uint64_t stack[16],out=0;memset(stack,0,sizeof(stack));
    win64_region_add((uintptr_t)guid,sizeof(guid),0);win64_region_add((uintptr_t)other,sizeof(other),0);
    win64_region_add((uintptr_t)&out,sizeof(out),1);win64_region_add((uintptr_t)stack,sizeof(stack),1);
    uint32_t saved=win64_get_error();
    CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)guid;c.rdx=0xa000;c.r9=(uintptr_t)&out;
    if(!win64_dispatch_import(&c,"shell32.dll","SHGetKnownFolderPath")||c.rax||!out||!wide_equals(out,paths[PATH_SAVED_GAMES]))shell_stop("saved games path");
    CPU attr={0};attr.rcx=out;
    if(!win64_kernel_call(&attr,"GetFileAttributesW")||!(attr.rax&0x10))shell_stop("saved games directory");
    uint64_t path=out;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=path;
    if(!win64_dispatch_import(&c,"ole32.dll","CoTaskMemFree"))shell_stop("saved games free");
    out=0x1111;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)other;c.rdx=0xa000;c.r9=(uintptr_t)&out;
    if(!win64_dispatch_import(&c,"shell32.dll","SHGetKnownFolderPath")||(int32_t)c.rax>=0||out)shell_stop("unknown folder");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)guid;c.rdx=0xa000;
    if(!win64_dispatch_import(&c,"shell32.dll","SHGetKnownFolderPath")||c.rax!=E_INVALIDARG)shell_stop("NULL known-folder output");
    out=0x2222;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)guid;c.rdx=0xa000;c.r8=1;c.r9=(uintptr_t)&out;
    if(!win64_dispatch_import(&c,"shell32.dll","SHGetKnownFolderPath")||(int32_t)c.rax>=0||out)shell_stop("known-folder token");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=16;
    if(!win64_dispatch_import(&c,"ole32.dll","CoTaskMemAlloc")||!c.rax)shell_stop("CoTaskMemAlloc");
    uint64_t block=c.rax;memset(win64_pointer(block,16,1),0x5a,16);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=block;
    if(!win64_dispatch_import(&c,"api-ms-win-crt-heap-l1-1-0.dll","_msize")||c.rax!=16)shell_stop("_msize");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=block;if(!win64_dispatch_import(&c,"ole32.dll","CoTaskMemFree"))shell_stop("CoTaskMemFree");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];if(!win64_dispatch_import(&c,"ole32.dll","CoTaskMemFree"))shell_stop("CoTaskMemFree NULL");
    win64_region_remove((uintptr_t)guid);win64_region_remove((uintptr_t)other);win64_region_remove((uintptr_t)&out);win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    fprintf(stderr,"PREY_SHELL_SELF_TEST saved_games=1 created=1 cotask=1 passed\n");
}
