/* Keyboard and system-mouse adapter for the original DirectInput8A consumer.
 * HWND/focus and physical key state come from the sole Android event pump.
 * The mouse reports an idle DIMOUSESTATE2 until a later poll needs deltas. */
#include "win64_dinput.h"
#include "win64.h"
#include "win64_window.h"
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DI_S_OK UINT32_C(0)
#define DI_S_FALSE UINT32_C(1)
#define DI_INVALID UINT32_C(0x80070057)
#define DI_POINTER UINT32_C(0x80004003)
#define DI_HANDLE UINT32_C(0x80070006)
#define DI_NO_INTERFACE UINT32_C(0x80004002)
#define DI_UNSUPPORTED UINT32_C(0x80004001)
#define DI_NO_AGGREGATION UINT32_C(0x80040110)
#define DI_OUT_OF_MEMORY UINT32_C(0x8007000e)
#define DI_NOT_INITIALIZED UINT32_C(0x80070015)
#define DI_OTHER_APP UINT32_C(0x80070005)
#define DI_ACQUIRED UINT32_C(0x800700aa)
#define DI_NOT_ACQUIRED UINT32_C(0x8007000c)
#define DI_INPUT_LOST UINT32_C(0x8007001e)
#define DI_DEVICE_NOT_REGISTERED UINT32_C(0x80040154)
#define OBJECT_LIMIT 256
#define ROOT_SLOTS 11
#define DEVICE_SLOTS 32
#define DEVICE_BASE (WIN64_DINPUT_SENTINEL_BASE+UINT64_C(0x100))

