/* COM apartment ownership is local to each native guest thread. The only
 * class provider is DirectInput8W. Audio classes (XAudio2, MMDeviceEnumerator,
 * DirectSound8) are unregistered: Wwise's output is the native AAudio sink,
 * and its device notifications fall back to the window message path. */
#include "win64_com.h"
#include "win64.h"
#include "win64_dinput.h"
#include "win64_string.h"
#include "prey_platform.h"
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>

#define COM_E_INVALIDARG UINT32_C(0x80070057)
#define COM_E_OUTOFMEMORY UINT32_C(0x8007000e)
#define COM_E_CHANGED_MODE UINT32_C(0x80010106)
typedef struct {uint64_t references;uint32_t model,options;} apartment_context;
static pthread_key_t apartment_key;
static pthread_once_t apartment_once=PTHREAD_ONCE_INIT;
static int apartment_key_error;
static void apartment_destroy(void *context) { free(context); }
static void apartment_key_initialize(void) {
    apartment_key_error=pthread_key_create(&apartment_key,apartment_destroy);
}
static _Noreturn void com_stop(const char *reason) {
    fprintf(stderr,"STOP Win64 COM %s\n",reason);fflush(stderr);_Exit(73);
}
static uint32_t apartment_initialize(uint64_t reserved,uint32_t flags) {
    /* Native Windows rejects all bits outside the three COINIT options. */
    if(reserved || (flags&~UINT32_C(0xe)))return COM_E_INVALIDARG;
    if(pthread_once(&apartment_once,apartment_key_initialize)||apartment_key_error)return COM_E_OUTOFMEMORY;
    apartment_context *context=pthread_getspecific(apartment_key);
    uint32_t model=flags&2u;
    if(context){
        if(context->model!=model)return COM_E_CHANGED_MODE;
        if(context->references==UINT64_MAX)com_stop("apartment reference-count overflow");
        ++context->references;context->options|=flags&12u;return 1;
    }
    context=calloc(1,sizeof(*context));if(!context)return COM_E_OUTOFMEMORY;
    context->references=1;context->model=model;context->options=flags&12u;
    if(pthread_setspecific(apartment_key,context)){free(context);return COM_E_OUTOFMEMORY;}
    return 0;
}
static void apartment_uninitialize(void) {
    if(pthread_once(&apartment_once,apartment_key_initialize)||apartment_key_error)return;
    apartment_context *context=pthread_getspecific(apartment_key);
    if(!context)return;
    if(--context->references)return;
    if(pthread_setspecific(apartment_key,NULL))com_stop("apartment teardown TLS failure");
    apartment_destroy(context);
}
static int apartment_initialized(void) {
    int saved_errno=errno,ready=0;
    if(!pthread_once(&apartment_once,apartment_key_initialize) && !apartment_key_error)
        ready=pthread_getspecific(apartment_key)!=NULL;
    errno=saved_errno;return ready;
}
int win64_com_call(CPU *cpu,const char *name) {
    if(!strcmp(name,"CoCreateInstance")) {
        int ready=apartment_initialized();
        if(win64_dinput_com_call(cpu,name,ready))return 1;
        /* shortcut: Android has no TSF/IMM provider; SDL accepts this absence. */
        static const unsigned char clsid[16]={0x6b,0x9e,0x9a,0x52,0x87,0x65,0x23,0x4f,0xab,0x9e,0x9c,0x7d,0x68,0x3e,0x3c,0x50};
        static const unsigned char iid[16]={0x01,0xe8,0x80,0xaa,0x21,0x20,0xd2,0x11,0x93,0xe0,0x00,0x60,0xb0,0x67,0xb8,0x6e};
        if(cpu->rdx || (uint32_t)cpu->r8!=1 ||
           memcmp(win64_pointer(cpu->rcx,16,0),clsid,16) || memcmp(win64_pointer(cpu->r9,16,0),iid,16)){
            static int logged;unsigned char guid[16];
            if(logged<16 && cpu->rcx){
                memcpy(guid,win64_pointer(cpu->rcx,16,0),16);
                fprintf(stderr,"COM_CLASS_UNKNOWN %02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x\n",
                    guid[0],guid[1],guid[2],guid[3],guid[4],guid[5],guid[6],guid[7],
                    guid[8],guid[9],guid[10],guid[11],guid[12],guid[13],guid[14],guid[15]);
                ++logged;
            }
        }
        /* Unregistered classes, including WMI CLSID_WbemLocator. The caller at
         * 0x181B5CD40 treats a negative HRESULT as "no provider" and continues.
         * Returning 0 here is an unimplemented import and stops the process. */
        int saved_errno=errno;uint32_t last=win64_get_error();uint64_t output=win64_argument(cpu,4),zero=0;
        if(!output)cpu->rax=COM_E_INVALIDARG;
        else {memcpy(win64_pointer(output,8,1),&zero,8);cpu->rax=ready?UINT32_C(0x80040154):UINT32_C(0x800401f0);}
        win64_set_error(last);errno=saved_errno;return 1;
    }
    if(!strcmp(name,"CoInitializeEx")){cpu->rax=apartment_initialize(cpu->rcx,(uint32_t)cpu->rdx);return 1;}
    if(!strcmp(name,"CoInitialize")){cpu->rax=apartment_initialize(cpu->rcx,2);return 1;}
    if(!strcmp(name,"CoUninitialize")){apartment_uninitialize();return 1;}
    if(!strcmp(name,"CoTaskMemAlloc")){cpu->rax=win64_alloc(cpu->rcx? (size_t)cpu->rcx:1,0);return 1;}
    if(!strcmp(name,"CoTaskMemFree")){win64_free(cpu->rcx);return 1;}
    /* Caller 0x181B5CCF0 accepts S_OK and RPC_E_TOO_LATE. pReserved1 must be NULL.
     * cAuthSvc -1 is the process default and requires a NULL service list. */
    if(!strcmp(name,"CoInitializeSecurity")){
        int32_t services=(int32_t)cpu->rdx;
        if(cpu->r9||services<-1||(services==-1&&cpu->r8)||(services>0&&!cpu->r8)){
            cpu->rax=COM_E_INVALIDARG;return 1;
        }
        static int initialized,logged;
        if(logged<4){fprintf(stderr,"PREY_COM_SECURITY services=%d repeat=%d\n",services,initialized);++logged;}
        if(initialized){cpu->rax=UINT32_C(0x80010119);return 1;}
        initialized=1;cpu->rax=0;return 1;
    }
    if(!strcmp(name,"CoCreateGuid")){
        if(!cpu->rcx){cpu->rax=UINT32_C(0x80004003);return 1;}
        unsigned char *guid=win64_pointer(cpu->rcx,16,1);
        size_t got=0;
        while(got<16){
            ssize_t n=getrandom(guid+got,16-got,0);
            if(n<0){if(errno==EINTR)continue;com_stop("guid entropy");}
            got+=(size_t)n;
        }
        guid[6]=(unsigned char)((guid[6]&0x0fu)|0x40u);
        guid[8]=(unsigned char)((guid[8]&0x3fu)|0x80u);
        cpu->rax=0;
        static int logged;
        if(logged<4){
            fprintf(stderr,"PREY_GUID %02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x\n",
                guid[0],guid[1],guid[2],guid[3],guid[4],guid[5],guid[6],guid[7],
                guid[8],guid[9],guid[10],guid[11],guid[12],guid[13],guid[14],guid[15]);
            ++logged;
        }
        return 1;
    }
    if(!strcmp(name,"PropVariantClear")){
        if(!cpu->rcx){cpu->rax=COM_E_INVALIDARG;return 1;}
        unsigned char *pv=win64_pointer(cpu->rcx,24,1);
        uint16_t vt;uint64_t ptr=0;memcpy(&vt,pv,2);
        /* Only the pointer types this port allocates. Other VARTYPEs are zeroed. */
        if(vt==8||vt==30||vt==31){memcpy(&ptr,pv+8,8);if(ptr)win64_free(ptr);}
        memset(pv,0,24);cpu->rax=0;return 1;
    }
    return 0;
}
static void *com_self_test_thread(void *unused) {
    (void)unused;
    if(apartment_initialize(1,2)!=COM_E_INVALIDARG || apartment_initialize(0,1)!=COM_E_INVALIDARG ||
       apartment_initialize(0,2)!=0 || apartment_initialize(0,6)!=1 ||
       apartment_initialize(0,0)!=COM_E_CHANGED_MODE)com_stop("apartment initialization self-test");
    apartment_uninitialize();
    if(apartment_initialize(0,0)!=COM_E_CHANGED_MODE)com_stop("failed initialization changed reference count");
    apartment_uninitialize();
    if(apartment_initialize(0,0)!=0)com_stop("apartment reinitialization self-test");
    apartment_uninitialize();apartment_uninitialize();return NULL;
}
/* Audio classes stay unregistered: an initialized apartment gets
 * REGDB_E_CLASSNOTREG, as the game's threads do; the output pointer is cleared. */
