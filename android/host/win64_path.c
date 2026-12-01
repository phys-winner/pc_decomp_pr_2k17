/* SHLWAPI UTF16 path strings; these operations never access the filesystem. */
#include "win64_path.h"
#include "win64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_UNITS 260
static _Noreturn void path_stop(const char *reason){fprintf(stderr,"STOP Win64 path %s\n",reason);fflush(stderr);_Exit(73);}
static int drive_letter(uint16_t u){return(u>='A'&&u<='Z')||(u>='a'&&u<='z');}
static uint16_t unit(uint64_t address,size_t index){
    if(address>UINT64_MAX-index*2)path_stop("UTF16 address overflow");
    uint16_t u;memcpy(&u,win64_pointer(address+index*2,2,0),2);return u;
}
static uint32_t relative(uint64_t address){
    if(!address)return 1;uint16_t first=unit(address,0);
    if(first=='\\')return 0;
    return !drive_letter(first)||unit(address,1)!=':';
}
static unsigned char narrow_at(uint64_t address,size_t index){
    if(address>UINT64_MAX-index)path_stop("narrow address overflow");
    return *(const unsigned char *)win64_pointer(address+index,1,0);
}
static uint32_t relative_a(uint64_t address){
    if(!address)return 1;unsigned char first=narrow_at(address,0);if(!first)return 1;
    if(first=='\\'||first=='/')return 0;
    return !(drive_letter(first)&&narrow_at(address,1)==':');
}
static uint32_t strip_root_a(uint64_t address){
    if(!address)return 0;
    unsigned char text[260];size_t n=0;
    for(;n<259;++n){text[n]=narrow_at(address,n);if(!text[n])break;}
    if(n==259)path_stop("PathStripToRootA exceeds MAX_PATH");
    size_t root=0;
    if(n>=2&&text[0]=='\\'&&text[1]=='\\'){
        size_t i=2;while(i<n&&text[i]!='\\'&&text[i]!='/')++i;if(i>=n||i==2)return 0;
        ++i;size_t share=i;while(i<n&&text[i]!='\\'&&text[i]!='/')++i;if(i==share)return 0;root=i;
    }else if(n>=2&&drive_letter(text[0])&&text[1]==':')root=(n>=3&&(text[2]=='\\'||text[2]=='/'))?3:2;
    else if(n&&(text[0]=='\\'||text[0]=='/'))root=1;
    else return 0;
    unsigned char zero=0;memcpy(win64_pointer(address+root,1,1),&zero,1);return 1;
}
static uint32_t canonicalize(uint64_t destination,uint64_t source){
    if(!destination){win64_set_error(87);return 0;}
    void *buffer=win64_pointer(destination,PATH_UNITS*2,1);
    if(!source){memset(buffer,0,2);win64_set_error(87);return 0;}
    /* Native SHLWAPI clears the destination before reading the input. */
    if(destination==source){memcpy(buffer,(uint16_t[]){'\\',0},4);return 1;}
    uint16_t input[PATH_UNITS],output[PATH_UNITS];size_t length=0;
    for(;length<PATH_UNITS;++length){input[length]=unit(source,length);if(!input[length])break;}
    /* shortcut: the proven game calls use MAX_PATH DOS strings and distinct
     * buffers; extend long-path/UNC/device namespaces only for an actual caller. */
    if(length==PATH_UNITS)path_stop("input exceeds MAX_PATH contract");
    if(length>=2&&input[0]=='\\'&&input[1]=='\\')path_stop("UNC/device namespace is unsupported");
    uint64_t input_bytes=(length+1)*2;
    if(source<destination+PATH_UNITS*2&&destination<source+input_bytes)path_stop("partially overlapping path buffers");
    size_t used=0,floor=0,i=0;
    if(length>=3&&drive_letter(input[0])&&input[1]==':'&&input[2]=='\\'){
        memcpy(output,input,6);used=floor=i=3;
    }else if(length&&input[0]=='\\'){output[used++]='\\';floor=i=1;}
    while(i<length){
        size_t end=i;while(end<length&&input[end]!='\\')++end;
        size_t count=end-i;
        if(count>256){memset(buffer,0,2);win64_set_error(206);return 0;}
        int two_root=used==2&&output[0]=='\\'&&output[1]=='\\';
        if(count==1&&input[i]=='.'){
            if(end==length){if(used>floor&&output[used-1]=='\\'&&!two_root)--used;i=end;}
            else i=end+1;
        }else if(count==2&&input[i]=='.'&&input[i+1]=='.'){
            if(two_root)i=end+1;
            else if(used){
                if(used>floor&&output[used-1]=='\\')--used;
                while(used>floor&&output[used-1]!='\\')--used;
                if(end==length){if(used>floor&&output[used-1]=='\\')--used;i=end;}
                else i=used?end+1:end;
            }else i=end+1;
        }else{
            if(count>PATH_UNITS-1-used){memset(buffer,0,2);win64_set_error(206);return 0;}
            memcpy(output+used,input+i,count*2);used+=count;i=end;
        }
        if(i<length&&input[i]=='\\'){
            if(used==PATH_UNITS-1){memset(buffer,0,2);win64_set_error(206);return 0;}
            output[used++]='\\';++i;
        }
    }
    while(used&&output[used-1]=='.')--used;
    if(used==2&&drive_letter(output[0])&&output[1]==':')output[used++]='\\';
    if(!used)output[used++]='\\';output[used]=0;
    memcpy(buffer,output,(used+1)*2);return 1;
}
int win64_path_call(CPU *c,const char *name){
    if(!strcmp(name,"PathIsRelativeW")){c->rax=relative(win64_argument(c,0));return 1;}
    if(!strcmp(name,"PathIsRelativeA")){c->rax=relative_a(win64_argument(c,0));return 1;}
    if(!strcmp(name,"PathStripToRootA")){c->rax=strip_root_a(win64_argument(c,0));return 1;}
    if(!strcmp(name,"PathCanonicalizeW")){c->rax=canonicalize(win64_argument(c,0),win64_argument(c,1));return 1;}
    return 0;
}
void win64_path_self_test(void){
    uint32_t saved_error=win64_get_error();uint64_t source=win64_alloc(32,1),destination=win64_alloc(PATH_UNITS*2,1);
    if(!source||!destination)path_stop("self-test allocation");
    const uint16_t path[]={'C',':','\\','a','\\','.','.','\\','b',0},expected[]={'C',':','\\','b',0};
    memcpy(win64_pointer(source,sizeof(path),1),path,sizeof(path));CPU c;memset(&c,0xa5,sizeof(c));c.rcx=destination;c.rdx=source;CPU saved=c;
    win64_set_error(1927);if(!win64_path_call(&c,"PathCanonicalizeW")||c.rax!=1||memcmp(win64_pointer(destination,sizeof(expected),0),expected,sizeof(expected))||win64_get_error()!=1927)path_stop("canonicalization self-test");
    c.rax=saved.rax;if(memcmp(&c,&saved,sizeof(c)))path_stop("CPU/RSP preservation");
    c.rcx=source;if(!win64_path_call(&c,"PathIsRelativeW")||c.rax)path_stop("drive-relative classification");
    saved=c;if(win64_path_call(&c,"UnknownPathFunction")||memcmp(&c,&saved,sizeof(c)))path_stop("unknown import protocol");
    win64_free(destination);win64_free(source);win64_set_error(saved_error);
    fprintf(stderr,"WIN64_PATH_SELF_TEST DOS_UTF16=1 canonicalization=1 relative=1 no_filesystem=1 no_rsp_pop=1 passed\n");
}
void win64_path_chain_self_test(void){
    char rel[]="Engine",abs[]="C:\\Users\\Android\\Saved Games\\Arkane Studios\\Prey",root[260],full[64],disk[]="C:\\";
    uint32_t sector=0;uint64_t stack[16];memset(stack,0,sizeof(stack));memcpy(root,abs,sizeof(abs));
    win64_region_add((uintptr_t)rel,sizeof(rel),0);win64_region_add((uintptr_t)abs,sizeof(abs),0);
    win64_region_add((uintptr_t)root,sizeof(root),1);win64_region_add((uintptr_t)full,sizeof(full),1);
    win64_region_add((uintptr_t)disk,sizeof(disk),0);win64_region_add((uintptr_t)&sector,sizeof(sector),1);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    uint32_t saved=win64_get_error();
    CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)rel;
    if(!win64_dispatch_import(&c,"shlwapi.dll","PathIsRelativeA")||c.rax!=1)path_stop("relative Engine");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)abs;
    if(!win64_dispatch_import(&c,"shlwapi.dll","PathIsRelativeA")||c.rax)path_stop("absolute saved games");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)full;c.rdx=(uintptr_t)rel;c.r8=sizeof(full);
    if(!win64_dispatch_import(&c,"api-ms-win-crt-filesystem-l1-1-0.dll","_fullpath")||c.rax!=(uintptr_t)full||strcmp(full,"C:\\Prey\\Engine"))path_stop("fullpath Engine");
    char spath[]="C:\\Prey\\Binaries\\PreyDll.dll",nodrive[]="PreyDll.dll";
    char sdrive[8],sdir[80],sname[32],sext[8];
    uint64_t sstack[12];memset(sstack,0,sizeof(sstack));
    win64_region_add((uintptr_t)spath,sizeof(spath),0);win64_region_add((uintptr_t)nodrive,sizeof(nodrive),0);
    win64_region_add((uintptr_t)sdrive,sizeof(sdrive),1);win64_region_add((uintptr_t)sdir,sizeof(sdir),1);
    win64_region_add((uintptr_t)sname,sizeof(sname),1);win64_region_add((uintptr_t)sext,sizeof(sext),1);
    win64_region_add((uintptr_t)sstack,sizeof(sstack),1);
    c=(CPU){0};c.rsp=(uintptr_t)&sstack[2];c.rcx=(uintptr_t)spath;c.rdx=(uintptr_t)sdrive;c.r8=(uintptr_t)sdir;c.r9=(uintptr_t)sname;
    memcpy((void *)(uintptr_t)(c.rsp+40),&(uint64_t){(uintptr_t)sext},8);
    if(!win64_dispatch_import(&c,"api-ms-win-crt-filesystem-l1-1-0.dll","_splitpath")||strcmp(sdrive,"C:")||strcmp(sdir,"\\Prey\\Binaries\\")||strcmp(sname,"PreyDll")||strcmp(sext,".dll"))path_stop("splitpath PreyDll");
    memset(sdrive,0x5a,sizeof(sdrive));memset(sext,0x5a,sizeof(sext));
    c=(CPU){0};c.rsp=(uintptr_t)&sstack[2];c.rcx=(uintptr_t)nodrive;c.rdx=(uintptr_t)sdrive;c.r8=(uintptr_t)sdir;c.r9=(uintptr_t)sname;
    memcpy((void *)(uintptr_t)(c.rsp+40),&(uint64_t){0},8);
    if(!win64_dispatch_import(&c,"api-ms-win-crt-filesystem-l1-1-0.dll","_splitpath")||sdrive[0]||strcmp(sdir,"")||strcmp(sname,"PreyDll")||sext[0]==0)path_stop("splitpath null extension");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)root;
    if(!win64_dispatch_import(&c,"shlwapi.dll","PathStripToRootA")||c.rax!=1||strcmp(root,"C:\\"))path_stop("strip saved games");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)disk;c.r8=(uintptr_t)&sector;
    if(!win64_dispatch_import(&c,"kernel32.dll","GetDiskFreeSpaceA")||c.rax!=1||sector<512||(sector&(sector-1)))path_stop("disk sector");
    win64_region_remove((uintptr_t)rel);win64_region_remove((uintptr_t)abs);win64_region_remove((uintptr_t)root);
    win64_region_remove((uintptr_t)full);win64_region_remove((uintptr_t)disk);win64_region_remove((uintptr_t)&sector);win64_region_remove((uintptr_t)stack);
    win64_region_remove((uintptr_t)spath);win64_region_remove((uintptr_t)nodrive);
    win64_region_remove((uintptr_t)sdrive);win64_region_remove((uintptr_t)sdir);
    win64_region_remove((uintptr_t)sname);win64_region_remove((uintptr_t)sext);win64_region_remove((uintptr_t)sstack);
    win64_set_error(saved);
    fprintf(stderr,"PREY_PATH_SELF_TEST relative=1 absolute=0 fullpath=1 split=1 root=C:\\ sector=%u passed\n",sector);
}