typedef struct {uint32_t size,object_size,flags,data_bytes,objects,pad;uint64_t description;} data_format;
typedef struct {uint64_t guid;uint32_t offset,type,flags,pad;} object_format;
_Static_assert(sizeof(data_format)==32 && sizeof(object_format)==24,"Win64 DirectInput data formats");
static const uint8_t iid_unknown[16]={0,0,0,0,0,0,0,0,0xc0,0,0,0,0,0,0,0x46};
static const uint8_t iid_input8a[16]={0x30,0x80,0x79,0xbf,0x3a,0x48,0xa2,0x4d,0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0};
static const uint8_t iid_device8a[16]={0x80,0x10,0xd4,0x54,0x15,0xdc,0x33,0x48,0xa4,0x1b,0x74,0x8f,0x73,0xa3,0x81,0x79};
static const uint8_t iid_input8w[16]={0x31,0x80,0x79,0xbf,0x3a,0x48,0xa2,0x4d,0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0};
static const uint8_t clsid_input8[16]={0xe4,0x09,0xe6,0x25,0x59,0xb2,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_keyboard[16]={0x61,0x2b,0x1d,0x6f,0xa0,0xd5,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_key[16]={0x20,0x82,0x72,0x55,0x3c,0xd3,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_sysmouse[16]={0x60,0x2b,0x1d,0x6f,0xa0,0xd5,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_xaxis[16]={0xe0,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_yaxis[16]={0xe1,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_zaxis[16]={0xe2,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
static const uint8_t guid_button[16]={0xf0,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
typedef struct {uint64_t guest,hwnd;uint32_t refs,kind,cooperative,buffer_size,axis_mode,read_seq;int formatted,acquired,wide,initialized,mouse;} input_object;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once=PTHREAD_ONCE_INIT;
static uint64_t root_vtable[ROOT_SLOTS],device_vtable[DEVICE_SLOTS];
static input_object objects[OBJECT_LIMIT];static unsigned object_count;

static _Noreturn void stop(const char *message,int status) {
    const char *parts[]={"STOP Win64 DirectInput ",message,"\n"};
    for(unsigned i=0;i<3;++i){const char *p=parts[i];size_t n=strlen(p);while(n){ssize_t done=write(2,p,n);if(done<0&&errno==EINTR)continue;if(done<=0)break;p+=done;n-=(size_t)done;}}
    _Exit(status);
}
static void initialize(void) {
    for(unsigned i=0;i<ROOT_SLOTS;++i)root_vtable[i]=WIN64_DINPUT_SENTINEL_BASE+i*8;
    for(unsigned i=0;i<DEVICE_SLOTS;++i)device_vtable[i]=DEVICE_BASE+i*8;
    win64_region_add((uintptr_t)root_vtable,sizeof(root_vtable),0);
    win64_region_add((uintptr_t)device_vtable,sizeof(device_vtable),0);
}
static void initialized(void) {if(pthread_once(&once,initialize))stop("initialization",73);}
static input_object *find_object(uint64_t address,unsigned kind) {
    for(unsigned i=0;i<object_count;++i)if(objects[i].guest==address && objects[i].refs && objects[i].kind==kind)return &objects[i];
    stop("invalid or released interface",73);
}
static uint64_t make_object(unsigned kind) {
    if(object_count==OBJECT_LIMIT)return 0;
    uint64_t guest=win64_alloc(8,1);if(!guest)return 0;
    uint64_t table=(uintptr_t)(kind==1?root_vtable:device_vtable);
    memcpy(win64_pointer(guest,8,1),&table,8);
    /* Keep a process-lifetime tombstone, so a released COM address cannot be
     * recycled into an unrelated live interface. No native fd/FILE is exposed. */
    win64_region_add(guest,8,0);
    objects[object_count++]=(input_object){.guest=guest,.refs=1,.kind=kind,.initialized=kind==1};return guest;
}
static void write_pointer(uint64_t address,uint64_t value) {memcpy(win64_pointer(address,8,1),&value,8);}
static int guid_equal(uint64_t address,const uint8_t expected[16]) {return !memcmp(win64_pointer(address,16,0),expected,16);}
static uint32_t create_input(CPU *cpu) {
    uint64_t output=win64_argument(cpu,3),outer=win64_argument(cpu,4);
    uint64_t hinst=win64_argument(cpu,0),image=win64_process_image();
    uint32_t version=(uint32_t)win64_argument(cpu,1),result;
    if(!output)result=DI_POINTER;
    else {
        write_pointer(output,0);
        if(outer)result=DI_NO_AGGREGATION;
        /* GetModuleHandle(NULL) is the mapped process image, not a fixed exe base. */
        else if(!image || hinst!=image)result=DI_INVALID;
        else if(!guid_equal(win64_argument(cpu,2),iid_input8a))result=DI_NO_INTERFACE;
        else if(!version)result=DI_NOT_INITIALIZED;
        else if(version<0x800)result=UINT32_C(0x80070481);
        else if(version>0x800)result=UINT32_C(0x8007047e);
        else {
            pthread_mutex_lock(&mutex);uint64_t object=make_object(1);pthread_mutex_unlock(&mutex);
            if(!object)result=DI_OUT_OF_MEMORY;else{write_pointer(output,object);result=DI_S_OK;}
        }
    }
    static int logged;
    if(logged<8){fprintf(stderr,"PREY_DINPUT create hinst=0x%" PRIx64 " image=0x%" PRIx64 " version=0x%x result=0x%x\n",hinst,image,version,result);++logged;}
    return result;
}
static uint32_t query_interface(CPU *cpu,input_object *object) {
    uint64_t output=win64_argument(cpu,2);if(!output)return DI_POINTER;write_pointer(output,0);
    uint64_t iid=win64_argument(cpu,1);
    if(!guid_equal(iid,iid_unknown) && !guid_equal(iid,object->kind==1?(object->wide?iid_input8w:iid_input8a):iid_device8a))return DI_NO_INTERFACE;
    if(object->refs==UINT32_MAX)stop("reference overflow",73);++object->refs;write_pointer(output,object->guest);return DI_S_OK;
}
static uint32_t format_keyboard(input_object *object,uint64_t address) {
    if(object->acquired)return DI_ACQUIRED;
    if(!address)return DI_POINTER;data_format format;memcpy(&format,win64_pointer(address,sizeof(format),0),sizeof(format));
    if(format.size!=32 || format.object_size!=24)return DI_INVALID;
    if(!format.description && format.objects)return DI_POINTER;
    if(format.data_bytes<256 && format.objects==256)return DI_INVALID;
    /* shortcut: the proved original c_dfDIKeyboard layout is the supported
     * format. Mouse, reordered/custom objects and buffered data need their own
     * contracts before any successful availability claim. */
    if(format.flags!=2 || format.data_bytes!=256 || format.objects!=256)return DI_UNSUPPORTED;
    for(unsigned i=0;i<256;++i) {
        if(format.description>UINT64_MAX-(uint64_t)i*24)stop("format object overflow",73);
        object_format key;memcpy(&key,win64_pointer(format.description+(uint64_t)i*24,24,0),24);
        if(key.offset!=i || key.type!=(UINT32_C(0x8000000c)|(i<<8)) || key.flags || !guid_equal(key.guid,guid_key))return DI_UNSUPPORTED;
    }
    object->formatted=1;return DI_S_OK;
}
/* c_dfDIMouse2: three axes then eight buttons, data size 20. Buttons 0 and 1
 * are required; the wheel and the other buttons are optional. */
static uint32_t format_mouse(input_object *object,uint64_t address) {
    if(object->acquired)return DI_ACQUIRED;
    if(!address)return DI_POINTER;data_format format;memcpy(&format,win64_pointer(address,sizeof(format),0),sizeof(format));
    if(format.size!=32 || format.object_size!=24 || format.flags!=2 || format.data_bytes!=20 || format.objects!=11 || !format.description)return DI_UNSUPPORTED;
    static const uint32_t types[11]={UINT32_C(0x00FFFF03),UINT32_C(0x00FFFF03),UINT32_C(0x80FFFF03),UINT32_C(0x00FFFF0C),UINT32_C(0x00FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C)};
    static const uint32_t offsets[11]={0,4,8,12,13,14,15,16,17,18,19};
    static const uint8_t *axes[3]={guid_xaxis,guid_yaxis,guid_zaxis};
    for(unsigned i=0;i<11;++i) {
        object_format item;memcpy(&item,win64_pointer(format.description+(uint64_t)i*24,24,0),24);
        if(item.offset!=offsets[i] || item.type!=types[i] || item.flags)return DI_UNSUPPORTED;
        if(i<3){if(!item.guid || !guid_equal(item.guid,axes[i]))return DI_UNSUPPORTED;}
        else if(item.guid)return DI_UNSUPPORTED;
    }
    object->formatted=1;return DI_S_OK;
}
static int snapshot(input_object *object,uint8_t keys[256]) {
    return win64_window_input_snapshot(object->hwnd,keys);
}
static void write_object_name(char *dst,size_t cap,int mouse,unsigned ofs) {
    const char *name=NULL;char tmp[32];
    if(mouse) {
        if(ofs==0)name="X Axis";
        else if(ofs==4)name="Y Axis";
        else if(ofs==8)name="Z Axis";
        else if(ofs>=12 && ofs<=19){snprintf(tmp,sizeof tmp,"Button %u",ofs-12);name=tmp;}
    } else {
        static const unsigned letters[]={
            0x1E,'A',0x30,'B',0x2E,'C',0x20,'D',0x12,'E',0x21,'F',0x22,'G',0x23,'H',
            0x17,'I',0x24,'J',0x25,'K',0x26,'L',0x32,'M',0x31,'N',0x18,'O',0x19,'P',
            0x10,'Q',0x13,'R',0x1F,'S',0x14,'T',0x16,'U',0x2F,'V',0x11,'W',0x2D,'X',
            0x15,'Y',0x2C,'Z'
        };
        switch(ofs) {
        case 0x01: name="Escape"; break;
        case 0x0E: name="Backspace"; break;
        case 0x0F: name="Tab"; break;
        case 0x1C: name="Enter"; break;
        case 0x1D: name="Left Ctrl"; break;
        case 0x2A: name="Left Shift"; break;
        case 0x36: name="Right Shift"; break;
        case 0x38: name="Left Alt"; break;
        case 0x39: name="Space"; break;
        case 0x3A: name="Caps Lock"; break;
        case 0x9D: name="Right Ctrl"; break;
        case 0xB8: name="Right Alt"; break;
        case 0xC8: name="Up"; break;
        case 0xCB: name="Left"; break;
        case 0xCD: name="Right"; break;
        case 0xD0: name="Down"; break;
        default: break;
        }
        if(!name && ofs>=0x3B && ofs<=0x44){snprintf(tmp,sizeof tmp,"F%u",ofs-0x3A);name=tmp;}
        if(!name && ofs>=0x02 && ofs<=0x0B){snprintf(tmp,sizeof tmp,"%u",ofs==0x0B?0u:ofs-1u);name=tmp;}
        if(!name) {
            for(unsigned i=0;i<sizeof letters/sizeof letters[0];i+=2) if(letters[i]==ofs){tmp[0]=(char)letters[i+1];tmp[1]=0;name=tmp;break;}
        }
        if(!name){snprintf(tmp,sizeof tmp,"Key %02X",ofs);name=tmp;}
    }
    if(!name)name="";
    snprintf(dst,cap,"%s",name);
}
static _Noreturn void device_stop(CPU *cpu,input_object *object,unsigned slot) {
    char buf[192];uint64_t ret=0;memcpy(&ret,(void *)(uintptr_t)cpu->rsp,8);
    snprintf(buf,sizeof buf,"unsupported device method slot=%u mouse=%d ret=0x%" PRIx64 " a1=0x%" PRIx64 " a2=0x%" PRIx64,
             slot,object->mouse,ret,win64_argument(cpu,1),win64_argument(cpu,2));
    stop(buf,70);
}
static uint32_t device_method(CPU *cpu,input_object *object,unsigned slot) {
    switch(slot) {
    case 3: {
        uint64_t caps=win64_argument(cpu,1);if(!caps)return DI_POINTER;
        uint32_t size;memcpy(&size,win64_pointer(caps,4,0),4);
        if(size<44)return DI_INVALID;
        uint32_t fields[11]={0};
        fields[0]=size;
        fields[1]=2; /* DIDC_ATTACHED. The caller only tests this bit. */
        fields[2]=object->mouse?UINT32_C(0x212):UINT32_C(0x413);
        fields[3]=object->mouse?3u:0u;
        fields[4]=object->mouse?8u:0u;
        memcpy(win64_pointer(caps,44,1),fields,44);return DI_S_OK;
    }
    case 6: {
        uint32_t prop=(uint32_t)win64_argument(cpu,1);uint64_t header=win64_argument(cpu,2);
        if(prop!=1 && prop!=2)stop("unsupported device property",70);
        if(!header)return DI_POINTER;
        uint32_t raw[5];memcpy(raw,win64_pointer(header,20,0),20);
        if(raw[0]<20 || raw[1]!=16 || raw[3])return DI_INVALID;
        if(prop==1)object->buffer_size=raw[4];else object->axis_mode=raw[4];
        return DI_S_OK;
    }
    case 7: {
        if(!object->formatted)return DI_INVALID;
        if(!object->cooperative)stop("default/background cooperative profile is unsupported",70);
        uint8_t keys[256];int state=snapshot(object,keys);
        if(state<1){object->acquired=0;return DI_OTHER_APP;}
        if(object->acquired)return DI_S_FALSE;
        object->acquired=1;object->read_seq=win64_window_input_sequence();return DI_S_OK;
    }
    case 8: {uint32_t result=object->acquired?DI_S_OK:DI_S_FALSE;object->acquired=0;return result;}
    case 9: {
        uint32_t bytes=object->mouse?20u:256u;
        if(!object->acquired)return DI_NOT_ACQUIRED;
        if((uint32_t)win64_argument(cpu,1)!=bytes)return DI_INVALID;
        if(!win64_argument(cpu,2))stop("NULL acquired device state output",73);
        if(object->mouse){
            int32_t axes[3];uint8_t buttons[8];
            if(win64_window_mouse_snapshot(object->hwnd,axes,buttons)<1){object->acquired=0;return DI_INPUT_LOST;}
            uint8_t *dst=win64_pointer(win64_argument(cpu,2),20,1);memset(dst,0,20);memcpy(dst,axes,12);memcpy(dst+12,buttons,8);
            static unsigned logged;
            if(logged<4 && (buttons[0]||buttons[1]||axes[0]||axes[1])){fprintf(stderr,"PREY_DINPUT state mouse=1 dx=%d dy=%d b0=0x%02x\n",axes[0],axes[1],buttons[0]);++logged;}
            return DI_S_OK;
        }
        uint8_t keys[256];if(snapshot(object,keys)<1){object->acquired=0;return DI_INPUT_LOST;}
        memcpy(win64_pointer(win64_argument(cpu,2),256,1),keys,256);
        static unsigned logged;
        if(logged<8){for(unsigned i=0;i<256;++i)if(keys[i]&0x80){fprintf(stderr,"PREY_DINPUT state mouse=0 ofs=%u data=0x%02x\n",i,keys[i]);++logged;break;}}
        return DI_S_OK;
    }
    case 11: {
        uint32_t result=object->mouse?format_mouse(object,win64_argument(cpu,1)):format_keyboard(object,win64_argument(cpu,1));
        static int logged;if(result && logged<4){fprintf(stderr,"PREY_DINPUT format mouse=%d result=0x%x\n",object->mouse,result);++logged;}
        return result;
    }
    case 13: {
        uint64_t hwnd=win64_argument(cpu,1);uint32_t flags=(uint32_t)win64_argument(cpu,2);uint32_t result;
        if(object->acquired)result=DI_ACQUIRED;
        else if((flags&~31u) || !(flags&3u) || (flags&3u)==3u || !(flags&12u) || (flags&12u)==12u)result=DI_INVALID;
        else if(flags!=6 && flags!=0x16)result=DI_UNSUPPORTED;
        else {uint8_t keys[256];if(win64_window_input_snapshot(hwnd,keys)<0)result=DI_HANDLE;else{object->hwnd=hwnd;object->cooperative=flags;result=DI_S_OK;}}
        static int logged;if(logged<4){fprintf(stderr,"PREY_DINPUT coop hwnd=0x%" PRIx64 " flags=0x%x mouse=%d result=0x%x\n",hwnd,flags,object->mouse,result);++logged;}
        return result;
    }
    case 5: {
        uint32_t prop=(uint32_t)win64_argument(cpu,1);uint64_t header=win64_argument(cpu,2);
        if(prop!=1 && prop!=2)device_stop(cpu,object,slot);
        if(!header)return DI_POINTER;
        uint32_t raw[5];memcpy(raw,win64_pointer(header,20,0),20);
        if(raw[0]<20 || raw[1]!=16 || raw[3])return DI_INVALID;
        raw[4]=prop==1?object->buffer_size:object->axis_mode;
        memcpy(win64_pointer(header,20,1),raw,20);return DI_S_OK;
    }
    case 10: {
        uint32_t cb=(uint32_t)win64_argument(cpu,1);uint64_t array=win64_argument(cpu,2),inout=win64_argument(cpu,3);
        uint32_t flags=(uint32_t)win64_argument(cpu,4);
        static int logged;if(logged<16){fprintf(stderr,"PREY_DINPUT data cb=%u out=0x%" PRIx64 " acquired=%d mouse=%d buf=%u\n",cb,inout,object->acquired,object->mouse,object->buffer_size);fflush(stderr);++logged;}
        if(!object->acquired)return DI_NOT_ACQUIRED;
        if(!object->buffer_size){static int once;if(once<2){fprintf(stderr,"PREY_DINPUT data unbuffered mouse=%d\n",object->mouse);++once;}return UINT32_C(0x80040207);}
        if(!inout || (cb!=16 && cb!=20 && cb!=24))return DI_INVALID;
        int overflow=0;uint32_t asked=0;memcpy(&asked,win64_pointer(inout,4,0),4);
        if(!array){
            int pending=win64_window_read_edges(object->mouse,&object->read_seq,object->buffer_size,NULL,0,1,&overflow);
            uint32_t count=pending<0?0:(uint32_t)pending;memcpy(win64_pointer(inout,4,1),&count,4);return overflow?DI_S_FALSE:DI_S_OK;
        }
        if(!asked){uint32_t zero=0;memcpy(win64_pointer(inout,4,1),&zero,4);return DI_S_OK;}
        if(asked>object->buffer_size)asked=object->buffer_size;
        if(asked>256)asked=256;
        win64_input_edge edges[256];
        int count=win64_window_read_edges(object->mouse,&object->read_seq,object->buffer_size,edges,asked,flags&1,&overflow);
        if(count<0)count=0;
        for(int i=0;i<count;++i){
            uint8_t *dst=win64_pointer(array+(uint64_t)i*cb,cb,1);memset(dst,0,cb);
            memcpy(dst,&edges[i].ofs,4);memcpy(dst+4,&edges[i].data,4);memcpy(dst+8,&edges[i].time,4);memcpy(dst+12,&edges[i].sequence,4);
        }
        uint32_t written=(uint32_t)count;memcpy(win64_pointer(inout,4,1),&written,4);
        static unsigned delivered;
        if(written && delivered<16){fprintf(stderr,"PREY_DINPUT edge mouse=%d ofs=%u data=0x%x count=%u\n",object->mouse,edges[0].ofs,edges[0].data,written);++delivered;}
        return overflow?DI_S_FALSE:DI_S_OK;
    }
    case 12: {
        if(object->acquired)return DI_ACQUIRED;
        static int logged;if(logged<4){fprintf(stderr,"PREY_DINPUT event mouse=%d handle=0x%" PRIx64 "\n",object->mouse,win64_argument(cpu,1));fflush(stderr);++logged;}
        return DI_S_OK;
    }
    case 14: {
        /* GetObjectInfo. The menu names the key at DIPH_BYOFFSET before it
         * accepts the press. dwSize 0x13C is DIDEVICEOBJECTINSTANCEA. */
        uint64_t info=win64_argument(cpu,1);
        uint32_t obj=(uint32_t)win64_argument(cpu,2),how=(uint32_t)win64_argument(cpu,3);
        uint32_t result,ofs=0,type=0;const uint8_t *guid=NULL;
        if(!info)result=DI_POINTER;
        else {
            uint32_t size;memcpy(&size,win64_pointer(info,4,0),4);
            if(size!=0x13C)result=DI_INVALID;
            else if(how==1){
                ofs=obj;
                if(!object->mouse && ofs<256){guid=guid_key;type=UINT32_C(0x8000000c)|(ofs<<8);}
                else if(object->mouse && (ofs==0 || ofs==4 || ofs==8)){
                    guid=ofs==0?guid_xaxis:ofs==4?guid_yaxis:guid_zaxis;
                    type=ofs==8?UINT32_C(0x80FFFF03):UINT32_C(0x00FFFF03);
                } else if(object->mouse && ofs>=12 && ofs<=19){
                    guid=guid_button;type=ofs<14?UINT32_C(0x00FFFF0C):UINT32_C(0x80FFFF0C);
                } else result=UINT32_C(0x80044082);
            } else if(how==2 && !object->mouse && (obj&0xFFu)==0x0Cu && ((obj>>8)&0xFFFFu)<256u){
                ofs=(obj>>8)&0xFFFFu;guid=guid_key;type=UINT32_C(0x8000000c)|(ofs<<8);
            } else result=UINT32_C(0x80044082);
            if(guid){
                uint8_t raw[0x13C];memset(raw,0,sizeof raw);memcpy(raw,&size,4);memcpy(raw+4,guid,16);
                memcpy(raw+20,&ofs,4);memcpy(raw+24,&type,4);
                write_object_name((char *)raw+32,260,object->mouse,ofs);
                memcpy(win64_pointer(info,size,1),raw,size);result=DI_S_OK;
            }
        }
        static unsigned logged;
        if(logged<8){fprintf(stderr,"PREY_DINPUT object mouse=%d how=%u obj=0x%x result=0x%x\n",object->mouse,how,obj,result);++logged;}
        return result;
    }
    case 15: {
        uint64_t info=win64_argument(cpu,1);if(!info)return DI_POINTER;
        uint32_t size;memcpy(&size,win64_pointer(info,4,0),4);
        if(size!=560 && size!=580)return DI_INVALID;
        uint8_t raw[580];memset(raw,0,sizeof raw);memcpy(raw,&size,4);
        const uint8_t *guid=object->mouse?guid_sysmouse:guid_keyboard;
        memcpy(raw+4,guid,16);memcpy(raw+20,guid,16);
        uint32_t devtype=object->mouse?UINT32_C(0x212):UINT32_C(0x413);memcpy(raw+36,&devtype,4);
        const char *name=object->mouse?"Mouse":"Keyboard";
        memcpy(raw+40,name,strlen(name)+1);memcpy(raw+300,name,strlen(name)+1);
        memcpy(win64_pointer(info,size,1),raw,size);return DI_S_OK;
    }
    case 25: {
        if(!object->acquired)return DI_NOT_ACQUIRED;
        uint8_t keys[256];if(snapshot(object,keys)<1){object->acquired=0;return DI_INPUT_LOST;}
        return DI_S_OK;
    }
    default:device_stop(cpu,object,slot);
    }
}
/* Staged only: trusted caller passes the real current COM apartment state.
 * Unknown CLSIDs remain unhandled for the ordinary class dispatcher. */
int win64_dinput_com_call(CPU *cpu,const char *name,int apartment_initialized) {
    if(strcmp(name,"CoCreateInstance"))return 0;
    if(!guid_equal(win64_argument(cpu,0),clsid_input8))return 0;
    int saved_errno=errno;uint32_t last=win64_get_error(),result;uint64_t output=win64_argument(cpu,4);
    if(!output)result=DI_POINTER;
    else {
        write_pointer(output,0);
        if(!apartment_initialized)result=UINT32_C(0x800401f0);
        else if(win64_argument(cpu,1))result=DI_NO_AGGREGATION;
        else if((uint32_t)win64_argument(cpu,2)!=1)result=DI_UNSUPPORTED;
        else if(!guid_equal(win64_argument(cpu,3),iid_input8w))result=DI_NO_INTERFACE;
        else {
            initialized();pthread_mutex_lock(&mutex);uint64_t guest=make_object(1);
            if(guest){input_object *object=find_object(guest,1);object->wide=1;object->initialized=0;}
            pthread_mutex_unlock(&mutex);result=guest?DI_S_OK:DI_OUT_OF_MEMORY;if(guest)write_pointer(output,guest);
        }
    }
    cpu->rax=result;win64_set_error(last);errno=saved_errno;return 1;
}
static uint32_t wide_root_method(CPU *cpu,input_object *object,unsigned slot) {
    if(slot==7) {
        if(win64_argument(cpu,1)!=win64_process_image())return DI_INVALID;
        uint32_t version=(uint32_t)win64_argument(cpu,2);
        if(!version)return DI_NOT_INITIALIZED;
        if(version<0x800)return UINT32_C(0x80070481);
        if(version>0x800)return UINT32_C(0x8007047e);
        object->initialized=1;return DI_S_OK; /* Native repeat Initialize is S_OK. */
    }
    if(slot==4) {
        if(!win64_argument(cpu,2))return DI_INVALID;
        if(!object->initialized)return DI_NOT_INITIALIZED;
        uint32_t kind=(uint32_t)win64_argument(cpu,1),flags=(uint32_t)win64_argument(cpu,4);
        /* Explicit compatibility capability: no joystick or force-feedback
         * backend exists. Neither profile includes the real keyboard device.
         * Empty enumeration is successful and invokes no guest callbacks. */
        if((kind==4 && flags==1) || (kind==0 && flags==0x101))return DI_S_OK;
        stop("unsupported SDL controller enumeration profile",70);
    }
    stop("unsupported SDL DirectInput8W COM method",70);
}
int win64_dinput_call(CPU *cpu,const char *name) {
    if(strcmp(name,"DirectInput8Create"))return 0;
    int saved_errno=errno;uint32_t last=win64_get_error();initialized();cpu->rax=create_input(cpu);win64_set_error(last);errno=saved_errno;return 1;
}
int win64_dinput_dispatch(CPU *cpu,uint64_t target) {
    unsigned kind,slot;
    if(target>=WIN64_DINPUT_SENTINEL_BASE && target<WIN64_DINPUT_SENTINEL_BASE+ROOT_SLOTS*8){kind=1;slot=(unsigned)(target-WIN64_DINPUT_SENTINEL_BASE)/8;}
    else if(target>=DEVICE_BASE && target<DEVICE_BASE+DEVICE_SLOTS*8){kind=2;slot=(unsigned)(target-DEVICE_BASE)/8;}
    else return 0;
    if(target&7)stop("unaligned COM sentinel",73);
    int saved_errno=errno;uint32_t last=win64_get_error();initialized();pthread_mutex_lock(&mutex);
    input_object *object=find_object(win64_argument(cpu,0),kind);uint32_t result;
    if(slot==0)result=query_interface(cpu,object);
    else if(slot==1){if(object->refs==UINT32_MAX)stop("reference overflow",73);result=++object->refs;}
    else if(slot==2){result=--object->refs;if(!result)object->acquired=0;}
    else if(kind==1 && object->wide)result=wide_root_method(cpu,object,slot);
    else if(kind==1 && slot==3) {
        uint64_t output=win64_argument(cpu,2);if(!output)result=DI_POINTER;
        else {
            write_pointer(output,0);int mouse=-1;
            if(win64_argument(cpu,3))result=DI_NO_AGGREGATION;
            else if(guid_equal(win64_argument(cpu,1),guid_keyboard))mouse=0;
            else if(guid_equal(win64_argument(cpu,1),guid_sysmouse))mouse=1;
            else result=DI_DEVICE_NOT_REGISTERED;
            if(mouse>=0){uint64_t device=make_object(2);if(!device)result=DI_OUT_OF_MEMORY;else{find_object(device,2)->mouse=mouse;write_pointer(output,device);result=DI_S_OK;}}
            static int logged;if(logged<6){fprintf(stderr,"PREY_DINPUT CreateDevice mouse=%d result=0x%x\n",mouse,result);++logged;}
        }
    } else if(kind==2)result=device_method(cpu,object,slot);
    else stop("unsupported root COM method",70);
    pthread_mutex_unlock(&mutex);cpu->rax=result;win64_set_error(last);errno=saved_errno;return 1;
}
static uint64_t method_slot(uint64_t object,unsigned slot) {
    uint64_t table,fn;memcpy(&table,win64_pointer(object,8,0),8);memcpy(&fn,win64_pointer(table+(uint64_t)slot*8,8,0),8);return fn;
}
static uint32_t call_com(uint64_t fn,uint64_t self,uint64_t a,uint64_t b,uint64_t d,uint64_t *stack) {
    CPU c={0};c.rsp=(uintptr_t)&stack[2];c.rcx=self;c.rdx=a;c.r8=b;c.r9=d;
    if(!win64_dispatch_dynamic(&c,fn) || c.rsp!=(uintptr_t)&stack[3])stop("COM dispatch rsp self-test",73);
    return (uint32_t)c.rax;
}
static void put_object(uint8_t *raw,uint64_t guid,uint32_t offset,uint32_t type) {
    memset(raw,0,24);memcpy(raw,&guid,8);memcpy(raw+8,&offset,4);memcpy(raw+12,&type,4);
}
void win64_dinput_self_test(void) {
    CPU cpu,before;memset(&cpu,0xa5,sizeof(cpu));before=cpu;
    if(win64_dinput_call(&cpu,"UnknownDirectInput") || win64_dinput_dispatch(&cpu,0) || win64_dinput_dispatch(&cpu,UINT64_MAX) || memcmp(&cpu,&before,sizeof(cpu)))stop("unrelated CPU preservation self-test",73);
    static struct {
        uint64_t stack[16],root,rejected,keyboard,mouse;
        uint32_t caps[11],prop[5],pending;
        data_format format;
        uint8_t keys[256*24],mouse_objs[11*24],info[580],object_info[0x140];
        uint8_t iid[16],syskbd[16],sysmouse[16],key[16],x[16],y[16],z[16],wrong[16];
    } ws;
    static int ready;if(!ready){win64_region_add((uintptr_t)&ws,sizeof(ws),1);ready=1;}
    memset(&ws,0,sizeof(ws));
    static const uint8_t iid_bytes[16]={0x30,0x80,0x79,0xbf,0x3a,0x48,0xa2,0x4d,0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0};
    static const uint8_t syskbd_bytes[16]={0x61,0x2b,0x1d,0x6f,0xa0,0xd5,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    static const uint8_t sysmouse_bytes[16]={0x60,0x2b,0x1d,0x6f,0xa0,0xd5,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    static const uint8_t key_bytes[16]={0x20,0x82,0x72,0x55,0x3c,0xd3,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    static const uint8_t x_bytes[16]={0xe0,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    static const uint8_t y_bytes[16]={0xe1,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    static const uint8_t z_bytes[16]={0xe2,0x02,0x6d,0xa3,0xf3,0xc9,0xcf,0x11,0xbf,0xc7,0x44,0x45,0x53,0x54,0,0};
    memcpy(ws.iid,iid_bytes,16);memcpy(ws.syskbd,syskbd_bytes,16);memcpy(ws.sysmouse,sysmouse_bytes,16);
    memcpy(ws.key,key_bytes,16);memcpy(ws.x,x_bytes,16);memcpy(ws.y,y_bytes,16);memcpy(ws.z,z_bytes,16);
    memcpy(ws.wrong,iid_bytes,16);ws.wrong[0]^=1;
    CPU query={0};query.rsp=(uintptr_t)&ws.stack[2];
    if(!win64_dispatch_import(&query,"KERNEL32.dll","GetModuleHandleA") || !query.rax || query.rax!=win64_process_image() || query.rsp!=(uintptr_t)&ws.stack[3])
        stop("process image query self-test",73);
    uint64_t image=query.rax;int exe_rejected=0;
    CPU created={0};created.rsp=(uintptr_t)&ws.stack[2];created.rcx=image;created.rdx=0x800;created.r8=(uintptr_t)ws.iid;created.r9=(uintptr_t)&ws.root;
    if(!win64_dispatch_import(&created,"DINPUT8.dll","DirectInput8Create") || created.rax || !ws.root || created.rsp!=(uintptr_t)&ws.stack[3])
        stop("process image DirectInput8Create self-test",73);
    ws.rejected=0x1111;created=(CPU){0};created.rsp=(uintptr_t)&ws.stack[2];created.rcx=1;created.rdx=0x800;created.r8=(uintptr_t)ws.iid;created.r9=(uintptr_t)&ws.rejected;
    if(!win64_dispatch_import(&created,"DINPUT8.dll","DirectInput8Create") || created.rax!=DI_INVALID || ws.rejected || created.rsp!=(uintptr_t)&ws.stack[3])
        stop("foreign hinst self-test",73);
    if(image!=UINT64_C(0x140000000)) {
        ws.rejected=0x1111;created=(CPU){0};created.rsp=(uintptr_t)&ws.stack[2];created.rcx=UINT64_C(0x140000000);created.rdx=0x800;created.r8=(uintptr_t)ws.iid;created.r9=(uintptr_t)&ws.rejected;
        if(!win64_dispatch_import(&created,"DINPUT8.dll","DirectInput8Create") || created.rax!=DI_INVALID || ws.rejected)stop("fixed exe base self-test",73);
        exe_rejected=1;
    }
    ws.rejected=0x1111;created=(CPU){0};created.rsp=(uintptr_t)&ws.stack[2];created.rcx=image;created.rdx=0x800;created.r8=(uintptr_t)ws.wrong;created.r9=(uintptr_t)&ws.rejected;
    if(!win64_dispatch_import(&created,"DINPUT8.dll","DirectInput8Create") || created.rax!=DI_NO_INTERFACE || ws.rejected)stop("interface self-test",73);
    ws.rejected=0x1111;created=(CPU){0};created.rsp=(uintptr_t)&ws.stack[2];created.rcx=image;created.rdx=0;created.r8=(uintptr_t)ws.iid;created.r9=(uintptr_t)&ws.rejected;
    if(!win64_dispatch_import(&created,"DINPUT8.dll","DirectInput8Create") || created.rax!=DI_NOT_INITIALIZED || ws.rejected)stop("version self-test",73);
    if(call_com(method_slot(ws.root,3),ws.root,(uintptr_t)ws.syskbd,(uintptr_t)&ws.keyboard,0,ws.stack) || !ws.keyboard)stop("keyboard CreateDevice self-test",73);
    if(call_com(method_slot(ws.root,3),ws.root,(uintptr_t)ws.sysmouse,(uintptr_t)&ws.mouse,0,ws.stack) || !ws.mouse)stop("mouse CreateDevice self-test",73);
    ws.caps[0]=44;
    if(call_com(method_slot(ws.keyboard,3),ws.keyboard,(uintptr_t)ws.caps,0,0,ws.stack) || ws.caps[0]!=44 || ws.caps[1]!=2 || ws.caps[2]!=UINT32_C(0x413) || ws.caps[3] || ws.caps[4])
        stop("keyboard capabilities self-test",73);
    memset(ws.caps,0,sizeof(ws.caps));ws.caps[0]=44;
    if(call_com(method_slot(ws.mouse,3),ws.mouse,(uintptr_t)ws.caps,0,0,ws.stack) || ws.caps[1]!=2 || ws.caps[2]!=UINT32_C(0x212) || ws.caps[3]!=3 || ws.caps[4]!=8)
        stop("mouse capabilities self-test",73);
    for(unsigned i=0;i<256;++i)put_object(ws.keys+i*24,(uintptr_t)ws.key,i,UINT32_C(0x8000000c)|(i<<8));
    memset(&ws.format,0,sizeof(ws.format));ws.format.size=32;ws.format.object_size=24;ws.format.flags=2;ws.format.data_bytes=256;ws.format.objects=256;ws.format.description=(uintptr_t)ws.keys;
    put_object(ws.keys, (uintptr_t)ws.key, 1, UINT32_C(0x8000000c));
    if(call_com(method_slot(ws.keyboard,11),ws.keyboard,(uintptr_t)&ws.format,0,0,ws.stack)!=DI_UNSUPPORTED)stop("reordered keyboard format self-test",73);
    put_object(ws.keys,(uintptr_t)ws.key,0,UINT32_C(0x8000000c));
    if(call_com(method_slot(ws.keyboard,11),ws.keyboard,(uintptr_t)&ws.format,0,0,ws.stack))stop("keyboard format self-test",73);
    static const uint32_t mouse_types[11]={UINT32_C(0x00FFFF03),UINT32_C(0x00FFFF03),UINT32_C(0x80FFFF03),UINT32_C(0x00FFFF0C),UINT32_C(0x00FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C),UINT32_C(0x80FFFF0C)};
    static const uint32_t mouse_offsets[11]={0,4,8,12,13,14,15,16,17,18,19};
    uint64_t axis=(uintptr_t)ws.x;
    for(unsigned i=0;i<11;++i){uint64_t guid=i==0?axis:i==1?(uintptr_t)ws.y:i==2?(uintptr_t)ws.z:0;put_object(ws.mouse_objs+i*24,guid,mouse_offsets[i],mouse_types[i]);}
    memset(&ws.format,0,sizeof(ws.format));ws.format.size=32;ws.format.object_size=24;ws.format.flags=2;ws.format.data_bytes=20;ws.format.objects=11;ws.format.description=(uintptr_t)ws.mouse_objs;
    if(call_com(method_slot(ws.mouse,11),ws.mouse,(uintptr_t)&ws.format,0,0,ws.stack))stop("mouse format self-test",73);
    ws.prop[0]=20;ws.prop[1]=16;ws.prop[2]=0;ws.prop[3]=0;ws.prop[4]=0x20;
    if(call_com(method_slot(ws.keyboard,6),ws.keyboard,1,(uintptr_t)ws.prop,0,ws.stack))stop("buffer property self-test",73);
    ws.prop[0]=16;
    if(call_com(method_slot(ws.keyboard,6),ws.keyboard,1,(uintptr_t)ws.prop,0,ws.stack)!=DI_INVALID)stop("short property self-test",73);
    ws.prop[0]=20;ws.prop[4]=1;
    if(call_com(method_slot(ws.mouse,6),ws.mouse,2,(uintptr_t)ws.prop,0,ws.stack))stop("axis property self-test",73);
    if(call_com(method_slot(ws.keyboard,13),ws.keyboard,1,7,0,ws.stack)!=DI_INVALID)stop("cooperative flags self-test",73);
    if(call_com(method_slot(ws.keyboard,13),ws.keyboard,1,6,0,ws.stack)!=DI_HANDLE)stop("cooperative hwnd self-test",73);
    if(call_com(method_slot(ws.keyboard,25),ws.keyboard,0,0,0,ws.stack)!=DI_NOT_ACQUIRED)stop("idle poll self-test",73);
    ws.pending=7;
    if(call_com(method_slot(ws.keyboard,10),ws.keyboard,24,0,(uintptr_t)&ws.pending,ws.stack)!=DI_NOT_ACQUIRED || ws.pending!=7)stop("idle device-data self-test",73);
    if(call_com(method_slot(ws.keyboard,12),ws.keyboard,0,0,0,ws.stack))stop("event notification self-test",73);
    memset(ws.prop,0,sizeof ws.prop);ws.prop[0]=20;ws.prop[1]=16;
    if(call_com(method_slot(ws.keyboard,5),ws.keyboard,1,(uintptr_t)ws.prop,0,ws.stack) || ws.prop[4]!=0x20)stop("get buffer property self-test",73);
    memset(ws.info,0x5a,sizeof ws.info);ws.pending=580;memcpy(ws.info,&ws.pending,4);
    if(call_com(method_slot(ws.keyboard,15),ws.keyboard,(uintptr_t)ws.info,0,0,ws.stack))stop("device info self-test",73);
    memcpy(&ws.pending,ws.info+36,4);
    if(ws.pending!=UINT32_C(0x413) || memcmp(ws.info+40,"Keyboard",9))stop("device info contents self-test",73);
    ws.pending=32;memcpy(ws.info,&ws.pending,4);
    if(call_com(method_slot(ws.keyboard,15),ws.keyboard,(uintptr_t)ws.info,0,0,ws.stack)!=DI_INVALID)stop("short device info self-test",73);
    fprintf(stderr,"PREY_DINPUT_SELF_TEST image=0x%" PRIx64 " process_image=1 foreign_hinst=1 exe_base_rejected=%d keyboard=1 mouse2=1 caps=1 format=1 property=1 coop=1 poll=1 data=1 event=1 info=1 passed\n",image,exe_rejected);
    {
        static struct { uint64_t stack[16]; uint32_t count; uint8_t edges[96]; } mem;
        static int ready;if(!ready){win64_region_add((uintptr_t)&mem,sizeof(mem),1);ready=1;}
        input_object *object=find_object(ws.keyboard,2);
        uint32_t saved_buffer=object->buffer_size;
        object->acquired=1;object->buffer_size=4;object->read_seq=win64_window_input_sequence();
        win64_window_record_scan(0x39,1);win64_window_record_scan(0x39,0);
        memset(&mem,0,sizeof mem);mem.count=4;
        uint32_t hr=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack);
        uint32_t ofs0,data0,ofs1,data1;memcpy(&ofs0,mem.edges,4);memcpy(&data0,mem.edges+4,4);memcpy(&ofs1,mem.edges+24,4);memcpy(&data1,mem.edges+28,4);
        int down_ok=hr==DI_S_OK && mem.count==2 && ofs0==0x39 && data0==0x80 && ofs1==0x39 && data1==0;
        memset(&mem,0,sizeof mem);mem.count=4;
        int empty_ok=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack)==DI_S_OK && mem.count==0;
        object->read_seq=win64_window_input_sequence();win64_window_record_scan(0x39,1);
        memset(&mem,0,sizeof mem);mem.count=4;mem.stack[7]=1;
        hr=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack);
        uint32_t peeked=mem.count;memcpy(&data0,mem.edges+4,4);
        memset(&mem,0,sizeof mem);mem.count=4;mem.stack[7]=1;
        uint32_t hr_peek=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack);
        int peek_ok=hr==DI_S_OK && peeked==1 && data0==0x80 && hr_peek==DI_S_OK && mem.count==1;
        memset(&mem,0,sizeof mem);mem.count=4;
        int consume_ok=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack)==DI_S_OK && mem.count==1;
        win64_window_record_scan(0x39,0);
        memset(&mem,0,sizeof mem);mem.count=4;
        call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack);
        object->buffer_size=1;object->read_seq=win64_window_input_sequence();
        win64_window_record_scan(0x1c,1);win64_window_record_scan(0x1c,0);
        memset(&mem,0,sizeof mem);mem.count=4;
        hr=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack);
        memcpy(&ofs0,mem.edges,4);memcpy(&data0,mem.edges+4,4);
        int overflow_ok=hr==DI_S_FALSE && mem.count==1 && ofs0==0x1c && data0==0;
        object->buffer_size=0;memset(&mem,0,sizeof mem);mem.count=7;
        int nobuf_ok=call_com(method_slot(ws.keyboard,10),ws.keyboard,24,(uintptr_t)mem.edges,(uintptr_t)&mem.count,mem.stack)==UINT32_C(0x80040207) && mem.count==7;
        object->buffer_size=saved_buffer;object->acquired=0;
        if(!down_ok||!empty_ok||!peek_ok||!consume_ok||!overflow_ok||!nobuf_ok){
            fprintf(stderr,"STOP dinput buffer down=%d empty=%d peek=%d consume=%d overflow=%d nobuf=%d hr=0x%x count=%u\n",
                down_ok,empty_ok,peek_ok,consume_ok,overflow_ok,nobuf_ok,hr,mem.count);
            stop("buffered device-data self-test",73);
        }
        fprintf(stderr,"PREY_DINPUT_BUFFER_SELF_TEST down=1 up=1 peek=1 overflow=1 nobuf=1 passed\n");
    }
    {
        memset(ws.object_info,0x5a,sizeof ws.object_info);
        uint32_t size=0x13C;memcpy(ws.object_info,&size,4);
        uint32_t hr=call_com(method_slot(ws.keyboard,14),ws.keyboard,(uintptr_t)ws.object_info,0x2A,1,ws.stack);
        uint32_t ofs=0,type=0;memcpy(&ofs,ws.object_info+20,4);memcpy(&type,ws.object_info+24,4);
        int shift_ok=hr==DI_S_OK && ofs==0x2A && type==(UINT32_C(0x8000000c)|(0x2Au<<8)) &&
            !memcmp(ws.object_info+4,ws.key,16) && strcmp((char *)ws.object_info+32,"Left Shift")==0 &&
            ws.object_info[0x13C]==0x5a;
        memset(ws.object_info,0,sizeof ws.object_info);memcpy(ws.object_info,&size,4);
        hr=call_com(method_slot(ws.keyboard,14),ws.keyboard,(uintptr_t)ws.object_info,UINT32_C(0x8000000c)|(0x39u<<8),2,ws.stack);
        memcpy(&ofs,ws.object_info+20,4);
        int space_ok=hr==DI_S_OK && ofs==0x39 && strcmp((char *)ws.object_info+32,"Space")==0;
        memset(ws.object_info,0,sizeof ws.object_info);memcpy(ws.object_info,&size,4);
        hr=call_com(method_slot(ws.mouse,14),ws.mouse,(uintptr_t)ws.object_info,0,1,ws.stack);
        int axis_ok=hr==DI_S_OK && !memcmp(ws.object_info+4,ws.x,16) && strcmp((char *)ws.object_info+32,"X Axis")==0;
        uint32_t missing=call_com(method_slot(ws.keyboard,14),ws.keyboard,(uintptr_t)ws.object_info,256,1,ws.stack);
        uint32_t empty=call_com(method_slot(ws.keyboard,14),ws.keyboard,0,0x2A,1,ws.stack);
        uint32_t short_size=4;memcpy(ws.object_info,&short_size,4);
        uint32_t bad_size=call_com(method_slot(ws.keyboard,14),ws.keyboard,(uintptr_t)ws.object_info,0x2A,1,ws.stack);
        if(!shift_ok || !space_ok || !axis_ok || missing!=UINT32_C(0x80044082) || empty!=DI_POINTER || bad_size!=DI_INVALID) {
            fprintf(stderr,"STOP dinput object shift=%d space=%d axis=%d missing=0x%x empty=0x%x size=0x%x\n",
                shift_ok,space_ok,axis_ok,missing,empty,bad_size);
            stop("object-info self-test",73);
        }
        fprintf(stderr,"PREY_DINPUT_OBJECT_SELF_TEST shift=1 space=1 axis=1 missing=1 passed\n");
    }
}