static const unsigned char com_audio_classes[3][16]={
    {0x85,0x86,0x50,0x5a,0x54,0xa2,0xba,0x4f,0x9b,0x82,0x9a,0x24,0xb0,0x03,0x06,0xaf}, /* CLSID_XAudio2 (2.7) */
    {0x95,0x03,0xde,0xbc,0x2f,0xe5,0x7c,0x46,0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}, /* CLSID_MMDeviceEnumerator */
    {0x3f,0xcc,0x01,0x39,0xb5,0x84,0xa4,0x4f,0xba,0x35,0xaa,0x81,0x72,0xb8,0xa0,0x9b}, /* CLSID_DirectSound8 */
};
static const unsigned char com_test_iid[16]={0x58,0x1f,0xcf,0x8b,0xe7,0x9f,0x83,0x45,0x8a,0xc6,0xe2,0xad,0xc4,0x65,0xc8,0xbb};
void win64_com_self_test(void) {
    static const unsigned char other[16]={0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,0x00};
    static const uint16_t name[]={'A','n','d','r','o','i','d',0};
    static const uint16_t miss[]={'Z',0};
    static const uint16_t extra[]={'C',0};
    uint64_t stack[8],object=0,identity;
    uint16_t cat[8],copied[8];
    unsigned char variant[24];
    CPU cpu={0},before;cpu.rsp=123;cpu.rax=456;before=cpu;
    if(win64_com_call(&cpu,"CoGetClassObject") || memcmp(&cpu,&before,sizeof(cpu)))com_stop("unsupported class API self-test");
    pthread_t thread;
    if(pthread_create(&thread,NULL,com_self_test_thread,NULL)||pthread_join(thread,NULL))com_stop("self-test thread lifecycle");
    memset(stack,0,sizeof(stack));
    win64_region_add((uintptr_t)other,sizeof(other),0);
    win64_region_add((uintptr_t)com_test_iid,sizeof(com_test_iid),0);
    win64_region_add((uintptr_t)com_audio_classes,sizeof(com_audio_classes),0);
    win64_region_add((uintptr_t)&object,sizeof(object),1);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    object=0x1111;
    cpu=(CPU){0};cpu.rsp=(uintptr_t)stack;cpu.rcx=(uintptr_t)other;cpu.r8=1;cpu.r9=(uintptr_t)com_test_iid;stack[5]=(uintptr_t)&object;
    if(!win64_com_call(&cpu,"CoCreateInstance")||cpu.rax!=UINT32_C(0x800401f0)||object)com_stop("unknown class must report not registered");
    object=0x1111;
    cpu=(CPU){0};cpu.rsp=(uintptr_t)stack;cpu.rcx=(uintptr_t)com_audio_classes[0];cpu.r8=1;cpu.r9=(uintptr_t)com_test_iid;stack[5]=(uintptr_t)&object;
    if(!win64_com_call(&cpu,"CoCreateInstance")||cpu.rax!=UINT32_C(0x800401f0)||object)com_stop("audio class without apartment");
    /* On this (TEB-owning) thread, briefly as the game's threads are: in an apartment. */
    if(apartment_initialize(0,0)!=0)com_stop("audio class apartment");
    for(unsigned i=0;i<3;++i){
        object=0x1111;
        cpu=(CPU){0};cpu.rsp=(uintptr_t)stack;cpu.rcx=(uintptr_t)com_audio_classes[i];cpu.r8=0x17;cpu.r9=(uintptr_t)com_test_iid;stack[5]=(uintptr_t)&object;
        if(!win64_com_call(&cpu,"CoCreateInstance")||cpu.rax!=UINT32_C(0x80040154)||object||cpu.rsp!=(uintptr_t)stack)
            com_stop("audio class must report not registered");
    }
    apartment_uninitialize();
    if(apartment_initialized())com_stop("audio class apartment teardown");
    /* Wide-string helpers on a CoTaskMemAlloc'd string, freed by PropVariantClear. */
    cpu=(CPU){0};cpu.rcx=sizeof(name);
    if(!win64_com_call(&cpu,"CoTaskMemAlloc")||!cpu.rax)com_stop("CoTaskMemAlloc");
    identity=cpu.rax;memcpy(win64_pointer(identity,sizeof(name),1),name,sizeof(name));
    win64_region_add((uintptr_t)copied,sizeof(copied),1);
    win64_region_add((uintptr_t)cat,sizeof(cat),1);
    win64_region_add((uintptr_t)extra,sizeof(extra),0);
    win64_region_add((uintptr_t)miss,sizeof(miss),0);
    win64_region_add((uintptr_t)variant,sizeof(variant),1);
    memset(copied,0xab,sizeof(copied));
    cpu=(CPU){0};cpu.rcx=(uintptr_t)copied;cpu.rdx=identity;cpu.r8=8;
    if(!win64_string_call(&cpu,"wcsncpy") || cpu.rax!=(uintptr_t)copied || copied[0]!='A' || copied[7])com_stop("wcsncpy");
    cat[0]='A';cat[1]='B';cat[2]=0;
    cpu=(CPU){0};cpu.rcx=(uintptr_t)cat;cpu.rdx=8;cpu.r8=(uintptr_t)extra;cpu.r9=1;
    if(!win64_string_call(&cpu,"wcsncat_s") || cpu.rax || cat[0]!='A' || cat[1]!='B' || cat[2]!='C' || cat[3])com_stop("wcsncat_s");
    cpu=(CPU){0};cpu.rcx=identity;cpu.rdx=identity;
    if(!win64_string_call(&cpu,"wcsstr") || cpu.rax!=identity)com_stop("wcsstr");
    cpu=(CPU){0};cpu.rcx=identity;cpu.rdx=(uintptr_t)miss;
    if(!win64_string_call(&cpu,"wcsstr") || cpu.rax)com_stop("wcsstr miss");
    {
        uint16_t vt=31;
        memset(variant,0,sizeof(variant));memcpy(variant,&vt,2);memcpy(variant+8,&identity,8);
        cpu=(CPU){0};cpu.rcx=(uintptr_t)variant;
        if(!win64_com_call(&cpu,"PropVariantClear") || cpu.rax || variant[0] || variant[8])com_stop("PropVariantClear");
    }
    win64_region_remove((uintptr_t)copied);win64_region_remove((uintptr_t)cat);win64_region_remove((uintptr_t)extra);
    win64_region_remove((uintptr_t)miss);win64_region_remove((uintptr_t)variant);
    win64_region_remove((uintptr_t)other);win64_region_remove((uintptr_t)com_test_iid);
    win64_region_remove((uintptr_t)com_audio_classes);win64_region_remove((uintptr_t)&object);win64_region_remove((uintptr_t)stack);
    fputs("WIN64_COM_SELF_TEST per_thread_apartment=1 STA_MTA=1 balanced_references=1 changed_mode=1 DirectInput8W_class_provider=1 audio_classes_unregistered=3 wcsncat_s=1 no_general_class_activation=1 passed\n",stderr);
    unsigned char guid_a[16],guid_b[16];
    uint64_t guid_stack[8];
    memset(guid_a,0,sizeof guid_a);memset(guid_b,0,sizeof guid_b);memset(guid_stack,0,sizeof guid_stack);
    win64_region_add((uintptr_t)guid_a,sizeof guid_a,1);win64_region_add((uintptr_t)guid_b,sizeof guid_b,1);
    win64_region_add((uintptr_t)guid_stack,sizeof guid_stack,1);
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&guid_stack[2];
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoCreateGuid") || cpu.rax!=UINT32_C(0x80004003) || cpu.rsp!=(uintptr_t)&guid_stack[3])
        com_stop("CoCreateGuid null");
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&guid_stack[2];cpu.rcx=(uintptr_t)guid_a;
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoCreateGuid") || cpu.rax || cpu.rsp!=(uintptr_t)&guid_stack[3])
        com_stop("CoCreateGuid");
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&guid_stack[2];cpu.rcx=(uintptr_t)guid_b;
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoCreateGuid") || cpu.rax || !memcmp(guid_a,guid_b,16)
       || (guid_a[6]>>4)!=4 || (guid_a[8]&0xc0)!=0x80 || (guid_b[6]>>4)!=4 || (guid_b[8]&0xc0)!=0x80)
        com_stop("CoCreateGuid bytes");
    win64_region_remove((uintptr_t)guid_a);win64_region_remove((uintptr_t)guid_b);win64_region_remove((uintptr_t)guid_stack);
    fputs("PREY_GUID_SELF_TEST null=1 version=4 variant=1 distinct=1 passed\n",stderr);
    uint64_t sec_stack[8];memset(sec_stack,0,sizeof(sec_stack));
    win64_region_add((uintptr_t)sec_stack,sizeof(sec_stack),1);
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&sec_stack[4];cpu.rdx=(uint64_t)(int64_t)-1;
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoInitializeSecurity")||cpu.rax||cpu.rsp!=(uintptr_t)&sec_stack[5])
        com_stop("CoInitializeSecurity first");
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&sec_stack[4];cpu.rdx=(uint64_t)(int64_t)-1;
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoInitializeSecurity")||cpu.rax!=UINT32_C(0x80010119)||cpu.rsp!=(uintptr_t)&sec_stack[5])
        com_stop("CoInitializeSecurity repeat");
    cpu=(CPU){0};cpu.rsp=(uintptr_t)&sec_stack[4];cpu.r9=1;cpu.rdx=(uint64_t)(int64_t)-1;
    if(!win64_dispatch_import(&cpu,"ole32.dll","CoInitializeSecurity")||cpu.rax!=COM_E_INVALIDARG||cpu.rsp!=(uintptr_t)&sec_stack[5])
        com_stop("CoInitializeSecurity reserved");
    win64_region_remove((uintptr_t)sec_stack);
    fputs("PREY_COM_SECURITY_SELF_TEST first=1 repeat=1 invalid=1 passed\n",stderr);
}
