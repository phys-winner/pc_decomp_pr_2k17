/* Bounded SM5 DXBC reflection. Independent format reader, not a compiler.
 * D3D11_SHADER_DESC, signatures, constant buffers, variables, types and
 * resource bindings are read from RDEF/STAT/SHEX/ISGN/OSGN. A called method
 * that is still absent stops by name instead of returning a fabricated object.
 * DXBC checksum uses the private C11 port of AMD's published checksum helper;
 * original license and provenance are in reference/dxbc-checksum.
 */
#include "win64_shader.h"
#include "win64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dxbc_checksum.inc"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static SRWLOCK shader_lock=SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&shader_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&shader_lock)
#else
#include <pthread.h>
static pthread_mutex_t shader_lock=PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&shader_lock)
#define UNLOCK() pthread_mutex_unlock(&shader_lock)
#endif
#define E_INVALIDARG UINT32_C(0x80070057)
#define E_NOINTERFACE UINT32_C(0x80004002)
#define E_FAIL UINT32_C(0x80004005)
#define E_OUTOFMEMORY UINT32_C(0x8007000e)
#define INVALID_DXBC UINT32_C(0x8876086c)
#define FOUR(a,b,c,d) ((uint32_t)(a)|((uint32_t)(b)<<8)|((uint32_t)(c)<<16)|((uint32_t)(d)<<24))
typedef struct {const unsigned char *data;size_t size;} chunk;
typedef struct shader_object {
    uint64_t guest;unsigned refs;unsigned char *bytes;size_t size;
    unsigned char desc[160];chunk input,output,patch,rdef;
    unsigned output_stride;uint16_t target_version;
    struct shader_object *next;
} shader_object;
enum { KIND_CB = 1, KIND_VAR = 2, KIND_TYPE = 3 };
typedef struct child_object {
    uint64_t guest;shader_object *owner;unsigned kind;uint32_t a,b;
    struct child_object *next;
} child_object;
static shader_object *objects;
static child_object *children;
static uint64_t vtable,cb_vtable,var_vtable,type_vtable;
#define CB_BASE UINT64_C(0xe5ea0100)
#define VAR_BASE UINT64_C(0xe5ea0180)
#define TYPE_BASE UINT64_C(0xe5ea0200)
#define CB_SLOTS 3u
#define VAR_SLOTS 4u
#define TYPE_SLOTS 11u
static const unsigned char reflection_iid[16]={0xa1,0x6c,0x53,0x8d,0xca,0x0c,0x56,0x49,0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84};
static const unsigned char unknown_iid[16]={0,0,0,0,0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
static void stop(const char *why){fprintf(stderr,"STOP Win64 shader reflection %s\n",why);fflush(stderr);_Exit(73);}
static uint16_t u16(const void*p){uint16_t v;memcpy(&v,p,2);return v;}
static uint32_t u32(const void*p){uint32_t v;memcpy(&v,p,4);return v;}
static uint64_t u64(const void*p){uint64_t v;memcpy(&v,p,8);return v;}
static void put32(void*p,uint32_t v){memcpy(p,&v,4);}
static void put64(void*p,uint64_t v){memcpy(p,&v,8);}
static int range(size_t n,size_t offset,size_t bytes){return offset<=n&&bytes<=n-offset;}
static const char *string_at(chunk c,uint32_t offset){
    if(offset>=c.size)return NULL;
    return memchr(c.data+offset,0,c.size-offset)?(const char*)c.data+offset:NULL;
}
static int signature(chunk c,unsigned stride){
    if(!c.data||c.size<8)return 0;
    uint32_t count=u32(c.data);if(count>4096||!range(c.size,8,(size_t)count*stride))return 0;
    for(uint32_t i=0;i<count;++i){const unsigned char*p=c.data+8+(size_t)i*stride;
        unsigned name_offset=stride==28?4:0;
        uint32_t name=u32(p+name_offset);
        if(name<8+(size_t)count*stride||!string_at(c,name)||u32(p+name_offset+12)>3)return 0;
    }
    return 1;
}
/* This deliberately accepts the retail's SM5 STAT148 schema only. A valid
 * other compiler schema does not receive a fabricated partial description. */
static int parse(shader_object *o){
    const unsigned char*b=o->bytes;size_t n=o->size;
    if(n<32||memcmp(b,"DXBC",4)||u32(b+20)!=1||u32(b+24)!=n)return 0;
    uint32_t count=u32(b+28);if(count>256||!range(n,32,(size_t)count*4))return 0;
    chunk rdef={0},stat={0},code={0},input={0},output={0},patch={0};
    unsigned output_stride=24;
    for(uint32_t i=0;i<count;++i){uint32_t off=u32(b+32+i*4);
        if(off<32+(size_t)count*4||!range(n,off,8))return 0;
        uint32_t size=u32(b+off+4);if(!range(n,(size_t)off+8,size))return 0;
        for(uint32_t j=0;j<i;++j){uint32_t other=u32(b+32+j*4),other_size=u32(b+other+4);
            if((uint64_t)off<((uint64_t)other+8+other_size)&&(uint64_t)other<((uint64_t)off+8+size))return 0;}
        chunk c={b+off+8,size};chunk *slot=NULL;
        switch(u32(b+off)){
        case FOUR('R','D','E','F'):slot=&rdef;break;
        case FOUR('S','T','A','T'):slot=&stat;break;
        case FOUR('S','H','E','X'):case FOUR('S','H','D','R'):slot=&code;break;
        case FOUR('I','S','G','N'):slot=&input;break;
        case FOUR('O','S','G','N'):slot=&output;output_stride=24;break;
        case FOUR('O','S','G','5'):slot=&output;output_stride=28;break;
        case FOUR('P','C','S','G'):slot=&patch;break;
        case FOUR('I','S','G','1'):case FOUR('O','S','G','1'):case FOUR('P','S','G','1'):
            return 0; /* unsupported precision schema; never succeeds partially */
        default:break;
        }
        if(slot){if(slot->data)return 0;*slot=c;}
    }
    if(!rdef.data||rdef.size<28||!stat.data||stat.size!=148||!code.data||code.size<8||
       code.size%4||u32(code.data+4)!=code.size/4||!signature(input,24)||!signature(output,output_stride)||
       (patch.data&&!signature(patch,24)))return 0;
    uint32_t version=u32(code.data);if((version&0xffff)!=0x50||(version>>16)>5)return 0;
    const char*creator=string_at(rdef,u32(rdef.data+24));if(!creator)return 0;
    /* RDEF table headers must refer to existing complete SM5 records. */
    if(!range(rdef.size,u32(rdef.data+4),(size_t)u32(rdef.data)*24)||
       !range(rdef.size,u32(rdef.data+12),(size_t)u32(rdef.data+8)*32))return 0;
    memset(o->desc,0,sizeof(o->desc));put32(o->desc,version);put64(o->desc+8,(uintptr_t)creator);
    put32(o->desc+16,u32(rdef.data+20));put32(o->desc+20,u32(rdef.data));put32(o->desc+24,u32(rdef.data+8));
    put32(o->desc+28,u32(input.data));put32(o->desc+32,u32(output.data));
    static const unsigned char stat_map[]={0,1,10,2,3,14,15,16,17,18,4,5,6,7,8,9,11,12,13,24,25,23};
    for(unsigned i=0;i<sizeof(stat_map);++i)put32(o->desc+36+i*4,u32(stat.data+stat_map[i]*4));
    put32(o->desc+124,patch.data?u32(patch.data):0);
    for(unsigned i=0;i<8;++i)put32(o->desc+128+i*4,u32(stat.data+(29+i)*4));
    o->input=input;o->output=output;o->patch=patch;o->rdef=rdef;o->output_stride=output_stride;
    o->target_version=(uint16_t)u32(rdef.data+16);return 1;
}
static shader_object **find(uint64_t p){shader_object**s=&objects;while(*s&&(*s)->guest!=p)s=&(*s)->next;return s;}
static void fill_vtable(uint64_t *slot,uint64_t base,unsigned count){
    if(*slot)return;*slot=win64_alloc((size_t)count*8,0);if(!*slot)stop("vtable allocation");
    unsigned char*p=win64_pointer(*slot,(size_t)count*8,1);
    for(unsigned i=0;i<count;++i)put64(p+i*8,base+i*8);
}
static void ensure_vtable(void){
    fill_vtable(&vtable,WIN64_SHADER_SENTINEL_BASE,WIN64_SHADER_SENTINEL_COUNT);
    fill_vtable(&cb_vtable,CB_BASE,CB_SLOTS);
    fill_vtable(&var_vtable,VAR_BASE,VAR_SLOTS);
    fill_vtable(&type_vtable,TYPE_BASE,TYPE_SLOTS);
}
static const char *name_at(chunk c,uint32_t offset){const char *s=string_at(c,offset);return s?s:"";}
/* A zero RDEF offset is fxc's empty name, not a string at the chunk start. */
static const char *named(chunk c,uint32_t offset){return offset?name_at(c,offset):"";}
static unsigned var_stride(const shader_object *o){return o->target_version>=0x500u?40u:24u;}
static unsigned res_stride(const shader_object *o){return o->target_version>=0x501u?40u:32u;}
static int rec_at(chunk c,uint32_t offset,unsigned bytes){return c.data&&range(c.size,offset,bytes);}
static const unsigned char *cb_record(const shader_object *o,uint32_t index){
    if(!o->rdef.data||index>=u32(o->rdef.data))return NULL;
    uint32_t off=u32(o->rdef.data+4)+(uint32_t)index*24u;
    return rec_at(o->rdef,off,24)?o->rdef.data+off:NULL;
}
static const unsigned char *var_record(const shader_object *o,uint32_t cb,uint32_t index,uint32_t *count){
    const unsigned char *rec=cb_record(o,cb);if(!rec)return NULL;
    uint32_t n=u32(rec+4);if(count)*count=n;if(index>=n)return NULL;
    unsigned stride=var_stride(o);
    uint64_t off=(uint64_t)u32(rec+8)+(uint64_t)index*stride;
    if(off>UINT32_MAX||!rec_at(o->rdef,(uint32_t)off,stride))return NULL;
    return o->rdef.data+(uint32_t)off;
}
static void free_children(shader_object *o){
    child_object **p=&children;
    while(*p){if((*p)->owner==o){child_object *dead=*p;*p=dead->next;win64_free(dead->guest);free(dead);}else p=&(*p)->next;}
}
static uint64_t child_intern(shader_object *o,unsigned kind,uint32_t a,uint32_t b){
    uint64_t vt=kind==KIND_CB?cb_vtable:kind==KIND_VAR?var_vtable:type_vtable;
    for(child_object *c=children;c;c=c->next)if(c->owner==o&&c->kind==kind&&c->a==a&&c->b==b)return c->guest;
    child_object *c=calloc(1,sizeof(*c));if(!c)stop("child allocation");
    c->guest=win64_alloc(8,0);if(!c->guest){free(c);stop("child guest");}
    put64(win64_pointer(c->guest,8,1),vt);c->owner=o;c->kind=kind;c->a=a;c->b=b;c->next=children;children=c;return c->guest;
}
static child_object *child_find(uint64_t guest){for(child_object *c=children;c;c=c->next)if(c->guest==guest)return c;return NULL;}
static void write_bind(const shader_object *o,uint32_t index,unsigned char *p){
    unsigned stride=res_stride(o);uint32_t off=u32(o->rdef.data+12)+(uint32_t)index*stride;
    const unsigned char *rec=o->rdef.data+off;
    memset(p,0,40);put64(p,(uintptr_t)named(o->rdef,u32(rec)));
    put32(p+8,u32(rec+4));put32(p+12,u32(rec+20));put32(p+16,u32(rec+24));put32(p+20,u32(rec+28));
    put32(p+24,u32(rec+8));put32(p+28,u32(rec+12));put32(p+32,u32(rec+16));
}
static void write_signature(chunk sig,unsigned stride,uint32_t index,unsigned char *p){
    const unsigned char *entry=sig.data+8+(size_t)index*stride;
    unsigned element=stride==28?4u:0u;const unsigned char *e=entry+element;
    memset(p,0,40);put64(p,(uintptr_t)name_at(sig,u32(e)));
    put32(p+8,u32(e+4));put32(p+12,u32(e+16));put32(p+16,u32(e+8));put32(p+20,u32(e+12));
    p[24]=e[20];p[25]=e[21];if(stride==28)put32(p+28,u32(entry));
}
static int reflect_logged,bind_logged;
static void log_cb(uint32_t index,uint32_t size,uint32_t vars){
    if(reflect_logged>=8)return;++reflect_logged;
    fprintf(stderr,"SHADER_REFLECT cb index=%u size=%u vars=%u\n",index,size,vars);
}
static void log_bind(uint32_t index,uint32_t point,uint32_t count,uint32_t type){
    if(bind_logged>=8)return;++bind_logged;
    fprintf(stderr,"SHADER_REFLECT bind index=%u point=%u count=%u type=%u\n",index,point,count,type);
}
int win64_shader_call(CPU*c,const char*name){
    if(strcmp(name,"D3DReflect"))return 0;
    uint64_t source=win64_argument(c,0),bytes=win64_argument(c,1),iid=win64_argument(c,2),out=win64_argument(c,3);
    if(!iid||!out){c->rax=E_INVALIDARG;return 1;}
    const void*identity=win64_pointer(iid,16,0);void*result=win64_pointer(out,8,1);
    if(memcmp(identity,reflection_iid,16)){c->rax=E_INVALIDARG;return 1;}
    if(!source||bytes<32||bytes>64*1024*1024){c->rax=INVALID_DXBC;return 1;}
    const void*data=win64_pointer(source,(size_t)bytes,0);shader_object*o=calloc(1,sizeof(*o));
    if(!o){c->rax=E_OUTOFMEMORY;return 1;}o->bytes=malloc((size_t)bytes);o->size=(size_t)bytes;
    if(!o->bytes){free(o);c->rax=E_OUTOFMEMORY;return 1;}memcpy(o->bytes,data,(size_t)bytes);
    if(memcmp(o->bytes,"DXBC",4)||u32(o->bytes+20)!=1||u32(o->bytes+24)!=o->size){free(o->bytes);free(o);c->rax=INVALID_DXBC;return 1;}
    uint32_t checksum[4];shader_dxbc_checksum(o->bytes,(uint32_t)o->size,checksum);
    if(memcmp(checksum,o->bytes+4,16)){free(o->bytes);free(o);c->rax=E_FAIL;return 1;}
    if(!parse(o)){free(o->bytes);free(o);c->rax=INVALID_DXBC;return 1;}
    LOCK();ensure_vtable();o->guest=win64_alloc(8,0);if(!o->guest){UNLOCK();free(o->bytes);free(o);c->rax=E_OUTOFMEMORY;return 1;}
    put64(win64_pointer(o->guest,8,1),vtable);win64_region_add((uintptr_t)o->bytes,o->size,0);
    o->refs=1;o->next=objects;objects=o;put64(result,o->guest);UNLOCK();c->rax=0;return 1;
}
int win64_shader_import(CPU*c,const char*dll,const char*name){
    static const char expected[]="d3dcompiler_47.dll";
    for(unsigned i=0;i<sizeof(expected);++i){unsigned a=(unsigned char)dll[i];if(a>='A'&&a<='Z')a+='a'-'A';if(a!=(unsigned char)expected[i])return 0;}
    return win64_shader_call(c,name);
}
/* Bit 31 of a type child's b is the array-element view. GetDesc then reports
 * Elements 0 and keeps the member byte offset in the low bits. Real cbuffer
 * offsets sit far below that bit; a file offset that already has it is rejected. */
#define TYPE_ELEMENT UINT32_C(0x80000000)
static int sentinel_slot(uint64_t target,uint64_t base,unsigned count,unsigned *slot){
    uint64_t span=(uint64_t)count*8u;
    if(target<base||target>=base+span||((target-base)&7u))return 0;
    *slot=(unsigned)((target-base)/8u);return 1;
}
static void stop_method(const char *kind,unsigned slot,const char *name){
    char message[128];
    snprintf(message,sizeof message,"unimplemented actual COM method %s slot%u %s",kind,slot,name);
    stop(message);
}
static const unsigned char *res_record(const shader_object *o,uint32_t index){
    if(!o->rdef.data)return NULL;
    uint32_t n=u32(o->rdef.data+8);if(index>=n)return NULL;
    unsigned stride=res_stride(o);
    uint64_t off=(uint64_t)u32(o->rdef.data+12)+(uint64_t)index*stride;
    if(off>UINT32_MAX||!rec_at(o->rdef,(uint32_t)off,stride))return NULL;
    return o->rdef.data+(uint32_t)off;
}
static int find_cb_name(const shader_object *o,const char *name,uint32_t *index){
    if(!o->rdef.data||!name)return 0;
    uint32_t n=u32(o->rdef.data);
    for(uint32_t i=0;i<n;++i){const unsigned char *rec=cb_record(o,i);if(!rec)return 0;
        if(!strcmp(named(o->rdef,u32(rec)),name)){*index=i;return 1;}}
    return 0;
}
static int find_var_name(const shader_object *o,uint32_t cb,const char *name,uint32_t *index){
    const unsigned char *rec=cb_record(o,cb);if(!rec||!name)return 0;
    uint32_t n=u32(rec+4);
    for(uint32_t i=0;i<n;++i){const unsigned char *v=var_record(o,cb,i,NULL);if(!v)return 0;
        if(!strcmp(named(o->rdef,u32(v)),name)){*index=i;return 1;}}
    return 0;
}
static int find_var_any(const shader_object *o,const char *name,uint32_t *cb,uint32_t *index){
    if(!o->rdef.data||!name)return 0;
    uint32_t n=u32(o->rdef.data);
    for(uint32_t i=0;i<n;++i){uint32_t vi;if(find_var_name(o,i,name,&vi)){*cb=i;*index=vi;return 1;}}
    return 0;
}
static int find_res_name(const shader_object *o,const char *name,uint32_t *index){
    if(!o->rdef.data||!name)return 0;
    uint32_t n=u32(o->rdef.data+8);
    for(uint32_t i=0;i<n;++i){const unsigned char *rec=res_record(o,i);if(!rec)return 0;
        if(!strcmp(named(o->rdef,u32(rec)),name)){*index=i;return 1;}}
    return 0;
}
static const unsigned char *member_at(const shader_object *o,uint32_t type_off,uint32_t index,uint32_t *count){
    if(!rec_at(o->rdef,type_off,16))return NULL;
    const unsigned char *t=o->rdef.data+type_off;uint32_t n=u16(t+10);
    if(count)*count=n;if(index>=n)return NULL;
    uint64_t off=(uint64_t)u32(t+12)+(uint64_t)index*12u;
    if(off>UINT32_MAX||!rec_at(o->rdef,(uint32_t)off,12))return NULL;
    return o->rdef.data+(uint32_t)off;
}
static uint64_t type_child(shader_object *o,uint32_t type_off,uint32_t tag){
    if(!rec_at(o->rdef,type_off,16))return 0;
    return child_intern(o,KIND_TYPE,type_off,tag);
}
/* RDEFCBufferType is 36 bytes on SM5: six u16s, memberOffset, unknown[4], name at +32. */
static void write_type(const shader_object *o,uint32_t type_off,uint32_t tag,unsigned char *p){
    const unsigned char *t=o->rdef.data+type_off;
    memset(p,0,40);
    put32(p+0,u16(t+0));put32(p+4,u16(t+2));put32(p+8,u16(t+4));put32(p+12,u16(t+6));
    put32(p+16,(tag&TYPE_ELEMENT)?0u:(uint32_t)u16(t+8));put32(p+20,u16(t+10));
    put32(p+24,tag&~TYPE_ELEMENT);
    const char *name="";
    if(o->target_version>=0x500&&rec_at(o->rdef,type_off,36)){uint32_t noff=u32(t+32);if(noff)name=name_at(o->rdef,noff);}
    put64(p+32,(uintptr_t)name);
}
static void write_variable(const shader_object *o,const unsigned char *rec,unsigned stride,unsigned char *p){
    memset(p,0,48);put64(p,(uintptr_t)named(o->rdef,u32(rec)));
    put32(p+8,u32(rec+4));put32(p+12,u32(rec+8));put32(p+16,u32(rec+12));
    uint32_t def=u32(rec+20);uint64_t defptr=0;
    if(def&&rec_at(o->rdef,def,1))defptr=(uintptr_t)(o->rdef.data+def);
    put64(p+24,defptr);
    if(stride>=40){put32(p+32,u32(rec+24));put32(p+36,u32(rec+28));put32(p+40,u32(rec+32));put32(p+44,u32(rec+36));}
    else{put32(p+32,0xffffffffu);put32(p+36,0);put32(p+40,0xffffffffu);put32(p+44,0);}
}
static void write_cb(const shader_object *o,const unsigned char *rec,unsigned char *p){
    memset(p,0,24);put64(p,(uintptr_t)named(o->rdef,u32(rec)));
    put32(p+8,u32(rec+20));put32(p+12,u32(rec+4));put32(p+16,u32(rec+12));put32(p+20,u32(rec+16));
}
static void dispatch_type(CPU *c,shader_object *o,child_object *ch,unsigned slot){
    uint64_t arg=win64_argument(c,1);
    if(slot==0){if(!arg||!rec_at(o->rdef,ch->a,16)){c->rax=E_FAIL;return;}
        write_type(o,ch->a,ch->b,win64_pointer(arg,40,1));c->rax=0;
    }else if(slot==1){const unsigned char *m=member_at(o,ch->a,(uint32_t)arg,NULL);
        uint32_t byte_off;if(!m||((byte_off=u32(m+8))&TYPE_ELEMENT)){c->rax=0;return;}
        c->rax=type_child(o,u32(m+4),byte_off);
    }else if(slot==2){const char *name=arg?win64_string_a(arg):NULL;uint32_t n=0;
        if(!name||!rec_at(o->rdef,ch->a,16)){c->rax=0;return;}
        n=u16(o->rdef.data+ch->a+10);
        for(uint32_t i=0;i<n;++i){const unsigned char *m=member_at(o,ch->a,i,NULL);uint32_t byte_off;
            if(!m){c->rax=0;return;}
            if(strcmp(named(o->rdef,u32(m)),name))continue;
            if((byte_off=u32(m+8))&TYPE_ELEMENT){c->rax=0;return;}
            c->rax=type_child(o,u32(m+4),byte_off);return;}
        c->rax=0;
    }else if(slot==3){const unsigned char *m=member_at(o,ch->a,(uint32_t)arg,NULL);
        c->rax=m?(uintptr_t)named(o->rdef,u32(m)):0;
    }else if(slot==5){if(!rec_at(o->rdef,ch->a,16)||(ch->b&TYPE_ELEMENT)||!u16(o->rdef.data+ch->a+8)){c->rax=0;return;}
        c->rax=child_intern(o,KIND_TYPE,ch->a,ch->b|TYPE_ELEMENT);
    }else{static const char *const names[]={"GetDesc","GetMemberTypeByIndex","GetMemberTypeByName","GetMemberTypeName",
        "IsEqual","GetSubType","GetBaseClass","GetNumInterfaces","GetInterfaceByIndex","IsOfType","ImplementsInterface"};
        stop_method("type",slot,slot<11?names[slot]:"unknown");}
}
static void dispatch_var(CPU *c,shader_object *o,child_object *ch,unsigned slot){
    uint64_t arg=win64_argument(c,1);
    const unsigned char *rec=var_record(o,ch->a,ch->b,NULL);
    if(slot==0){if(!arg||!rec){c->rax=E_FAIL;return;}
        write_variable(o,rec,var_stride(o),win64_pointer(arg,48,1));c->rax=0;
    }else if(slot==1){c->rax=rec?type_child(o,u32(rec+16),0):0;
    }else if(slot==2){c->rax=cb_record(o,ch->a)?child_intern(o,KIND_CB,ch->a,0):0;
    }else if(slot==3){c->rax=0xffffffffu;
    }else stop_method("variable",slot,"unknown");
}
static void dispatch_cb(CPU *c,shader_object *o,child_object *ch,unsigned slot){
    uint64_t arg=win64_argument(c,1);
    const unsigned char *rec=cb_record(o,ch->a);
    if(slot==0){if(!arg||!rec){c->rax=E_FAIL;return;}
        write_cb(o,rec,win64_pointer(arg,24,1));c->rax=0;
    }else if(slot==1){c->rax=var_record(o,ch->a,(uint32_t)arg,NULL)?child_intern(o,KIND_VAR,ch->a,(uint32_t)arg):0;
    }else if(slot==2){const char *name=arg?win64_string_a(arg):NULL;uint32_t index=0;
        c->rax=name&&find_var_name(o,ch->a,name,&index)?child_intern(o,KIND_VAR,ch->a,index):0;
    }else stop_method("cbuffer",slot,"unknown");
}
static void dispatch_shader(CPU *c,shader_object **link,shader_object *o,unsigned slot){
    uint64_t arg=win64_argument(c,1),out=win64_argument(c,2),guest=win64_argument(c,0);
    if(slot==0){if(!arg||!out)c->rax=E_INVALIDARG;
        else{void *p=win64_pointer(out,8,1);const void *id=win64_pointer(arg,16,0);
            if(!memcmp(id,reflection_iid,16)||!memcmp(id,unknown_iid,16)){if(o->refs==UINT32_MAX)stop("reference overflow");++o->refs;put64(p,guest);c->rax=0;}
            else{put64(p,0);c->rax=E_NOINTERFACE;}}
    }else if(slot==1){if(o->refs==UINT32_MAX)stop("reference overflow");c->rax=++o->refs;
    }else if(slot==2){c->rax=--o->refs;if(!o->refs){*link=o->next;free_children(o);win64_region_remove((uintptr_t)o->bytes);free(o->bytes);win64_free(o->guest);free(o);}
    }else if(slot==3){if(!arg)c->rax=E_FAIL;
        else{unsigned char *p=win64_pointer(arg,160,1);/* SDK leaves alignment padding unspecified. */memcpy(p,o->desc,4);memcpy(p+8,o->desc+8,152);c->rax=0;}
    }else if(slot==4){const unsigned char *rec=cb_record(o,(uint32_t)arg);
        if(!rec)c->rax=0;else{log_cb((uint32_t)arg,u32(rec+12),u32(rec+4));c->rax=child_intern(o,KIND_CB,(uint32_t)arg,0);}
    }else if(slot==5){const char *name=arg?win64_string_a(arg):NULL;uint32_t index=0;
        c->rax=name&&find_cb_name(o,name,&index)?child_intern(o,KIND_CB,index,0):0;
    }else if(slot==6){uint32_t index=(uint32_t)arg;const unsigned char *rec;
        if(!out||!o->rdef.data||index>=u32(o->rdef.data+8))c->rax=E_INVALIDARG;
        else if(!(rec=res_record(o,index)))c->rax=E_FAIL;
        else{write_bind(o,index,win64_pointer(out,40,1));log_bind(index,u32(rec+20),u32(rec+24),u32(rec+4));c->rax=0;}
    }else if(slot==7){uint32_t index=(uint32_t)arg;
        if(index>=u32(o->input.data)||!out)c->rax=E_INVALIDARG;
        else{const unsigned char *entry=o->input.data+8+(size_t)index*24;unsigned char *p=win64_pointer(out,40,1);
            memset(p,0,40);put64(p,(uintptr_t)string_at(o->input,u32(entry)));put32(p+8,u32(entry+4));
            put32(p+12,u32(entry+16));put32(p+16,u32(entry+8));put32(p+20,u32(entry+12));
            p[24]=entry[20];p[25]=entry[21];c->rax=0;}
    }else if(slot==8){uint32_t index=(uint32_t)arg;
        if(!o->output.data||index>=u32(o->output.data)||!out)c->rax=E_INVALIDARG;
        else{write_signature(o->output,o->output_stride,index,win64_pointer(out,40,1));c->rax=0;}
    }else if(slot==9){uint32_t index=(uint32_t)arg;
        if(!o->patch.data||index>=u32(o->patch.data)||!out)c->rax=E_INVALIDARG;
        else{write_signature(o->patch,24,index,win64_pointer(out,40,1));c->rax=0;}
    }else if(slot==10){const char *name=arg?win64_string_a(arg):NULL;uint32_t cb=0,index=0;
        c->rax=name&&find_var_any(o,name,&cb,&index)?child_intern(o,KIND_VAR,cb,index):0;
    }else if(slot==11){const char *name=arg?win64_string_a(arg):NULL;uint32_t index=0;const unsigned char *rec;
        if(!name||!out)c->rax=E_INVALIDARG;
        else if(!find_res_name(o,name,&index))c->rax=E_INVALIDARG;
        else if(!(rec=res_record(o,index)))c->rax=E_FAIL;
        else{write_bind(o,index,win64_pointer(out,40,1));log_bind(index,u32(rec+20),u32(rec+24),u32(rec+4));c->rax=0;}
    }else{static const char *const names[]={"QueryInterface","AddRef","Release","GetDesc","GetConstantBufferByIndex",
        "GetConstantBufferByName","GetResourceBindingDesc","GetInputParameterDesc","GetOutputParameterDesc",
        "GetPatchConstantParameterDesc","GetVariableByName","GetResourceBindingDescByName","GetMovInstructionCount",
        "GetMovcInstructionCount","GetConversionInstructionCount","GetBitwiseInstructionCount","GetGSInputPrimitive",
        "IsSampleFrequencyShader","GetNumInterfaceSlots","GetMinFeatureLevel","GetThreadGroupSize","GetRequiresFlags"};
        stop_method("shader",slot,slot<22?names[slot]:"unknown");}
}
int win64_shader_dispatch(CPU *c,uint64_t target){
    unsigned slot=0;int which=-1;
    if(sentinel_slot(target,WIN64_SHADER_SENTINEL_BASE,WIN64_SHADER_SENTINEL_COUNT,&slot))which=0;
    else if(sentinel_slot(target,CB_BASE,CB_SLOTS,&slot))which=KIND_CB;
    else if(sentinel_slot(target,VAR_BASE,VAR_SLOTS,&slot))which=KIND_VAR;
    else if(sentinel_slot(target,TYPE_BASE,TYPE_SLOTS,&slot))which=KIND_TYPE;
    if(which<0)return 0;
    uint64_t guest=win64_argument(c,0);
    LOCK();
    if(which==0){shader_object **link=find(guest),*o=*link;if(!o)stop("foreign or released COM identity");
        if(u64(win64_pointer(guest,8,0))!=vtable)stop("changed COM vtable");
        dispatch_shader(c,link,o,slot);
    }else{child_object *ch=child_find(guest);
        uint64_t expect=which==KIND_CB?cb_vtable:which==KIND_VAR?var_vtable:type_vtable;
        if(!ch||ch->kind!=(unsigned)which)stop("foreign or released reflection child");
        if(u64(win64_pointer(guest,8,0))!=expect)stop("changed COM vtable");
        if(which==KIND_CB)dispatch_cb(c,ch->owner,ch,slot);
        else if(which==KIND_VAR)dispatch_var(c,ch->owner,ch,slot);
        else dispatch_type(c,ch->owner,ch,slot);
    }
    UNLOCK();return 1;
}
static uint64_t reflect_call(uint64_t target,uint64_t self,uint64_t a,uint64_t b){
    CPU cpu;memset(&cpu,0,sizeof cpu);cpu.rcx=self;cpu.rdx=a;cpu.r8=b;
    if(!win64_shader_dispatch(&cpu,target))stop("reflection self-test dispatch miss");
    return cpu.rax;
}
void win64_shader_self_test(void){
    /* Full original shader/oracle fixture is external, not an invented shader. */
    CPU c={0},before;uint64_t out=UINT64_C(0x123456789abcdef0);unsigned char iid[16];memcpy(iid,reflection_iid,16);
    win64_region_add((uintptr_t)iid,16,0);win64_region_add((uintptr_t)&out,8,1);
    c.rcx=0;c.rdx=0;c.r8=(uintptr_t)iid;c.r9=(uintptr_t)&out;c.rsp=0x12345678;c.rbx=0xabcdef;c.cf=1;before=c;
    if(!win64_shader_call(&c,"D3DReflect")||c.rax!=INVALID_DXBC||out!=UINT64_C(0x123456789abcdef0))stop("invalid-bytecode self-test");
    c.rax=before.rax;if(memcmp(&c,&before,sizeof(c)))stop("Win64 ABI self-test");
    win64_region_remove((uintptr_t)&out);win64_region_remove((uintptr_t)iid);
    fprintf(stderr,"SHADER reflection bounded self-test PASS (no game rendering claim)\n");
    {
        /* SM5.0 container: one cbuffer, one variable, one member, one texture bind.
         * Checks below call D3DReflect and the vtable sentinels that object publishes. */
        enum { RDEF_SIZE=279, BLOB_SIZE=543, RDEF_FILE=52 };
        unsigned char blob[BLOB_SIZE],iid2[16],sdesc[160],cbdesc[24],vdesc[48],tdesc[40],mdesc[40],bdesc[40];
        unsigned char *rd=blob+RDEF_FILE+8;uint32_t hash[4];uint64_t reflected=0;CPU cpu;CPU span;
        memset(blob,0,sizeof blob);memcpy(blob,"DXBC",4);
        put32(rd+0,1);put32(rd+4,60);put32(rd+8,1);put32(rd+12,84);put32(rd+16,0x500);put32(rd+24,240);
        put32(rd+60,249);put32(rd+64,1);put32(rd+68,116);put32(rd+72,64);
        put32(rd+84,265);put32(rd+88,2);put32(rd+92,5);put32(rd+96,4);put32(rd+100,0xffffffffu);
        put32(rd+104,7);put32(rd+108,1);
        put32(rd+116,258);put32(rd+120,16);put32(rd+124,16);put32(rd+132,156);
        put32(rd+140,0xffffffffu);put32(rd+148,0xffffffffu);
        rd[156]=1;rd[158]=3;rd[160]=1;rd[162]=4;rd[166]=1;put32(rd+168,192);
        put32(rd+192,276);put32(rd+196,204);put32(rd+200,4);
        rd[206]=3;rd[208]=1;rd[210]=1;
        memcpy(rd+240,"fxc-test",9);memcpy(rd+249,"PerFrame",9);memcpy(rd+258,"g_pack",7);
        memcpy(rd+265,"texDiffuse",11);memcpy(rd+276,"m0",3);
        if(memcmp(rd+249,"PerFrame",8)||memcmp(rd+276,"m0",3)||u32(rd+72)!=64||u32(rd+104)!=7)stop("fixture bytes");
        put32(blob+20,1);put32(blob+24,BLOB_SIZE);put32(blob+28,5);
        put32(blob+32,52);put32(blob+36,339);put32(blob+40,495);put32(blob+44,511);put32(blob+48,527);
        memcpy(blob+52,"RDEF",4);put32(blob+56,RDEF_SIZE);
        memcpy(blob+339,"STAT",4);put32(blob+343,148);
        memcpy(blob+495,"SHEX",4);put32(blob+499,8);put32(blob+503,0x50);put32(blob+507,2);
        memcpy(blob+511,"ISGN",4);put32(blob+515,8);
        memcpy(blob+527,"OSGN",4);put32(blob+531,8);
        if(!shader_dxbc_checksum(blob,BLOB_SIZE,hash))stop("fixture checksum");
        memcpy(blob+4,hash,16);
        memcpy(iid2,reflection_iid,16);
        win64_region_add((uintptr_t)blob,BLOB_SIZE,0);win64_region_add((uintptr_t)iid2,16,0);
        win64_region_add((uintptr_t)&reflected,8,1);
        memset(&cpu,0,sizeof cpu);cpu.rcx=(uintptr_t)blob;cpu.rdx=BLOB_SIZE;cpu.r8=(uintptr_t)iid2;cpu.r9=(uintptr_t)&reflected;
        if(!win64_shader_call(&cpu,"D3DReflect")||cpu.rax||!reflected){
            char message[80];snprintf(message,sizeof message,"cbuffer reflect rax=0x%llx",(unsigned long long)cpu.rax);stop(message);}
        memset(&span,0,sizeof span);
        if(win64_shader_dispatch(&span,CB_BASE-8))stop("reflection sentinel span");
        {
            uint64_t svt=u64(win64_pointer(reflected,8,0));
            uint64_t published=u64(win64_pointer(svt+4*8,8,0));
            uint64_t cb,vt,slot0,var,same_var,buffer,type,type_vt,member,member_vt,subtype,mname,same_cb,missing_name,oob,bind_oob,rel;
            uint32_t point,bcount,btype;
            const char *creator,*cb_name,*bname;
            int size_ok,vars_ok,type_ok,bind_ok,member_ok,null_ok,creator_ok,release_ok;
            if(published!=WIN64_SHADER_SENTINEL_BASE+4*8)stop("shader vtable slot4");
            memset(sdesc,0,sizeof sdesc);
            if(reflect_call(WIN64_SHADER_SENTINEL_BASE+3*8,reflected,(uintptr_t)sdesc,0))stop("shader GetDesc");
            cb=reflect_call(published,reflected,0,0);
            if(!cb)stop("cbuffer self-test missing constant buffer");
            vt=u64(win64_pointer(cb,8,0));slot0=u64(win64_pointer(vt,8,0));
            if(slot0!=CB_BASE)stop("cb vtable");
            memset(cbdesc,0,sizeof cbdesc);
            if(reflect_call(CB_BASE,cb,(uintptr_t)cbdesc,0))stop("cbuffer GetDesc");
            var=reflect_call(CB_BASE+8,cb,0,0);
            if(!var)stop("cbuffer self-test missing variable");
            same_var=reflect_call(WIN64_SHADER_SENTINEL_BASE+10*8,reflected,(uintptr_t)"g_pack",0);
            memset(vdesc,0,sizeof vdesc);
            if(reflect_call(VAR_BASE,var,(uintptr_t)vdesc,0))stop("variable GetDesc");
            buffer=reflect_call(VAR_BASE+2*8,var,0,0);
            type=reflect_call(VAR_BASE+8,var,0,0);
            if(!type)stop("cbuffer self-test missing type");
            type_vt=u64(win64_pointer(type,8,0));
            if(u64(win64_pointer(type_vt,8,0))!=TYPE_BASE)stop("type vtable");
            memset(tdesc,0,sizeof tdesc);
            if(reflect_call(TYPE_BASE,type,(uintptr_t)tdesc,0))stop("type GetDesc");
            subtype=reflect_call(TYPE_BASE+5*8,type,0,0);
            member=reflect_call(TYPE_BASE+8,type,0,0);
            if(!member)stop("cbuffer self-test missing member");
            member_vt=u64(win64_pointer(member,8,0));
            memset(mdesc,0,sizeof mdesc);
            if(reflect_call(TYPE_BASE,member,(uintptr_t)mdesc,0))stop("member GetDesc");
            mname=reflect_call(TYPE_BASE+3*8,type,0,0);
            memset(bdesc,0,sizeof bdesc);
            if(reflect_call(WIN64_SHADER_SENTINEL_BASE+6*8,reflected,0,(uintptr_t)bdesc))stop("bind GetDesc");
            point=u32(bdesc+12);bcount=u32(bdesc+16);btype=u32(bdesc+8);
            creator=(const char*)(uintptr_t)u64(sdesc+8);
            cb_name=(const char*)(uintptr_t)u64(cbdesc);
            bname=(const char*)(uintptr_t)u64(bdesc);
            creator_ok=creator&&!strcmp(creator,"fxc-test");
            size_ok=u32(sdesc+20)==1&&u32(cbdesc+16)==64&&u32(cbdesc+12)==1&&cb_name&&!strcmp(cb_name,"PerFrame");
            vars_ok=u32(vdesc+8)==16&&u32(vdesc+12)==16&&same_var==var&&buffer==cb;
            type_ok=u32(tdesc+0)==1&&u32(tdesc+12)==4&&u32(tdesc+20)==1&&subtype==0&&member_vt==type_vt;
            member_ok=u32(mdesc+24)==4&&u32(mdesc+12)==1&&u32(mdesc+0)==0&&mname&&!strcmp((const char*)(uintptr_t)mname,"m0");
            bind_oob=reflect_call(WIN64_SHADER_SENTINEL_BASE+6*8,reflected,5,(uintptr_t)bdesc);
            oob=reflect_call(WIN64_SHADER_SENTINEL_BASE+4*8,reflected,5,0);
            same_cb=reflect_call(WIN64_SHADER_SENTINEL_BASE+5*8,reflected,(uintptr_t)"PerFrame",0);
            missing_name=reflect_call(WIN64_SHADER_SENTINEL_BASE+5*8,reflected,(uintptr_t)"MissingCb",0);
            bind_ok=u32(sdesc+24)==1&&point==7&&bcount==1&&btype==2&&bname&&!strcmp(bname,"texDiffuse")&&bind_oob==E_INVALIDARG;
            null_ok=oob==0&&same_cb==cb&&missing_name==0&&slot0==CB_BASE;
            rel=reflect_call(WIN64_SHADER_SENTINEL_BASE+2*8,reflected,0,0);
            release_ok=rel==0;
            if(!(size_ok&&vars_ok&&type_ok&&bind_ok&&member_ok&&null_ok&&creator_ok&&release_ok)){
                char message[256];
                snprintf(message,sizeof message,
                    "cbuffer self-test size=%d vars=%d type=%d bind=%d member=%d null=%d creator=%d release=%d cbsize=%u start=%u cls=%u cols=%u point=%u off=%u",
                    size_ok,vars_ok,type_ok,bind_ok,member_ok,null_ok,creator_ok,release_ok,
                    u32(cbdesc+16),u32(vdesc+8),u32(tdesc+0),u32(tdesc+12),point,u32(mdesc+24));
                stop(message);
            }
        }
        win64_region_remove((uintptr_t)&reflected);win64_region_remove((uintptr_t)iid2);win64_region_remove((uintptr_t)blob);
        fprintf(stderr,"PREY_SHADER_CB_SELF_TEST size=1 vars=1 type=1 bind=1 member=1 null=1 passed\n");
    }
}
