#include "prey_port_settings.h"
/* One real Android surface, Win64 USER32 records and native input queues.
 * Original callbacks are always static C dispatch, with a guest shadow frame. */
#define _GNU_SOURCE
#include "win64_window.h"
void prey_ui_cursor_count(int32_t count) __attribute__((weak));
extern uint64_t prey_touch_present_serial(void);
static void touch_park_due(void);
static void touch_reset_locked(void);
#include "win64_time.h"
#include "win64.h"
#include "win64_display.h"
#include "win64_kernel.h"
#include "../vulkan/present_fit.h"
#include <android/input.h>
#include <android/keycodes.h>
#include <android/native_window.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>

/* Not a kernel handle: (value - 0xE5E60008) is not a multiple of 8.
 * Not a guest_window: those are addresses inside the static windows array. */
#define DESKTOP_HWND UINT64_C(0xE5E71004)
#define CLASS_LIMIT 128
#define WINDOW_LIMIT 128
#define QUEUE_LIMIT 64
#define MESSAGE_LIMIT 1024
#define WM_CREATE 1
#define WM_DESTROY 2
#define WM_SIZE 5
#define WM_ACTIVATE 6
#define WM_SETFOCUS 7
#define WM_KILLFOCUS 8
#define WM_SETTEXT 12
#define WM_GETTEXT 13
#define WM_GETTEXTLENGTH 14
#define WM_CLOSE 0x10
#define WM_QUIT 0x12
#define WM_SHOWWINDOW 0x18
#define WM_NCCREATE 0x81
#define WM_NCDESTROY 0x82
#define WM_KEYDOWN 0x100
#define WM_KEYUP 0x101
#define WM_CHAR 0x102
#define WM_SYSKEYDOWN 0x104
#define WM_SYSKEYUP 0x105
#define WM_SYSCHAR 0x106
#define WM_MOUSEMOVE 0x200
#define WM_LBUTTONDOWN 0x201
#define WM_LBUTTONUP 0x202
#define WM_RBUTTONDOWN 0x204
#define WM_RBUTTONUP 0x205
#define WM_MBUTTONDOWN 0x207
#define WM_MBUTTONUP 0x208
#define WM_MOUSEWHEEL 0x20a
#define WM_MOUSEHWHEEL 0x20e
#define WM_MOUSELEAVE 0x2a3

typedef struct { uint32_t size,style;uint64_t proc;int32_t class_extra,window_extra;uint64_t instance,icon,cursor,brush,menu,name,small_icon; } class_ex;
typedef struct { uint32_t style,pad;uint64_t proc;int32_t class_extra,window_extra;uint64_t instance,icon,cursor,brush,menu,name; } class_plain;
typedef struct { uint64_t hwnd;uint32_t message,pad;uint64_t wp,lp;uint32_t time;int32_t x,y;uint32_t reserved; } guest_msg;
typedef struct { uint64_t parameter,instance,menu,parent;int32_t height,width,y,x;uint32_t style,pad;uint64_t title,class_name;uint32_t ex_style,pad2; } create_struct;
typedef struct { int32_t left,top,right,bottom; } guest_rect;
typedef struct { uint32_t size,flags;uint64_t hwnd;uint32_t hover,pad; } mouse_track;
_Static_assert(sizeof(mouse_track)==24 && offsetof(mouse_track,hover)==16,"Win64 TRACKMOUSEEVENT");
_Static_assert(sizeof(guest_rect)==16,"Win64 RECT");
_Static_assert(sizeof(class_plain)==72 && offsetof(class_plain,name)==64,"Win64 WNDCLASS");
_Static_assert(sizeof(class_ex)==80 && offsetof(class_ex,small_icon)==72,"Win64 WNDCLASSEX");
_Static_assert(sizeof(guest_msg)==48 && offsetof(guest_msg,wp)==16 && offsetof(guest_msg,time)==32 && offsetof(guest_msg,y)==40,"Win64 MSG");
_Static_assert(sizeof(create_struct)==80 && offsetof(create_struct,title)==56 && offsetof(create_struct,ex_style)==72,"Win64 CREATESTRUCT");
typedef struct window_class { int active,ansi;uint16_t atom;unsigned windows;class_ex data; } window_class;
enum { POSTED=1, NATIVE_EVENT=2, KIND_MASK=3, SYNTHETIC=4 };
#define DRAIN_LIMIT 512
#define DRAIN_RETRY_NS UINT64_C(50000000)
typedef struct {
    unsigned total,types;
    struct { uint32_t msg; unsigned n; } counts[DRAIN_LIMIT];
    int limited;
    uint64_t frame,retry_ns;
} peek_drain;
typedef struct message_queue { int active;uint32_t tid;pthread_t thread;unsigned count;guest_msg messages[MESSAGE_LIMIT];uint8_t kinds[MESSAGE_LIMIT];uint32_t touch_tickets[MESSAGE_LIMIT];int quit;uint32_t exit_code;uint8_t keys[256];uint32_t new_bits,wake_mask;int waiting,blocking;void *event;int32_t cursor_count;peek_drain drain; } message_queue;
typedef struct guest_window {
    /* iconic is 0 for normal, 1 for a guest minimize, -1 for a fullscreen
     * minimize in response to host deactivation. Only the latter is undone
     * automatically when a surface arrives after RESUME. */
    int active,destroying,message_only,visible,iconic,focused,track_leave;uint32_t style,ex_style;int32_t width,height,surface_width,surface_height;
    uint64_t proc,userdata,instance,menu,sdl_window_data;window_class *cls;message_queue *queue;
    uint16_t *title;uint32_t title_length;
    ANativeWindow *native;uint64_t generation,restore_focus_generation;unsigned char *extra;
} guest_window;
static const FrostpunkAndroidHost *platform;
/* bootstrap's edition_host is a stack-local copy. Window queues and their pthread TLS
 * destructors outlive prey_android_main, so retain the callback table by value. */
static FrostpunkAndroidHost platform_storage;
static window_class classes[CLASS_LIMIT];static unsigned class_count;
static guest_window windows[WINDOW_LIMIT];static unsigned window_count;
static message_queue queues[QUEUE_LIMIT];static guest_window *top_window;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER,pump_mutex=PTHREAD_MUTEX_INITIALIZER,pump_lifecycle=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t configuration_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static pthread_t pump_thread;static _Atomic int pump_running,pump_stop;
static uint64_t pump_requested,pump_completed,pump_input_completed;static int pump_input_valid;static _Atomic unsigned pump_reports;
#define PUMP_RESCUE_MS 250
#ifdef FP_WINDOW_TRACE
static _Atomic unsigned window_traces;
#define WINDOW_TRACE(...) do{if(atomic_fetch_add(&window_traces,1)<4000){fprintf(stderr,__VA_ARGS__);}}while(0)
#else
#define WINDOW_TRACE(...) do{}while(0)
#endif
static unsigned api_users;static _Thread_local unsigned api_depth;
/* ShowWindow inside WM_ACTIVATE can acknowledge a transition already queued
 * with its WM_SETFOCUS/WM_KILLFOCUS companion. Save across nested calls. */
static _Thread_local uint64_t activating_hwnd;
static _Thread_local int activating;
static pthread_key_t queue_key;static pthread_once_t queue_once=PTHREAD_ONCE_INIT;
static int host_focus,host_stopping,host_reconfiguring,primary_pointer=-1;static uint32_t mouse_buttons;
/* Guest button edges are the union of physical mouse, relative overlay/gyro,
 * and absolute touch gestures. A packet releases only its own source. */
static uint32_t physical_mouse_buttons, overlay_mouse_buttons, gesture_mouse_buttons;
static uint32_t source_buttons(int source, uint32_t buttons) {
    if (source == 0) physical_mouse_buttons = buttons;
    else if (source == 1) overlay_mouse_buttons = buttons;
    else gesture_mouse_buttons = buttons;
    return physical_mouse_buttons | overlay_mouse_buttons | gesture_mouse_buttons;
}
static int32_t mouse_x,mouse_y,mouse_dx,mouse_dy,mouse_dz;static int pointer_outside,pointer_valid;
/* Stored in the queued MSG padding and stripped before guest delivery. */
enum { CURSOR_PHYSICAL, CURSOR_TOUCH, CURSOR_SWIPE_LEFT, CURSOR_SWIPE_RIGHT };
static unsigned queued_cursor_kind, contact_kind;
static uint32_t contact_serial, contact_origin;
static _Atomic uint64_t delivered_cursor;
static _Atomic int phone_camera = 1;
/* One atomic snapshot of a removed guest message. Upper word is the
 * contact origin in the movie design stage; lower word is serial and kind. */
unsigned prey_movie_cursor_value(unsigned selector) {
    uint64_t state=atomic_load(&delivered_cursor);
    if(selector==20571)return atomic_load(&phone_camera);
    if(selector==20563)return (uint32_t)(state>>32);
    if(selector==20564)return (uint32_t)state>>2;
    return state&3;
}
static _Atomic unsigned any_key_prompts;
static int prompt_contact;
static int prompt_tap;
static float prompt_x,prompt_y;
extern void prey_android_submit_key(int keycode,int down) __attribute__((weak));
extern int prey_android_key_pair(int keycode) __attribute__((weak));
unsigned prey_any_key_prompts(void) { return atomic_load(&any_key_prompts); }
void prey_any_key_prompt_state(unsigned prompt,int open) {
    if(open)atomic_fetch_or(&any_key_prompts,prompt);
    else atomic_fetch_and(&any_key_prompts,~prompt);
}
static uint8_t async_keys[256],async_pressed[256],input_scans[256];
#define INPUT_EDGE_CAP 1024u
typedef struct { uint32_t seq,time,ofs,data; uint8_t mouse; } input_edge;
static input_edge edge_log[INPUT_EDGE_CAP];
static uint32_t edge_seq;
static uint64_t ui_started,touch_delivery_epoch;
static uint32_t delivered_touch,completed_touch;
extern void frostpunk_android_cancel_input(void) __attribute__((weak));
extern void frostpunk_mobile_text_cancel(void) __attribute__((weak));
uint64_t win64_window_ui_begin(void){pthread_mutex_lock(&mutex);uint64_t epoch=++ui_started;pthread_mutex_unlock(&mutex);return epoch;}
void win64_window_ui_end(uint64_t epoch){pthread_mutex_lock(&mutex);if(delivered_touch&&epoch>touch_delivery_epoch)completed_touch=delivered_touch;pthread_mutex_unlock(&mutex);}
__attribute__((visibility("default"))) int frostpunk_android_touch_ready(uint32_t ticket){pthread_mutex_lock(&mutex);int ready=ticket&&completed_touch==ticket;pthread_mutex_unlock(&mutex);return ready;}

static _Noreturn void window_stop(const char *reason) { fprintf(stderr,"STOP Win64 window %s\n",reason);fflush(stderr);_Exit(73); }
static void stop_unused_pump(void);
static void stop_pump_locked(void);
static uint64_t create(CPU *cpu);
static void window_enter(void) {
    if(api_depth++){return;}pthread_mutex_lock(&mutex);
    while(host_reconfiguring)pthread_cond_wait(&changed,&mutex);
    ++api_users;pthread_mutex_unlock(&mutex);
}
static void window_leave(void) {
    if(--api_depth)return;pthread_mutex_lock(&mutex);--api_users;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
}
static uint32_t thread_id(void) { return (uint32_t)syscall(SYS_gettid); }
static uint32_t milliseconds(void) { return (uint32_t)(win64_game_clock_ns(CLOCK_BOOTTIME)/1000000); }
static void push_edge_locked(int mouse,uint32_t ofs,uint32_t data,uint32_t time) {
    uint32_t seq=edge_seq+1;if(!seq)seq=1;edge_seq=seq;
    input_edge *edge=&edge_log[seq%INPUT_EDGE_CAP];
    edge->seq=seq;edge->time=time;edge->ofs=ofs;edge->data=data;edge->mouse=mouse?1:0;
}
static void record_scan_locked(unsigned index,int down,uint32_t time) {
    if(index>=256)return;uint8_t next=down?0x80:0;
    if(input_scans[index]==next)return;
    input_scans[index]=next;push_edge_locked(0,index,next,time);
}
/* Focus loss must release held keys. An immediate clear without an up edge
 * leaves the attract screen believing the key is still down. */
static void release_scans_locked(uint32_t time) {
    for(unsigned i=0;i<256;++i)if(input_scans[i])record_scan_locked(i,0,time);
    mouse_dx=mouse_dy=mouse_dz=0;pointer_valid=0;
}
static uint32_t event_milliseconds(uint64_t monotonic_ns) {
    if(!monotonic_ns)return milliseconds();
    struct timespec mono;
    if(clock_gettime(CLOCK_MONOTONIC,&mono))window_stop("input uptime clocks");
    /* Keep MSG.time in the same pause-adjusted domain as GetTickCount. */
    uint64_t mono_ms=(uint64_t)mono.tv_sec*1000+(uint64_t)mono.tv_nsec/1000000;
    uint64_t boot_ms=win64_game_clock_ns(CLOCK_BOOTTIME)/1000000;
    return (uint32_t)(monotonic_ns/1000000+boot_ms-mono_ms);
}
static uint64_t failure(uint32_t error,uint64_t value) { win64_set_error(error);return value; }
static guest_window *window_locked(uint64_t hwnd) {
    for(unsigned i=0;i<window_count;++i)if(hwnd==(uintptr_t)&windows[i] && windows[i].active)return &windows[i];return NULL;
}
static void queue_cleanup(void *opaque) {
    /* Guest ExitThread may leave a WNDPROC through its native thread boundary. */
    if(api_depth){pthread_mutex_lock(&mutex);api_depth=0;--api_users;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);}
    window_enter();
    message_queue *q=opaque;ANativeWindow *release=NULL;const FrostpunkAndroidHost *host;void *token;uint16_t *titles[WINDOW_LIMIT];unsigned title_count=0;
    pthread_mutex_lock(&mutex);WINDOW_TRACE("WQ_DESTROY tid=%u pending=%u\n",q->tid,q->count);q->active=0;q->count=0;q->quit=0;host=platform;token=q->event;q->event=NULL;
    for(unsigned i=0;i<window_count;++i)if(windows[i].active && windows[i].queue==q) {
        guest_window *w=&windows[i];w->active=0;w->track_leave=0;w->sdl_window_data=0;--w->cls->windows;if(w->native)release=w->native;w->native=NULL;titles[title_count++]=w->title;w->title=NULL;w->title_length=0;if(top_window==w){top_window=NULL;release_scans_locked(milliseconds());}
    }
    pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
    if(release && host)host->release_window(release);
    for(unsigned i=0;i<title_count;++i)free(titles[i]);
    if(token)win64_kernel_queue_event_destroy(token);stop_unused_pump();window_leave();
}
static void queue_initialize(void) { if(pthread_key_create(&queue_key,queue_cleanup))window_stop("thread queue key"); }
static message_queue *queue_locked(void) {
    if(pthread_once(&queue_once,queue_initialize))window_stop("thread queue initialization");
    message_queue *q=pthread_getspecific(queue_key);
    if(q && q->active)return q;
    for(unsigned i=0;i<QUEUE_LIMIT;++i)if(!queues[i].active) {
        /* Explicit virtual touch-to-mouse profile starts the thread's cursor
         * display count at zero; this does not assert a physical Android mouse. */
        q=&queues[i];memset(q,0,sizeof(*q));q->active=1;q->tid=thread_id();q->thread=pthread_self();
        WINDOW_TRACE("WQ_CREATE tid=%u slot=%u\n",q->tid,i);
        if(pthread_setspecific(queue_key,q))window_stop("thread queue attach");return q;
    }
    window_stop("thread queue capacity");
}
static void notify(void) {
    const FrostpunkAndroidHost *host;pthread_mutex_lock(&mutex);pthread_cond_broadcast(&changed);host=platform;pthread_mutex_unlock(&mutex);
    if(host)host->wake(host->context);
}
static void queue_signal_locked(message_queue *q) {
    if(q->event)win64_kernel_queue_event_set(q->event,q->waiting && ((q->new_bits&q->wake_mask)||host_stopping));
}
static uint32_t message_bits(unsigned kind,uint32_t message) {
    if((kind&KIND_MASK)==POSTED)return 0x108; /* Posted key/mouse IDs remain posted messages. */
    if(message>=WM_KEYDOWN && message<=WM_SYSCHAR)return 1;
    if(message==WM_MOUSEMOVE)return 2;
    if(message>=WM_LBUTTONDOWN && message<=WM_MOUSEHWHEEL)return 4;
    return 0x108;
}
static int enqueue_locked(message_queue *q,uint64_t hwnd,uint32_t msg,uint64_t wp,uint64_t lp,uint32_t time) {
    if(msg==WM_QUIT){q->quit=1;q->exit_code=(uint32_t)wp;q->new_bits|=0x108;queue_signal_locked(q);pthread_cond_broadcast(&changed);return 1;}
    if(q->count==MESSAGE_LIMIT)return 0;
    q->touch_tickets[q->count]=0;
    q->kinds[q->count]=NATIVE_EVENT;
    q->messages[q->count++]=(guest_msg){
        .pad=queued_cursor_kind?(contact_serial<<2)|queued_cursor_kind:0,
        .reserved=queued_cursor_kind?contact_origin:0,
        .hwnd=hwnd,.message=msg,.wp=wp,.lp=lp,.time=time,.x=mouse_x,.y=mouse_y};
    q->new_bits|=message_bits(NATIVE_EVENT,msg);queue_signal_locked(q);
    pthread_cond_broadcast(&changed);return 1;
}
static int post_locked(message_queue *q,uint64_t hwnd,uint32_t msg,uint64_t wp,uint64_t lp,uint32_t time) {
    /* PostQuitMessage is a low-priority queue flag. A directly posted WM_QUIT
     * is an ordinary FIFO message retaining its HWND/lParam and filters. */
    if(q->count==MESSAGE_LIMIT)return 0;q->touch_tickets[q->count]=0;q->kinds[q->count]=POSTED;
    q->messages[q->count++]=(guest_msg){.hwnd=hwnd,.message=msg,.wp=wp,.lp=lp,.time=time,.x=mouse_x,.y=mouse_y};
    q->new_bits|=0x108;queue_signal_locked(q);
    pthread_cond_broadcast(&changed);return 1;
}
static void event_locked(guest_window *w,uint32_t msg,uint64_t wp,uint64_t lp,uint32_t time) {
    if(!enqueue_locked(w->queue,(uintptr_t)w,msg,wp,lp,time))window_stop("native input message queue overflow");
}
static void synthetic_locked(guest_window *w,uint32_t msg,uint64_t wp,uint64_t lp,uint32_t time) {
    event_locked(w,msg,wp,lp,time);
    w->queue->kinds[w->queue->count-1]|=SYNTHETIC;
}
/* Negative means replacement with no focus loss. Keep queued releases.
 * Positive means focus loss. Discard stale activation messages too. */
static void cancel_input_locked(int focus_change){
    touch_reset_locked();
    memset(async_keys,0,sizeof(async_keys));memset(async_pressed,0,sizeof(async_pressed));
    uint32_t time=milliseconds();
    for(unsigned i=0;i<3;++i){unsigned mask=(unsigned[]){1u,2u,16u}[i];if(mouse_buttons&mask)push_edge_locked(1,12u+i,0,time);}
    release_scans_locked(time);physical_mouse_buttons=overlay_mouse_buttons=gesture_mouse_buttons=0;mouse_buttons=0;primary_pointer=-1;delivered_touch=completed_touch=0;pointer_outside=1;
    for(unsigned n=0;n<QUEUE_LIMIT;++n){message_queue *q=&queues[n];if(!q->active)continue;
        memset(q->keys,0,sizeof(q->keys));unsigned kept=0;
        q->new_bits&=~7u;
        for(unsigned i=0;i<q->count;++i){guest_msg *m=&q->messages[i];
            int input=(m->message>=WM_KEYDOWN&&m->message<=WM_SYSCHAR)||m->message==WM_MOUSEMOVE
                ||(m->message>=WM_LBUTTONDOWN&&m->message<=WM_MOUSEHWHEEL)||m->message==WM_MOUSELEAVE;
            int stale_focus=(q->kinds[i]&KIND_MASK)==NATIVE_EVENT&&(m->message==WM_SETFOCUS||(m->message==WM_ACTIVATE&&m->wp==1));
            if(focus_change<0 && (m->message==WM_KEYUP||m->message==WM_SYSKEYUP||
               m->message==WM_LBUTTONUP||m->message==WM_RBUTTONUP||m->message==WM_MBUTTONUP))
                q->new_bits|=message_bits(q->kinds[i],m->message);
            else if(input||(focus_change>0 && stale_focus))continue;
            q->messages[kept]=*m;q->kinds[kept]=q->kinds[i];q->touch_tickets[kept]=0;++kept;
        }
        q->count=kept;if(!kept&&!q->quit)q->new_bits=0;queue_signal_locked(q);
    }
}
void win64_window_ime_key(uint32_t key,uint32_t scan){
    window_enter();pthread_mutex_lock(&mutex);guest_window *w=top_window;
    if(w&&w->native&&w->visible&&!w->iconic&&w->focused){
        uint64_t lp=1|((uint64_t)(scan&255)<<16)|((scan&0xff00)?UINT64_C(1)<<24:0);uint32_t time=milliseconds();
        event_locked(w,WM_KEYDOWN,key,lp,time);event_locked(w,WM_KEYUP,key,lp|(UINT64_C(3)<<30),time);
    }
    pthread_mutex_unlock(&mutex);window_leave();
}
static int pointer_inside_locked(const guest_window *w) {
    return w->active && !w->destroying && !w->message_only && w->native && w->visible && !w->iconic &&
        !pointer_outside && mouse_x>=0 && mouse_y>=0 && mouse_x<w->width && mouse_y<w->height;
}
static void mouse_leave_locked(guest_window *w,uint32_t time) {
    if(w->track_leave && !pointer_inside_locked(w)) {
        w->track_leave=0;
        if(!post_locked(w->queue,(uintptr_t)w,WM_MOUSELEAVE,0,0,time))window_stop("mouse leave message queue overflow");
    }
}
static uint16_t *copy_name(uint64_t address,size_t maximum) {
    if(address<65536)return NULL;size_t length=0;
    for(;length<maximum;++length){uint16_t unit;memcpy(&unit,win64_pointer(address+length*2,2,0),2);if(!unit)break;}
    if(length==maximum)return NULL;uint64_t copy=win64_alloc((length+1)*2,0);if(!copy)return NULL;
    memcpy(win64_pointer(copy,(length+1)*2,1),win64_pointer(address,(length+1)*2,0),(length+1)*2);return (uint16_t*)(uintptr_t)copy;
}
/* shortcut: window titles are owned UTF16 state, with a 32767-unit bound.
 * No Android Activity-title ABI or locale conversion is implied. Preserve
 * opaque Windows code units; add a larger capture profile only when needed. */
static int copy_title(uint64_t address,uint16_t **copy,uint32_t *length) {
    *copy=NULL;*length=0;if(!address)return 1;
    uint32_t n=0;
    for(;n<32768;++n){uint16_t unit;if(address>UINT64_MAX-(uint64_t)n*2)window_stop("title address overflow");memcpy(&unit,win64_pointer(address+(uint64_t)n*2,2,0),2);if(!unit)break;}
    if(n==32768)window_stop("title exceeds 32767 UTF16 units");if(!n)return 1;
    uint16_t *text=malloc(((size_t)n+1)*2);if(!text)return 0;
    memcpy(text,win64_pointer(address,(size_t)n*2,0),(size_t)n*2);text[n]=0;*copy=text;*length=n;return 1;
}
static uint64_t widen_ansi(uint64_t address,size_t maximum);
static void narrow_title(char *out,const uint16_t *wide,size_t length) {
    for(size_t i=0;i<length;++i)out[i]=wide[i]<=255?(char)wide[i]:'?';
    out[length]=0;
}
static uint64_t title_message(CPU *cpu,uint32_t message,uint64_t address,int ansi) {
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(cpu->rcx);pthread_mutex_unlock(&mutex);
    if(!w)return failure(1400,0);
    if(message==WM_SETTEXT){
        uint64_t wide=0;
        if(ansi && address){
            wide=address>=65536?widen_ansi(address,32768):0;
            if(!wide)return failure(87,0);
            address=wide;
        }
        uint16_t *text;uint32_t length;
        int copied=copy_title(address,&text,&length);
        win64_free(wide);
        if(!copied)return failure(8,0);
        pthread_mutex_lock(&mutex);w=window_locked(cpu->rcx);uint16_t *old=NULL;
        if(w){old=w->title;w->title=text;w->title_length=length;}pthread_mutex_unlock(&mutex);
        if(!w){free(text);return failure(1400,0);}free(old);return 1;
    }
    pthread_mutex_lock(&mutex);w=window_locked(cpu->rcx);
    if(!w){pthread_mutex_unlock(&mutex);return failure(1400,0);}
    if(message==WM_GETTEXTLENGTH){uint32_t length=w->title_length;pthread_mutex_unlock(&mutex);return length;}
    uint64_t capacity=cpu->r8;if(!capacity){pthread_mutex_unlock(&mutex);return 0;}
    uint32_t length=w->title_length;if(capacity<=(uint64_t)length)length=(uint32_t)(capacity-1);
    uint16_t *text=malloc(((size_t)length+1)*2);
    if(text){if(length)memcpy(text,w->title,(size_t)length*2);text[length]=0;}pthread_mutex_unlock(&mutex);
    if(!text)return failure(8,0);
    if(ansi)narrow_title(win64_pointer(address,(size_t)length+1,1),text,length);
    else memcpy(win64_pointer(address,((size_t)length+1)*2,1),text,((size_t)length+1)*2);
    free(text);return length;
}
static int equal_name(uint64_t left,uint64_t right) {
    for(unsigned i=0;i<256;++i){uint16_t a,b;memcpy(&a,win64_pointer(left+i*2,2,0),2);memcpy(&b,win64_pointer(right+i*2,2,0),2);
        if(a>='A'&&a<='Z')a+='a'-'A';if(b>='A'&&b<='Z')b+='a'-'A';if(a!=b)return 0;if(!a)return 1;}
    return 0;
}
static window_class *class_locked(uint64_t instance,uint64_t name) {
    for(unsigned i=0;i<class_count;++i){window_class *c=&classes[i];if(!c->active || (instance && c->data.instance!=instance))continue;
        if(name<65536?name==c->atom:equal_name(name,c->data.name))return c;}
    return NULL;
}
static uint64_t invoke(CPU *cpu,uint64_t target,uint64_t hwnd,uint32_t message,uint64_t wp,uint64_t lp) {
    if(!target)window_stop("NULL guest WNDPROC");CPU saved=*cpu;
    if(saved.rsp<64)window_stop("WNDPROC guest stack underflow");uint64_t frame=(saved.rsp-48)&~UINT64_C(15);
    win64_pointer(frame-8,56,1);cpu->rsp=frame;cpu->rcx=hwnd;cpu->rdx=message;cpu->r8=wp;cpu->r9=lp;
    uint64_t outer=activating_hwnd;int active=activating;
    if(message==WM_ACTIVATE){activating_hwnd=hwnd;activating=(uint16_t)wp!=0;}
    push64(cpu,UINT64_C(0xe5ed0000));dispatch(cpu,target);if(cpu->rsp!=frame)window_stop("WNDPROC Win64 shadow/return stack imbalance");
    activating_hwnd=outer;activating=active;
    uint64_t result=cpu->rax;*cpu=saved;return result;
}
static uint64_t send(CPU *cpu,uint64_t hwnd,uint32_t message,uint64_t wp,uint64_t lp) {
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);uint64_t proc=w?w->proc:0;int own=w && w->queue->tid==thread_id();pthread_mutex_unlock(&mutex);
    if(!w)return failure(1400,0);if(!own)return failure(50,0);return invoke(cpu,proc,hwnd,message,wp,lp);
}
static uint64_t destroy(CPU *cpu,uint64_t hwnd) {
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);
    if(!w){pthread_mutex_unlock(&mutex);return failure(1400,0);}
    if(w->queue->tid!=thread_id()){pthread_mutex_unlock(&mutex);return failure(5,0);}
    if(w->destroying){pthread_mutex_unlock(&mutex);return failure(1400,0);}
    w->destroying=1;w->track_leave=0;pthread_mutex_unlock(&mutex);
    send(cpu,hwnd,WM_DESTROY,0,0);send(cpu,hwnd,WM_NCDESTROY,0,0);
    pthread_mutex_lock(&mutex);ANativeWindow *native=w->native;const FrostpunkAndroidHost *host=platform;uint16_t *title=w->title;
    w->native=NULL;w->active=0;w->sdl_window_data=0;w->title=NULL;w->title_length=0;--w->cls->windows;if(top_window==w){top_window=NULL;release_scans_locked(milliseconds());}pthread_mutex_unlock(&mutex);
    free(title);if(native)host->release_window(native);return 1;
}
void win64_window_configure(const FrostpunkAndroidHost *host) {
    if(host && (host->abi_version!=1 || host->struct_size<FP_ANDROID_HOST_BASE_SIZE || !host->acquire_window || !host->release_window ||
       !host->poll_event || !host->wait || !host->wake || !host->is_stopping))window_stop("Android host ABI1 callbacks");
    if(api_depth)window_stop("reconfigure inside USER32 operation");
    pthread_mutex_lock(&configuration_mutex);pthread_mutex_lock(&mutex);if(top_window)window_stop("reconfigure with a live HWND");
    if(api_users)window_stop("reconfigure with an active USER32 operation");
    host_reconfiguring=1;pthread_mutex_unlock(&mutex);
    pthread_mutex_lock(&pump_lifecycle);
    stop_pump_locked();pthread_mutex_lock(&pump_mutex);pthread_mutex_lock(&mutex);
    touch_reset_locked();
    memset(&platform_storage,0,sizeof platform_storage);
    if(host)memcpy(&platform_storage,host,host->struct_size<sizeof platform_storage?host->struct_size:sizeof platform_storage);
    platform=host?&platform_storage:NULL;pump_input_valid=0;host_stopping=host_focus=0;primary_pointer=-1;physical_mouse_buttons=overlay_mouse_buttons=gesture_mouse_buttons=0;mouse_buttons=0;pointer_outside=0;delivered_touch=completed_touch=0;memset(async_keys,0,sizeof(async_keys));memset(async_pressed,0,sizeof(async_pressed));release_scans_locked(milliseconds());
    host_reconfiguring=0;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);pthread_mutex_unlock(&pump_mutex);pthread_mutex_unlock(&pump_lifecycle);pthread_mutex_unlock(&configuration_mutex);
}
ANativeWindow *win64_window_acquire(uint64_t hwnd,uint64_t *generation) {
    window_enter();
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);const FrostpunkAndroidHost *host=platform;int eligible=w&&!w->destroying&&!w->message_only&&!host_stopping;pthread_mutex_unlock(&mutex);
    if(!eligible || !host){window_leave();return NULL;}ANativeWindow *native=host->acquire_window(host->context,generation);
    pthread_mutex_lock(&mutex);eligible=w->active&&!w->destroying&&!w->message_only&&!host_stopping;pthread_mutex_unlock(&mutex);
    if(!eligible && native){host->release_window(native);native=NULL;}window_leave();return native;
}
void win64_window_release(ANativeWindow *window) {if(window){window_enter();pthread_mutex_lock(&mutex);const FrostpunkAndroidHost *host=platform;pthread_mutex_unlock(&mutex);if(!host)window_stop("release without host");host->release_window(window);window_leave();}}

static unsigned virtual_key(unsigned key) {
    if(key>=AKEYCODE_A && key<=AKEYCODE_Z)return 'A'+key-AKEYCODE_A;
    if(key>=AKEYCODE_0 && key<=AKEYCODE_9)return '0'+key-AKEYCODE_0;
    if(key>=AKEYCODE_F1 && key<=AKEYCODE_F12)return 0x70+key-AKEYCODE_F1;
    switch(key) {
        case AKEYCODE_BACK:case AKEYCODE_ESCAPE:return 0x1b;case AKEYCODE_ENTER:case AKEYCODE_NUMPAD_ENTER:return 13;
        case AKEYCODE_TAB:return 9;case AKEYCODE_SPACE:return 32;case AKEYCODE_DEL:return 8;case AKEYCODE_FORWARD_DEL:return 0x2e;
        case AKEYCODE_DPAD_LEFT:return 0x25;case AKEYCODE_DPAD_UP:return 0x26;case AKEYCODE_DPAD_RIGHT:return 0x27;case AKEYCODE_DPAD_DOWN:return 0x28;
        case AKEYCODE_SHIFT_LEFT:case AKEYCODE_SHIFT_RIGHT:return 0x10;case AKEYCODE_CTRL_LEFT:case AKEYCODE_CTRL_RIGHT:return 0x11;
        case AKEYCODE_ALT_LEFT:case AKEYCODE_ALT_RIGHT:return 0x12;case AKEYCODE_CAPS_LOCK:return 0x14;case AKEYCODE_NUM_LOCK:return 0x90;
        case AKEYCODE_SCROLL_LOCK:return 0x91;case AKEYCODE_MOVE_HOME:return 0x24;case AKEYCODE_MOVE_END:return 0x23;
        case AKEYCODE_PAGE_UP:return 0x21;case AKEYCODE_PAGE_DOWN:return 0x22;case AKEYCODE_INSERT:return 0x2d;
        case AKEYCODE_MINUS:return 0xbd;case AKEYCODE_EQUALS:return 0xbb;case AKEYCODE_LEFT_BRACKET:return 0xdb;
        case AKEYCODE_RIGHT_BRACKET:return 0xdd;case AKEYCODE_BACKSLASH:return 0xdc;case AKEYCODE_SEMICOLON:return 0xba;
        case AKEYCODE_APOSTROPHE:return 0xde;case AKEYCODE_COMMA:return 0xbc;case AKEYCODE_PERIOD:return 0xbe;
        case AKEYCODE_SLASH:return 0xbf;case AKEYCODE_GRAVE:return 0xc0;default:return 0;
    }
}
static unsigned windows_scan(unsigned key) {
    /* The Android event carries a Linux evdev scan, which is not the Win32
     * Set-1 scan namespace. This module declares a bounded US keyboard map. */
    static const uint8_t letters[]={0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c};
    if(key>=AKEYCODE_A && key<=AKEYCODE_Z)return letters[key-AKEYCODE_A];
    if(key==AKEYCODE_0)return 0x0b;if(key>=AKEYCODE_1 && key<=AKEYCODE_9)return 2+key-AKEYCODE_1;
    if(key>=AKEYCODE_F1 && key<=AKEYCODE_F10)return 0x3b+key-AKEYCODE_F1;
    switch(key) {
        case AKEYCODE_BACK:case AKEYCODE_ESCAPE:return 1;case AKEYCODE_ENTER:return 0x1c;case AKEYCODE_NUMPAD_ENTER:return 0xe01c;
        case AKEYCODE_TAB:return 0x0f;case AKEYCODE_SPACE:return 0x39;case AKEYCODE_DEL:return 0x0e;case AKEYCODE_FORWARD_DEL:return 0xe053;
        case AKEYCODE_DPAD_LEFT:return 0xe04b;case AKEYCODE_DPAD_UP:return 0xe048;case AKEYCODE_DPAD_RIGHT:return 0xe04d;case AKEYCODE_DPAD_DOWN:return 0xe050;
        case AKEYCODE_SHIFT_LEFT:return 0x2a;case AKEYCODE_SHIFT_RIGHT:return 0x36;case AKEYCODE_CTRL_LEFT:return 0x1d;case AKEYCODE_CTRL_RIGHT:return 0xe01d;
        case AKEYCODE_ALT_LEFT:return 0x38;case AKEYCODE_ALT_RIGHT:return 0xe038;case AKEYCODE_CAPS_LOCK:return 0x3a;case AKEYCODE_NUM_LOCK:return 0x45;
        case AKEYCODE_SCROLL_LOCK:return 0x46;case AKEYCODE_MOVE_HOME:return 0xe047;case AKEYCODE_MOVE_END:return 0xe04f;
        case AKEYCODE_PAGE_UP:return 0xe049;case AKEYCODE_PAGE_DOWN:return 0xe051;case AKEYCODE_INSERT:return 0xe052;
        case AKEYCODE_MINUS:return 0x0c;case AKEYCODE_EQUALS:return 0x0d;case AKEYCODE_LEFT_BRACKET:return 0x1a;
        case AKEYCODE_RIGHT_BRACKET:return 0x1b;case AKEYCODE_BACKSLASH:return 0x2b;case AKEYCODE_SEMICOLON:return 0x27;
        case AKEYCODE_APOSTROPHE:return 0x28;case AKEYCODE_COMMA:return 0x33;case AKEYCODE_PERIOD:return 0x34;
        case AKEYCODE_SLASH:return 0x35;case AKEYCODE_GRAVE:return 0x29;case AKEYCODE_F11:return 0x57;case AKEYCODE_F12:return 0x58;default:return 0;
    }
}
int prey_render_scaled(int value);   /* android/app/app.c: the render scale applied to window sizes */
static uint64_t point_parameter(int32_t x,int32_t y) { return (uint16_t)x|((uint32_t)(uint16_t)y<<16); }
static uint32_t button_parameter(uint32_t meta) {return mouse_buttons|((meta&AMETA_SHIFT_ON)?4:0)|((meta&AMETA_CTRL_ON)?8:0);}
static int32_t coordinate(float value,float scale) {
    double result=(double)value*scale;if(!isfinite(result) || result<INT32_MIN || result>INT32_MAX)window_stop("Android input coordinate");return (int32_t)floor(result+.5);
}
/* From the Android window to the guest's client area. In a window of another shape the renderer leaves black bars
 * around the picture: returns 0 for a point on them and moves it to the nearest edge, so that a drag which began
 * in the picture ends there. Nothing may be pressed by a point on a bar. */
static int picture_point(const guest_window *w,const FrostpunkAndroidEvent *event,int window_w,int window_h,int32_t *x,int32_t *y) {
    int left,top,width,height;char off[PROP_VALUE_MAX];
    if(!prey_present_fit(window_w,window_h,(int)w->width,(int)w->height,&left,&top,&width,&height) ||
       (__system_property_get("debug.prey.rdvk_bars",off) && !strcmp(off,"0"))) {
        *x=coordinate(event->x,window_w>0?(float)w->width/window_w:1);*y=coordinate(event->y,window_h>0?(float)w->height/window_h:1);
        return 1;
    }
    float px=event->x-left,py=event->y-top;
    *x=coordinate(fmaxf(0,fminf(px,width)),(float)w->width/width);if(*x>=(int32_t)w->width)*x=(int32_t)w->width-1;
    *y=coordinate(fmaxf(0,fminf(py,height)),(float)w->height/height);if(*y>=(int32_t)w->height)*y=(int32_t)w->height-1;
    return px>=0 && py>=0 && px<width && py<height;
}
/* Touch on the original menus (the touch controls own the screen in play).
 * A contact first only moves the pointer (hover). Then:
 *   lifted within the slop            a left click at the contact (M1)
 *   moved vertically past the slop    the list scrolls: wheel notches, no click (M6)
 *   moved sideways, or held 350 ms    a left-button drag from the contact (sliders, inventory)
 *   a second finger while undecided   a right click at the first contact when both lift (M5)
 * Park after 200 ms so hover tooltips clear after release. The movie reads
 * the queued event's source independently of this cosmetic cursor move. */
enum {TOUCH_IDLE,TOUCH_PENDING,TOUCH_DRAG,TOUCH_SCROLL};
int prey_info_popups(void) __attribute__((weak));
static int tutorial_outside;
static int touch_state=TOUCH_IDLE,touch_pointer=-1,touch_second,touch_bar;
static int32_t touch_x0,touch_y0,touch_last_y;
static uint32_t touch_t0;
static float touch_wheel_rest;
static int32_t park_x=-1,park_y=-1;   /* last real-mouse position */
static _Atomic uint32_t park_due;              /* ms: when the pointer leaves the last touch (0 none) */
void prey_physical_pad_input(void) {
    park_due=0;
    atomic_store(&phone_camera,0);
    if(atomic_exchange(&delivered_cursor,0))fprintf(stderr,"PREY_TOUCH_TILT pad\n");
}
static int touch_trace;
static void touch_message_trace(unsigned msg,int32_t x,int32_t y,uint32_t time){
    if(touch_trace)fprintf(stderr,"PREY_TOUCH msg=0x%x game=%d,%d time=%u\n",msg,x,y,time);
}
#define TOUCH_HOLD_MS 350u
static void touch_button_locked(guest_window *w,unsigned mask,int down,int32_t x,int32_t y,uint32_t time){
    static const unsigned masks[]={1,2,16},downs[]={WM_LBUTTONDOWN,WM_RBUTTONDOWN,WM_MBUTTONDOWN},ups[]={WM_LBUTTONUP,WM_RBUTTONUP,WM_MBUTTONUP},keys[]={1,2,4};
    for(unsigned i=0;i<3;++i)if(masks[i]==mask){
        uint32_t before=mouse_buttons;
        mouse_buttons=source_buttons(2,down?gesture_mouse_buttons|mask:gesture_mouse_buttons&~mask);
        if (!((before^mouse_buttons)&mask)) continue;
        down=!!(mouse_buttons&mask);
        async_keys[keys[i]]=down?0x80:0;if(down)async_pressed[keys[i]]=1;
        push_edge_locked(1,12u+i,down?0x80u:0u,time);
        touch_message_trace(down?downs[i]:ups[i],x,y,time);
        event_locked(w,down?downs[i]:ups[i],mouse_buttons,point_parameter(x,y),time);
    }
}
static void touch_move_locked(guest_window *w,int32_t x,int32_t y,uint32_t time){
    mouse_x=x;mouse_y=y;pointer_outside=0;
    touch_message_trace(WM_MOUSEMOVE,x,y,time);
    event_locked(w,WM_MOUSEMOVE,mouse_buttons,point_parameter(x,y),time);
}
static void touch_park_locked(guest_window *w,uint32_t time){
    /* Return hover to the last mouse position or the empty corner. */
    int32_t x=park_x,y=park_y;
    if(x<0||y<0||x>=w->width||y>=w->height){x=0;y=0;}
    if(x!=mouse_x||y!=mouse_y){
        queued_cursor_kind=CURSOR_TOUCH;
        touch_move_locked(w,x,y,time);
        queued_cursor_kind=CURSOR_PHYSICAL;
    }
}
/* Velocity in guest pixels per ms. Wheel consumers receive one event per row. */
static int touch_fling_enabled;
static float touch_velocity, touch_notch;
static uint32_t touch_sample_time, fling_tick;
static int32_t touch_sample_y;

static void touch_reset_locked(void) {
    touch_state=TOUCH_IDLE;
    touch_pointer=-1;
    prompt_contact=0;
    contact_kind=CURSOR_TOUCH;
    atomic_store(&delivered_cursor,0);
    touch_velocity=0;
    park_due=0;
}

static void touch_scroll_locked(guest_window *w,float distance,uint32_t time) {
    touch_wheel_rest+=distance;
    while(fabsf(touch_wheel_rest)>=touch_notch) {
        int sign=touch_wheel_rest>0?1:-1;
        touch_wheel_rest-=sign*touch_notch;
        int32_t delta=120*sign;
        if(touch_trace)fprintf(stderr,"PREY_TOUCH msg=0x%x delta=%d phase=%s time=%u\n",
                                WM_MOUSEWHEEL,delta,touch_state==TOUCH_SCROLL?"drag":"fling",time);
        event_locked(w,WM_MOUSEWHEEL,mouse_buttons|((uint32_t)(uint16_t)delta<<16),point_parameter(mouse_x,mouse_y),time);
        mouse_dz+=delta;
        push_edge_locked(1,8,(uint32_t)delta,time);
    }
}

static void touch_scroll_sample_locked(guest_window *w,int32_t y,uint32_t time) {
    touch_scroll_locked(w,(float)(y-touch_last_y),time);
    touch_last_y=y;
    uint32_t dt=time-touch_sample_time;
    if(touch_fling_enabled && dt && y!=touch_sample_y) {
        float speed=(float)(y-touch_sample_y)/dt;
        float weight=(float)dt/(16.f+dt);
        touch_velocity=dt>=100?0:touch_velocity+weight*(speed-touch_velocity);
        touch_sample_time=time;
        touch_sample_y=y;
    }
}

static void touch_gesture_locked(guest_window *w,const FrostpunkAndroidEvent *event,uint32_t time,int *tutorial_back){
    unsigned action=event->action;
    int physical_width=event->width>0?event->width:w->surface_width,physical_height=event->height>0?event->height:w->surface_height;
    int32_t x,y;int inside=picture_point(w,event,physical_width,physical_height,&x,&y);
    if(action==AMOTION_EVENT_ACTION_DOWN){
        char trace[PROP_VALUE_MAX];
        touch_trace=__system_property_get("debug.prey.touch_trace",trace) && !strcmp(trace,"1");
    }
    if(touch_trace && action!=AMOTION_EVENT_ACTION_MOVE && w->width>0 && w->height>0){
        float fit=fminf(w->width/1920.f,w->height/1080.f);
        fprintf(stderr,"PREY_TOUCH action=%u id=%d game=%d,%d client=%dx%d stage_fit=%.1f,%.1f time=%u bar=%d\n",
                action,event->pointer_id,x,y,w->width,w->height,
                (x-w->width*.5f)/fit+960,(y-w->height*.5f)/fit+540,time,!inside);
    }
    /* Preserve the original gesture classification threshold. */
    int32_t slop=w->height>0?w->height/40:12;if(slop<6)slop=6;
    pointer_valid=0;
    if(action==AMOTION_EVENT_ACTION_DOWN){
        if(touch_state!=TOUCH_IDLE && (mouse_buttons&1))touch_button_locked(w,1,0,mouse_x,mouse_y,time);
        touch_state=TOUCH_PENDING;touch_pointer=event->pointer_id;primary_pointer=touch_pointer;touch_second=0;park_due=0;
        ++contact_serial;
        float fit=fminf(w->width/1920.f,w->height/1080.f);
        if(fit>0)contact_origin=(uint32_t)point_parameter(coordinate((x-w->width*.5f)/fit+960.f,1),
                                                          coordinate((y-w->height*.5f)/fit+540.f,1));
        /* Visible panel borders in the movies' fitted 1920x1080 design stage. */
        int popup = prey_info_popups ? prey_info_popups() : 0;
        float half_width = popup == 2 ? 501.f : 800.f;
        float center_y = w->height*.5f + (popup == 2 ? 10.f*fit : 0.f);
        tutorial_outside = popup && fit>0 && (fabsf(x-w->width*.5f)>half_width*fit ||
                            fabsf(y-center_y)>461.f*fit) ? popup : 0;
        /* On a black bar: only closes a help panel, like any tap beside it. */
        touch_bar=!inside;
        if(touch_bar){
            touch_velocity=0;
            if(!tutorial_outside){touch_state=TOUCH_IDLE;touch_pointer=-1;park_due=milliseconds()+200;if(!park_due)park_due=1;}
            return;
        }
        touch_x0=x;touch_y0=y;touch_last_y=y;touch_t0=time;touch_wheel_rest=0;
        char value[PROP_VALUE_MAX];
        touch_fling_enabled=!__system_property_get("debug.prey.touch_fling",value) || strcmp(value,"0")!=0;
        /* SaveLoad.onMouseWheel advances one row. Sprite 157 places them 90 units apart. */
        touch_notch=w->height>0?w->height*(touch_fling_enabled?90.f/1080.f:.06f):40.f;
        touch_sample_y=y;touch_sample_time=time;touch_velocity=0;
        touch_move_locked(w,x,y,time);
        return;
    }
    if(action==AMOTION_EVENT_ACTION_POINTER_DOWN){
        if(touch_state==TOUCH_PENDING)touch_second=1;
        return;
    }
    if(event->pointer_id!=touch_pointer)return;
    if(action==AMOTION_EVENT_ACTION_MOVE){
        if(touch_bar)return;
        int32_t dx=x-touch_x0,dy=y-touch_y0;
        if(!touch_second && contact_kind==CURSOR_TOUCH && touch_state!=TOUCH_SCROLL &&
           abs(dx)>slop && abs(dx)>abs(dy))
            contact_kind=queued_cursor_kind=dx<0?CURSOR_SWIPE_LEFT:CURSOR_SWIPE_RIGHT;
        if(touch_state==TOUCH_PENDING && !touch_second){
            int far=(int64_t)dx*dx+(int64_t)dy*dy>(int64_t)slop*slop;
            if(far && abs(dy)>abs(dx)){
                touch_state=TOUCH_SCROLL;
                if(touch_fling_enabled)touch_move_locked(w,touch_x0,touch_y0,time);
                else touch_last_y=y;
            }
            else if(far || time-touch_t0>=TOUCH_HOLD_MS){
                touch_state=TOUCH_DRAG;
                touch_move_locked(w,touch_x0,touch_y0,time);
                touch_button_locked(w,1,1,touch_x0,touch_y0,time);
            }
        }
        if(touch_state==TOUCH_DRAG)touch_move_locked(w,x,y,time);
        else if(touch_state==TOUCH_SCROLL){
            /* A finger moving up scrolls the list down, as on a phone: wheel toward the user. */
            touch_scroll_sample_locked(w,y,time);
        }
        return;
    }
    if(action==AMOTION_EVENT_ACTION_UP || action==AMOTION_EVENT_ACTION_POINTER_UP || action==AMOTION_EVENT_ACTION_CANCEL){
        if(action!=AMOTION_EVENT_ACTION_CANCEL && touch_state==TOUCH_PENDING){
            unsigned button=touch_second?2:1;
            if(tutorial_outside) {
                *tutorial_back = prey_info_popups && prey_info_popups() == tutorial_outside;
            } else {
                touch_button_locked(w,button,1,touch_x0,touch_y0,time);
                touch_button_locked(w,button,0,touch_x0,touch_y0,time);
            }
        } else if(touch_state==TOUCH_SCROLL && touch_fling_enabled){
            if(action==AMOTION_EVENT_ACTION_UP) {
                touch_scroll_sample_locked(w,y,time);
                if(time-touch_sample_time>64 || fabsf(touch_velocity)<touch_notch/75.f)touch_velocity=0;
                float limit=touch_notch/18.f;
                touch_velocity=fmaxf(-limit,fminf(limit,touch_velocity));
                fling_tick=milliseconds();
            } else touch_velocity=0;
        } else if(touch_state==TOUCH_DRAG){
            touch_button_locked(w,1,0,action==AMOTION_EVENT_ACTION_CANCEL?mouse_x:x,action==AMOTION_EVENT_ACTION_CANCEL?mouse_y:y,time);
        }
        if(touch_state!=TOUCH_IDLE){park_due=milliseconds()+200;if(!park_due)park_due=1;}
        touch_state=TOUCH_IDLE;touch_pointer=-1;primary_pointer=-1;
        mouse_leave_locked(w,time);
    }
}
static void accept_event(const FrostpunkAndroidEvent *event) {
    pthread_mutex_lock(&mutex);const FrostpunkAndroidHost *host=platform;
    int ahead=top_window && event->window_generation>top_window->generation;
    pthread_mutex_unlock(&mutex);
    ANativeWindow *replacement=NULL;uint64_t generation=0;int width=0,height=0;
    if((event->type==FP_ANDROID_WINDOW || ahead) && host) {
        replacement=host->acquire_window(host->context,&generation);
        if(replacement && event->type==FP_ANDROID_WINDOW){width=prey_render_scaled(ANativeWindow_getWidth(replacement));height=prey_render_scaled(ANativeWindow_getHeight(replacement));if(width<0||height<0)window_stop("Android surface dimensions");}
    }
    ANativeWindow *release=NULL;int cancel_input=0,prompt_enter=0,tutorial_back=0;pthread_mutex_lock(&mutex);guest_window *w=top_window;
    /* A controls thread can publish a release between set_window updating
     * the generation and posting WINDOW. Accept it only on the same surface. */
    FrostpunkAndroidEvent current;
    if(ahead && event->type!=FP_ANDROID_WINDOW && w && replacement && replacement==w->native &&
       event->window_generation>w->generation && event->window_generation<=generation){
        current=*event;current.window_generation=w->generation;event=&current;
    }
    uint32_t time=event_milliseconds(event->time_ns);
    if (event->type==FP_ANDROID_CANCEL_INPUT || event->type==FP_ANDROID_FOCUS ||
        (event->type==FP_ANDROID_WINDOW && w && replacement!=w->native) ||
        (event->type==FP_ANDROID_KEY && event->action==AKEY_EVENT_ACTION_DOWN) ||
        (event->type==FP_ANDROID_MOTION && (event->action==AMOTION_EVENT_ACTION_DOWN || event->scroll_y)))
        prey_port_weapon_cycle(0);
    int input_restore=w && host_focus && event->window_generation==w->generation &&
        (event->type==FP_ANDROID_KEY || event->type==FP_ANDROID_TEXT || event->type==FP_ANDROID_MOTION ||
         event->type==FP_ANDROID_PAD_RESTORE);
    /* SDL minimizes fullscreen HWNDs on focus loss; Android foregrounding must restore that virtual HWND. */
    if(w && w->native && w->visible && w->iconic &&
       ((event->type==FP_ANDROID_FOCUS && event->focused) || input_restore)) {
        /* One line per restore. Later samples see iconic cleared and do not log.
         * FOCUS still restores below without this line; size is the posted lParam. */
        if(input_restore){
            const char *reason=event->type==FP_ANDROID_PAD_RESTORE?"pad":event->type==FP_ANDROID_MOTION?"touch":"key";
            fprintf(stderr,"PREY_FOCUS_RESTORE reason=%s iconic=%d focused=%d gen=%llu size=%dx%d\n",
                reason,!!w->iconic,w->focused,(unsigned long long)w->generation,(int)w->width,(int)w->height);
        }
        w->iconic=0;w->style&=~0x20000000u;
        event_locked(w,WM_SIZE,0,point_parameter(w->width,w->height),time);
        if(input_restore && !w->focused){w->focused=1;event_locked(w,WM_ACTIVATE,1,0,time);event_locked(w,WM_SETFOCUS,0,0,time);}
    }
    if(event->type==FP_ANDROID_WINDOW && w) {
        /* acquire_window returns the latest extent. Keep the queue's generation
         * order across consecutive live resizes with input between them. */
        if(replacement && replacement==w->native && event->window_generation && event->window_generation<generation)
            generation=event->window_generation;
        if(generation>=w->generation) {
            /* The renderer needs a generation bump even when only the extent
             * changes. Input belongs to the retained native window itself. */
            if(w->native && w->native!=replacement){
                cancel_input_locked(replacement?-1:1);cancel_input=1;
                w->restore_focus_generation=0;
            }
            if(w->restore_focus_generation)w->restore_focus_generation=generation;
            release=w->native;w->native=replacement;replacement=NULL;w->generation=generation;
            /* Android surface extent is independent of the requested guest
             * client area (and of DXGI's swapchain buffer extent). */
            w->surface_width=width;w->surface_height=height;
            if(!w->native)pointer_outside=1;
            if(w->native && host_focus && w->visible && w->iconic<0){
                w->iconic=0;w->style&=~0x20000000u;
                event_locked(w,WM_SIZE,0,point_parameter(w->width,w->height),time);
            }
            mouse_leave_locked(w,time);
            int focused=host_focus && w->visible && !w->iconic && w->native;
            if(focused && !w->focused)w->restore_focus_generation=generation;
            if(w->focused!=focused){w->focused=focused;event_locked(w,WM_ACTIVATE,focused,0,time);event_locked(w,focused?WM_SETFOCUS:WM_KILLFOCUS,0,0,time);}
        }
    } else if(event->type==FP_ANDROID_CANCEL_INPUT) {
        cancel_input_locked(0); cancel_input=1;
    } else if(event->type==FP_ANDROID_FOCUS) {
        host_focus=!!event->focused;
        int focused=host_focus && w && w->visible && !w->iconic && w->native;
        if(w && w->focused!=focused){w->focused=focused;event_locked(w,WM_ACTIVATE,focused,0,time);event_locked(w,focused?WM_SETFOCUS:WM_KILLFOCUS,0,0,time);}
        if(!host_focus){cancel_input_locked(1);cancel_input=1;if(w)w->restore_focus_generation=0;}
    } else if(event->type==FP_ANDROID_DESTROY) {
        host_stopping=1;release_scans_locked(time);if(w){w->track_leave=0;event_locked(w,WM_CLOSE,0,0,time);}
        for(unsigned i=0;i<QUEUE_LIMIT;++i)if(queues[i].active)enqueue_locked(&queues[i],0,WM_QUIT,0,0,time);
    } else if(w && event->window_generation==w->generation && w->native && w->visible && !w->iconic && w->focused && event->type==FP_ANDROID_TEXT) {
        if(event->keycode && event->keycode<=UINT16_MAX)event_locked(w,WM_CHAR,event->keycode,1,time);
    } else if(w && event->window_generation==w->generation && w->native && w->visible && !w->iconic && w->focused && event->type==FP_ANDROID_KEY) {
        unsigned key=virtual_key(event->keycode);int up=event->action==AKEY_EVENT_ACTION_UP;
        if(key && (up || event->action==AKEY_EVENT_ACTION_DOWN)) {
            if(!up){async_pressed[key]=1;if(!event->repeat && (key==0x14||key==0x90||key==0x91))async_keys[key]^=1;}
            async_keys[key]=(uint8_t)((async_keys[key]&1)|(up?0:0x80));
            int alt=(event->meta&AMETA_ALT_ON)!=0,system=alt || key==0x12 || key==0x79;unsigned scan=windows_scan(event->keycode);
            if(scan)record_scan_locked((scan&127)|((scan&0xff00)?128:0),!up,time);
            /* Android repeat is cumulative; each event here is one uncoalesced
             * Win32 keystroke, whose repeat field must therefore remain one. */
            uint64_t lp=1|((uint64_t)(scan&255)<<16)|((scan&0xff00)?UINT64_C(1)<<24:0)|(alt?UINT64_C(1)<<29:0)|((up||event->repeat)?UINT64_C(1)<<30:0)|(up?UINT64_C(1)<<31:0);
            event_locked(w,system?(up?WM_SYSKEYUP:WM_SYSKEYDOWN):(up?WM_KEYUP:WM_KEYDOWN),key,lp,time);
        }
    } else if(w && event->window_generation==w->generation && w->native && w->visible && !w->iconic && w->focused && event->type==FP_ANDROID_RELATIVE) {
        int32_t dx=coordinate(event->x,1),dy=coordinate(event->y,1);
        if((dx || dy) && (event->source&AINPUT_SOURCE_MOUSE_RELATIVE)==AINPUT_SOURCE_MOUSE_RELATIVE){
            park_due=0;
            atomic_store(&phone_camera,0);
            atomic_store(&delivered_cursor,0);
        }
        if(dx){mouse_dx+=dx;push_edge_locked(1,0,(uint32_t)dx,time);}
        if(dy){mouse_dy+=dy;push_edge_locked(1,4,(uint32_t)dy,time);}
        if(event->scroll_y){
            prey_port_weapon_cycle(event->source == AINPUT_SOURCE_TOUCHSCREEN ? event->pointer_id : 0);
            int32_t delta=coordinate(event->scroll_y,120);
            if(delta>INT16_MAX)delta=INT16_MAX;if(delta<INT16_MIN)delta=INT16_MIN;
            mouse_dz+=delta;push_edge_locked(1,8,(uint32_t)delta,time);
            event_locked(w,WM_MOUSEWHEEL,mouse_buttons|((uint32_t)(uint16_t)delta<<16),point_parameter(mouse_x,mouse_y),time);
        }
        /* Buttons 1 left, 2 right, 4 middle (MK_MBUTTON is 16 in mouse_buttons). */
        unsigned before=mouse_buttons;
        unsigned wanted=source_buttons(event->source == AINPUT_SOURCE_TOUCHSCREEN ? 1 : 0,
            (event->buttons&3u)|((event->buttons&4u)?16u:0u));
        if ((wanted & ~before) && !event->scroll_y) prey_port_weapon_cycle(0);
        if(touch_trace && (dx || dy || (before&19u)!=wanted))
            fprintf(stderr,"PREY_TOUCH relative=%d,%d buttons=%u time=%u\n",dx,dy,wanted,time);
        mouse_buttons=(mouse_buttons&~19u)|wanted;
        const unsigned masks[]={1,2,16},keys[]={1,2,4};
        for(unsigned i=0;i<3;++i)if((before^mouse_buttons)&masks[i]){
            int pressed=(mouse_buttons&masks[i])!=0;
            async_keys[keys[i]]=pressed?0x80:0;
            if(pressed)async_pressed[keys[i]]=1;
            push_edge_locked(1,12u+i,pressed?0x80u:0u,time);
        }
    } else if(w && event->window_generation==w->generation && w->native && w->visible && !w->iconic && event->type==FP_ANDROID_MOTION) {
        int mouse=(event->source&AINPUT_SOURCE_MOUSE)==AINPUT_SOURCE_MOUSE;unsigned action=event->action;
        int touch=!mouse && (event->source&AINPUT_SOURCE_TOUCHSCREEN)==AINPUT_SOURCE_TOUCHSCREEN;
        if(touch){
            if(action==AMOTION_EVENT_ACTION_DOWN){
                prompt_contact=prey_android_submit_key ? prey_any_key_prompts() : 0;
                prompt_tap=prompt_contact;
                prompt_x=event->x;prompt_y=event->y;
                contact_kind=CURSOR_TOUCH;
                if(prompt_contact){park_due=0;touch_velocity=0;}
            }
            if(prompt_contact){
                float dx=event->x-prompt_x,dy=event->y-prompt_y;
                float slop=fmaxf(6.f,event->height/40.f);
                if(action==AMOTION_EVENT_ACTION_POINTER_DOWN || dx*dx+dy*dy>slop*slop)prompt_tap=0;
                prompt_enter=action==AMOTION_EVENT_ACTION_UP && prompt_tap ? (prompt_contact & prey_any_key_prompts()) : 0;
                if(action==AMOTION_EVENT_ACTION_UP || action==AMOTION_EVENT_ACTION_CANCEL)prompt_contact=0;
            }else{
                queued_cursor_kind=contact_kind;
                touch_gesture_locked(w,event,time,&tutorial_back);
                queued_cursor_kind=CURSOR_PHYSICAL;
            }
            goto motion_done;
        }
        if(!mouse)goto motion_done; /* joystick axes: the gamepad path (app.c) owns them */
        touch_velocity=0;park_due=0;
        int chosen=mouse || action==AMOTION_EVENT_ACTION_DOWN || event->pointer_id==primary_pointer;
        if(action==AMOTION_EVENT_ACTION_DOWN && !mouse)primary_pointer=event->pointer_id;
        if(chosen) {
            int physical_width=event->width>0?event->width:w->surface_width,physical_height=event->height>0?event->height:w->surface_height;
            int32_t x,y;int inside=picture_point(w,event,physical_width,physical_height,&x,&y);uint32_t before=mouse_buttons,after=before;
            if(mouse){
                static unsigned bar_buttons;   /* pressed on a black bar: not for the game until released */
                unsigned held=action==AMOTION_EVENT_ACTION_CANCEL?0:
                    (event->buttons&AMOTION_EVENT_BUTTON_PRIMARY?1:0)|(event->buttons&AMOTION_EVENT_BUTTON_SECONDARY?2:0)|(event->buttons&AMOTION_EVENT_BUTTON_TERTIARY?16:0);
                bar_buttons&=held;if(!inside)bar_buttons|=held&~before;
                after=source_buttons(0,held&~bar_buttons);
            }
            else if(action==AMOTION_EVENT_ACTION_DOWN)after|=1;
            else if(action==AMOTION_EVENT_ACTION_UP || action==AMOTION_EVENT_ACTION_POINTER_UP || action==AMOTION_EVENT_ACTION_CANCEL){after&=~1u;primary_pointer=-1;}
            /* Absolute touch drives WM_MOUSEMOVE and clicks, not the DirectInput
             * rotate axes. A real mouse and the FPS relative overlay keep them. */
            if(!mouse || action==AMOTION_EVENT_ACTION_DOWN || action==AMOTION_EVENT_ACTION_HOVER_ENTER)pointer_valid=0;
            if(mouse && pointer_valid){
                int32_t dx=x-mouse_x,dy=y-mouse_y;
                if(dx){mouse_dx+=dx;push_edge_locked(1,0,(uint32_t)dx,time);}
                if(dy){mouse_dy+=dy;push_edge_locked(1,4,(uint32_t)dy,time);}
            } else pointer_valid=mouse;
            mouse_x=x;mouse_y=y;park_x=x;park_y=y;mouse_buttons=after;uint64_t lp=point_parameter(x,y);uint32_t wp=button_parameter(event->meta);
            pointer_outside=action==AMOTION_EVENT_ACTION_HOVER_EXIT || action==AMOTION_EVENT_ACTION_CANCEL;
            unsigned first_message=w->queue->count;
            if(action==AMOTION_EVENT_ACTION_MOVE || action==AMOTION_EVENT_ACTION_HOVER_MOVE || action==AMOTION_EVENT_ACTION_DOWN){
                event_locked(w,WM_MOUSEMOVE,wp,lp,time);
            }
            const unsigned masks[]={1,2,16},down[]={WM_LBUTTONDOWN,WM_RBUTTONDOWN,WM_MBUTTONDOWN},up[]={WM_LBUTTONUP,WM_RBUTTONUP,WM_MBUTTONUP};
            const unsigned keys[]={1,2,4};
            for(unsigned i=0;i<3;++i)if((before^after)&masks[i]){async_keys[keys[i]]=after&masks[i]?0x80:0;if(after&masks[i])async_pressed[keys[i]]=1;push_edge_locked(1,12u+i,(after&masks[i])?0x80u:0u,time);event_locked(w,after&masks[i]?down[i]:up[i],wp,lp,time);}
            if(action==AMOTION_EVENT_ACTION_SCROLL) {
                const float scroll[]={event->scroll_y,event->scroll_x};const unsigned messages[]={WM_MOUSEWHEEL,WM_MOUSEHWHEEL};
                for(unsigned i=0;i<2;++i)if(scroll[i]){int32_t delta=coordinate(scroll[i],120);if(delta<INT16_MIN||delta>INT16_MAX)window_stop("wheel delta range");event_locked(w,messages[i],wp|((uint32_t)(uint16_t)delta<<16),lp,time);
                    if(!i){mouse_dz+=delta;push_edge_locked(1,8,(uint32_t)delta,time);}}
            }
            /* A companion MOVE must not acknowledge a button transition still in the queue. */
            if(w->queue->count>first_message)w->queue->touch_tickets[w->queue->count-1]=event->repeat;
            mouse_leave_locked(w,time);
        }
        motion_done:;
    }
    pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
    if(tutorial_back && prey_android_submit_key){
        if(prey_android_key_pair)prey_android_key_pair(AKEYCODE_ESCAPE);
        else {
        prey_android_submit_key(AKEYCODE_ESCAPE,1);
        prey_android_submit_key(AKEYCODE_ESCAPE,0);
        }
        fprintf(stderr,"PREY_TOUCH_TUTORIAL outside_escape\n");
    }
    if(prompt_enter){
        if(prey_android_key_pair)prey_android_key_pair(AKEYCODE_ENTER);
        else {
        prey_android_submit_key(AKEYCODE_ENTER,1);
        prey_android_submit_key(AKEYCODE_ENTER,0);
        }
        fprintf(stderr,"PREY_TOUCH_%s_ENTER\n",prompt_enter & PREY_PROMPT_POST_LOAD ? "POST_LOAD" : "ATTRACT");
    }
    if(replacement)host->release_window(replacement);if(release)host->release_window(release);
    if(cancel_input){if(frostpunk_mobile_text_cancel)frostpunk_mobile_text_cancel();if(frostpunk_android_cancel_input)frostpunk_android_cancel_input();}
}
static void host_ended(void) {
    pthread_mutex_lock(&mutex);host_stopping=1;release_scans_locked(milliseconds());
    for(unsigned q=0;q<QUEUE_LIMIT;++q)if(queues[q].active){
        if(!queues[q].quit)enqueue_locked(&queues[q],0,WM_QUIT,0,0,milliseconds());else queue_signal_locked(&queues[q]);
    }
    pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
}
static int input_sequence_backend(const FrostpunkAndroidHost *host) {
    return host && host->struct_size>=offsetof(FrostpunkAndroidHost,event_sequence)+sizeof(host->event_sequence)
        && host->event_sequence;
}
static void *pump_main(void *opaque) {
    const FrostpunkAndroidHost *host=opaque;
    while(!atomic_load(&pump_stop)) {
        /* Bounded wait: if a host wake is ever lost, a pump_events requester
         * parked on its ticket is still served within PUMP_RESCUE_MS. */
        struct timespec before,after;clock_gettime(CLOCK_MONOTONIC,&before);
        FrostpunkAndroidEvent event;int status=host->poll_event(host->context,&event,PUMP_RESCUE_MS);
        clock_gettime(CLOCK_MONOTONIC,&after);
        int timed_out=!status && (after.tv_sec-before.tv_sec)*1000+(after.tv_nsec-before.tv_nsec)/1000000>=PUMP_RESCUE_MS;
        if(atomic_load(&pump_stop))break;
        if(status<0){host_ended();break;}
#ifdef FP_WINDOW_TRACE
        {static uint64_t rounds,last_requested;static struct timespec last;++rounds;
            if(after.tv_sec>=last.tv_sec+5){pthread_mutex_lock(&mutex);uint64_t requested=pump_requested;pthread_mutex_unlock(&mutex);
                if(last.tv_sec)WINDOW_TRACE("WINDOW_PUMP_RATE rounds=%llu requests=%llu seconds=%ld\n",(unsigned long long)rounds,(unsigned long long)(requested-last_requested),(long)(after.tv_sec-last.tv_sec));
                rounds=0;last_requested=requested;last=after;}}
#endif
        for(;;) {
            pthread_mutex_lock(&mutex);uint64_t ticket=pump_requested,completed=pump_completed;pthread_mutex_unlock(&mutex);
            if(!status && ticket==completed)break;
            int tracked=input_sequence_backend(host);
            uint64_t input_ticket=tracked?host->event_sequence(host->context):0;
            if(timed_out && atomic_fetch_add(&pump_reports,1)<8)
                fprintf(stderr,"WINDOW_PUMP_LOST_WAKE ticket=%llu completed=%llu\n",(unsigned long long)ticket,(unsigned long long)completed);
            timed_out=0;
            if(status>0)accept_event(&event);
            while(!atomic_load(&pump_stop) && (status=host->poll_event(host->context,&event,0))>0)accept_event(&event);
            if(status<0){host_ended();break;}
            pthread_mutex_lock(&mutex);pump_completed=ticket;int more=pump_requested>ticket;
            if(tracked){pump_input_completed=input_ticket;pump_input_valid=1;}
            pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
            if(!more || atomic_load(&pump_stop))break;
        }
        if(status<0)break;
    }
    return NULL;
}
/* The lifecycle lock serializes join and replacement. Neither the window nor
 * kernel lock may be held across join; host wake is latched by ABI1's provider. */
static void stop_pump_locked(void) {
    if(!atomic_load(&pump_running))return;
    pthread_mutex_lock(&mutex);const FrostpunkAndroidHost *host=platform;atomic_store(&pump_stop,1);pthread_mutex_unlock(&mutex);
    if(pthread_equal(pthread_self(),pump_thread))window_stop("event pump self join");
    host->wake(host->context);if(pthread_join(pump_thread,NULL))window_stop("event pump join");
    pthread_mutex_lock(&mutex);atomic_store(&pump_running,0);pump_input_valid=0;pump_completed=pump_requested;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
}
static void stop_unused_pump(void) {
    pthread_mutex_lock(&pump_lifecycle);pthread_mutex_lock(&mutex);int active=0;
    for(unsigned i=0;i<QUEUE_LIMIT;++i)active|=queues[i].active;
    pthread_mutex_unlock(&mutex);if(!active)stop_pump_locked();pthread_mutex_unlock(&pump_lifecycle);
}
static int start_pump(void) {
    if(atomic_load(&pump_running))return 1;
    int result=1;pthread_mutex_lock(&pump_lifecycle);pthread_mutex_lock(&pump_mutex);pthread_mutex_lock(&mutex);
    if(platform && !host_stopping && !atomic_load(&pump_running)) {
        atomic_store(&pump_stop,0);atomic_store(&pump_running,1);
        if(pthread_create(&pump_thread,NULL,pump_main,(void*)platform)){atomic_store(&pump_running,0);win64_set_error(8);result=0;}
    }
    pthread_mutex_unlock(&mutex);pthread_mutex_unlock(&pump_mutex);pthread_mutex_unlock(&pump_lifecycle);return result;
}
static void pump_events(int timeout) {
    /* A synchronous Peek still observes queued native input. Ask the sole
     * consumer to drain once; the generation barrier never polls a timer.
     * Concurrent callers share a round: holding pump_lifecycle across the
     * wait let worker threads that Peek in loops re-take it before a woken
     * waiter ran, starving that thread (startup stalls). Stop completes
     * every ticket, and the window lock orders tickets against it. */
    if(atomic_load(&pump_running)) {
        pthread_mutex_lock(&mutex);
        if(!atomic_load(&pump_running)){pthread_mutex_unlock(&mutex);pump_events(timeout);return;}
        const FrostpunkAndroidHost *host=platform;
        int tracked=input_sequence_backend(host);
        if(tracked){
            pthread_mutex_unlock(&mutex);uint64_t input_ticket=host->event_sequence(host->context);
            pthread_mutex_lock(&mutex);
            if(!atomic_load(&pump_running)){pthread_mutex_unlock(&mutex);pump_events(timeout);return;}
            /* A matching checkpoint covers every earlier publication, including
             * an event already popped by the consumer but not yet delivered. */
            if(pump_input_valid && input_ticket==pump_input_completed){pthread_mutex_unlock(&mutex);return;}
        }
        uint64_t ticket=++pump_requested;pthread_mutex_unlock(&mutex);
        host->wake(host->context);pthread_mutex_lock(&mutex);
        struct timespec deadline;clock_gettime(CLOCK_MONOTONIC,&deadline);++deadline.tv_sec;
        int wakes=0,timeouts=0;
        while(atomic_load(&pump_running) && !host_stopping && pump_completed<ticket) {
            /* A condvar signalled for every posted input must not keep Peek
             * inside this wait: SyncMainWithRender only re-reads m_nFlush
             * after PeekMessage returns. Give the ticket a short time, then
             * let the caller observe the queue that already exists. */
            int rc=pthread_cond_clockwait(&changed,&mutex,CLOCK_MONOTONIC,&deadline);
            if(pump_completed>=ticket)break;
            if(rc==0){
                if(++wakes<64)continue;
                if(atomic_fetch_add(&pump_reports,1)<8)
                    fprintf(stderr,"PREY_PUMP_GIVEUP reason=signaled wakes=%d ticket=%llu completed=%llu\n",
                        wakes,(unsigned long long)ticket,(unsigned long long)pump_completed);
                break;
            }
            if(rc!=ETIMEDOUT){
                if(atomic_fetch_add(&pump_reports,1)<8)
                    fprintf(stderr,"PREY_PUMP_GIVEUP reason=%d ticket=%llu completed=%llu\n",
                        rc,(unsigned long long)ticket,(unsigned long long)pump_completed);
                break;
            }
            /* Safety net: a ticket open for a second means a lost wake or a
             * damaged counter; report it, keep the counter at the ticket and
             * wake the pump again. Two misses and Peek returns anyway. */
            if(atomic_fetch_add(&pump_reports,1)<8)fprintf(stderr,"WINDOW_PUMP_STALL ticket=%llu requested=%llu completed=%llu\n",
                (unsigned long long)ticket,(unsigned long long)pump_requested,(unsigned long long)pump_completed);
            if(++timeouts>=2){
                if(atomic_fetch_add(&pump_reports,1)<8)
                    fprintf(stderr,"PREY_PUMP_GIVEUP reason=timeout ticket=%llu completed=%llu\n",
                        (unsigned long long)ticket,(unsigned long long)pump_completed);
                break;
            }
            if(pump_requested<ticket)pump_requested=ticket;
            clock_gettime(CLOCK_MONOTONIC,&deadline);++deadline.tv_sec;
            pthread_mutex_unlock(&mutex);host->wake(host->context);pthread_mutex_lock(&mutex);
        }
        pthread_mutex_unlock(&mutex);return;
    }
    pthread_mutex_lock(&pump_mutex);if(atomic_load(&pump_running)){pthread_mutex_unlock(&pump_mutex);pump_events(timeout);return;}
    pthread_mutex_lock(&mutex);const FrostpunkAndroidHost *host=platform;pthread_mutex_unlock(&mutex);
    if(host) {
        for(unsigned i=0;i<MESSAGE_LIMIT;++i) {
            FrostpunkAndroidEvent event;int status=host->poll_event(host->context,&event,i?0:timeout);
            if(status>0)accept_event(&event);
            else {if(status<0)host_ended();break;}
        }
    }
    pthread_mutex_unlock(&pump_mutex);
}
static uint64_t register_class(CPU *cpu,int extended,int ansi) {
    class_ex data={.size=80};uint64_t input=win64_argument(cpu,0);
    if(extended){memcpy(&data,win64_pointer(input,80,0),80);if(data.size!=80)return failure(87,0);}
    else {class_plain plain;memcpy(&plain,win64_pointer(input,72,0),72);data.style=plain.style;memcpy(&data.proc,&plain.proc,64);}
    if(!data.proc || data.class_extra<0 || data.window_extra<0)return failure(87,0);
    if(data.class_extra>4096 || data.window_extra>4096)return failure(50,0);
    uint16_t *name=copy_name(data.name,256);if(!name)return failure(87,0);
    pthread_mutex_lock(&mutex);
    if(class_locked(data.instance,data.name)){pthread_mutex_unlock(&mutex);win64_free((uintptr_t)name);return failure(1410,0);}
    if(class_count==CLASS_LIMIT){pthread_mutex_unlock(&mutex);win64_free((uintptr_t)name);return failure(8,0);}
    window_class *cls=&classes[class_count];cls->active=1;cls->ansi=ansi;cls->atom=(uint16_t)(0xc000+class_count++);data.name=(uintptr_t)name;cls->data=data;
    pthread_mutex_unlock(&mutex);return cls->atom;
}
/* ANSI class and title strings are widened into guest UTF-16. Atoms below
 * 65536 stay atoms. No code page: bytes above 127 are preserved as Latin-1. */
static uint64_t widen_ansi(uint64_t address,size_t maximum) {
    if(address<65536)return address;
    const char *text=win64_string_a(address);size_t n=strlen(text);
    if(n>=maximum)return 0;
    uint64_t wide=win64_alloc((n+1)*2,1);if(!wide)return 0;
    uint16_t *out=win64_pointer(wide,(n+1)*2,1);
    for(size_t i=0;i<n;++i)out[i]=(unsigned char)text[i];
    out[n]=0;return wide;
}
static uint64_t register_class_a(CPU *cpu) {
    uint64_t input=win64_argument(cpu,0);class_plain plain,wide;
    memcpy(&plain,win64_pointer(input,72,0),72);wide=plain;
    uint64_t owned_name=0,owned_menu=0;
    if(plain.name>=65536){owned_name=widen_ansi(plain.name,256);if(!owned_name)return failure(87,0);wide.name=owned_name;}
    if(plain.menu>=65536){owned_menu=widen_ansi(plain.menu,256);if(!owned_menu){win64_free(owned_name);return failure(87,0);}wide.menu=owned_menu;}
    uint64_t blob=win64_alloc(sizeof(wide),0);
    if(!blob){win64_free(owned_name);win64_free(owned_menu);return failure(8,0);}
    memcpy(win64_pointer(blob,sizeof(wide),1),&wide,sizeof(wide));
    CPU local=*cpu;local.rcx=blob;uint64_t atom=register_class(&local,0,1);win64_free(blob);win64_free(owned_name);
    if(!atom)win64_free(owned_menu);
    static int logged;
    if(atom && logged<8){fprintf(stderr,"WIN64_REGISTER_CLASS_A atom=0x%llx name=%.80s\n",(unsigned long long)atom,plain.name>=65536?win64_string_a(plain.name):"(atom)");++logged;}
    return atom;
}
/* Same deactivate rules as UnregisterClassW. The ANSI name is widened first;
 * an atom below 65536 is looked up as an atom. The temporary UTF-16 is freed
 * either way. A live window keeps the class (1412) so a later CreateWindow
 * of that name still resolves. */
static uint64_t unregister_class_a(CPU *cpu) {
    uint64_t raw=win64_argument(cpu,0),instance=win64_argument(cpu,1),owned=0,key=raw;
    if(raw>=65536){owned=widen_ansi(raw,256);if(!owned)return failure(87,0);key=owned;}
    pthread_mutex_lock(&mutex);window_class *cls=class_locked(instance,key);
    int hit=cls!=NULL,busy=hit && cls->windows;if(hit && !busy)cls->active=0;pthread_mutex_unlock(&mutex);
    win64_free(owned);
    static int logged;
    if(logged<8){fprintf(stderr,"UNREGISTER_CLASS_A instance=0x%llx hit=%d busy=%d name=%.80s\n",(unsigned long long)instance,hit,busy,raw>=65536?win64_string_a(raw):"(atom)");++logged;}
    if(!hit)return failure(1411,0);if(busy)return failure(1412,0);return 1;
}
static uint64_t create_a(CPU *cpu) {
    uint64_t class_name=win64_argument(cpu,1),title=win64_argument(cpu,2),owned_class=0,owned_title=0;
    CPU local=*cpu;
    if(class_name>=65536){owned_class=widen_ansi(class_name,256);if(!owned_class)return failure(87,0);local.rdx=owned_class;}
    if(title){owned_title=widen_ansi(title,32767);if(!owned_title){win64_free(owned_class);return failure(87,0);}local.r8=owned_title;}
    uint64_t hwnd=create(&local);win64_free(owned_class);win64_free(owned_title);
    static int logged;
    if(logged<8){fprintf(stderr,"WIN64_CREATE_WINDOW_A hwnd=0x%llx class=%.80s style=0x%x\n",(unsigned long long)hwnd,class_name>=65536?win64_string_a(class_name):"(atom)",(unsigned)win64_argument(cpu,3));++logged;}
    return hwnd;
}
static uint64_t create(CPU *cpu) {
    uint64_t name=win64_argument(cpu,1),style=win64_argument(cpu,3),parent=win64_argument(cpu,8),instance=win64_argument(cpu,10);
    int message_only=parent==UINT64_MAX-2;
    if((parent && !message_only) || (style&0x40000000u))return failure(50,0);
    /* Supplied SDL helpers use style0/exstyle0, no menu. Other message-only
     * style/owner/desktop-geometry combinations remain explicit unsupported. */
    if(message_only && (style || win64_argument(cpu,0) || win64_argument(cpu,9)))return failure(50,0);
    pthread_mutex_lock(&mutex);const FrostpunkAndroidHost *host=platform;pthread_mutex_unlock(&mutex);
    uint64_t generation=0;ANativeWindow *native=NULL;int physical_width=0,physical_height=0;
    if(!message_only){
        if(!host || host->is_stopping(host->context))return failure(50,0);
        pump_events(0);native=host->acquire_window(host->context,&generation);
        /* The game window needs the Activity's surface. Android withdraws it while the
         * app is in the background or the screen is off (APP_CMD_TERM_WINDOW); failing
         * here made CryEngine report "Couldn't create window" and then fault. Wait for
         * the surface to come back instead, as long as the activity lives. */
        for(unsigned waited=0;!native && !host->is_stopping(host->context);++waited){
            if(waited%100==0)fprintf(stderr,"PREY_WINDOW_WAIT no surface for CreateWindow waited_ms=%u\n",waited*100u);
            usleep(100000);pump_events(0);native=host->acquire_window(host->context,&generation);
        }
        if(!native)return failure(21,0);physical_width=prey_render_scaled(ANativeWindow_getWidth(native));physical_height=prey_render_scaled(ANativeWindow_getHeight(native));
        if(physical_width<=0 || physical_height<=0){host->release_window(native);return failure(21,0);}
    }
    int requested_width=(int32_t)win64_argument(cpu,6),requested_height=(int32_t)win64_argument(cpu,7);
    /* CryEngine requests a minimum desktop client (e.g. 888x480 for an
     * 888x396 swapchain). Android's fullscreen popup must fit the virtual
     * desktop or absolute input and the rendered Scaleform rows diverge. */
    if(!message_only && (style & 0x80000000u)) {
        if(requested_width>physical_width)requested_width=physical_width;
        if(requested_height>physical_height)requested_height=physical_height;
    }
    int width=requested_width>0?requested_width:physical_width;
    int height=requested_height>0?requested_height:physical_height;
    pthread_mutex_lock(&mutex);window_class *cls=class_locked(instance,name);
    if(!cls || (!message_only && top_window) || window_count==WINDOW_LIMIT){uint32_t error=!cls?1411:window_count==WINDOW_LIMIT?8:50;pthread_mutex_unlock(&mutex);if(native)host->release_window(native);return failure(error,0);}
    guest_window *w=&windows[window_count++];w->active=1;w->message_only=message_only;w->visible=!!(style&0x10000000u);w->iconic=!!(style&0x20000000u);w->focused=!message_only && host_focus && w->visible && !w->iconic;w->style=message_only?0x04c00000u:(uint32_t)style;
    w->ex_style=(uint32_t)win64_argument(cpu,0);w->width=width;w->height=height;w->surface_width=physical_width;w->surface_height=physical_height;w->proc=cls->data.proc;w->instance=instance;
    w->menu=win64_argument(cpu,9);w->cls=cls;w->queue=queue_locked();w->native=native;w->generation=generation;if(!message_only)top_window=w;++cls->windows;
    if(cls->data.window_extra){w->extra=calloc(1,(size_t)cls->data.window_extra);if(!w->extra)window_stop("window extra allocation");}
    pthread_mutex_unlock(&mutex);
    /* Windows replaces HWND_MESSAGE with its internal thread Message window.
     * This token is backed by the real adapter queue. Internal-root window
     * queries are outside this bounded API; it never denotes a native surface. */
    uint64_t structure=win64_alloc(80,1);create_struct data={.parameter=win64_argument(cpu,11),.instance=instance,.menu=w->menu,.parent=message_only?(uintptr_t)w->queue:parent,
        .height=requested_height,.width=requested_width,.y=(int32_t)win64_argument(cpu,5),.x=(int32_t)win64_argument(cpu,4),
        .style=(uint32_t)style,.title=win64_argument(cpu,2),.class_name=name,.ex_style=w->ex_style};
    memcpy(win64_pointer(structure,80,1),&data,80);uint64_t hwnd=(uintptr_t)w;
    uint64_t accepted=send(cpu,hwnd,WM_NCCREATE,0,structure);pthread_mutex_lock(&mutex);int alive=w->active;pthread_mutex_unlock(&mutex);
    if(!accepted || !alive) {
        if(alive){pthread_mutex_lock(&mutex);w->destroying=1;pthread_mutex_unlock(&mutex);send(cpu,hwnd,WM_NCDESTROY,0,0);pthread_mutex_lock(&mutex);uint16_t *title=w->title;w->title=NULL;w->title_length=0;w->active=0;w->sdl_window_data=0;--cls->windows;if(top_window==w)top_window=NULL;w->native=NULL;pthread_mutex_unlock(&mutex);free(title);if(native)host->release_window(native);}
        win64_free(structure);return 0;
    }
    uint64_t result=send(cpu,hwnd,WM_CREATE,0,structure);win64_free(structure);
    pthread_mutex_lock(&mutex);alive=w->active;pthread_mutex_unlock(&mutex);
    if(result==UINT64_MAX || !alive){if(alive)destroy(cpu,hwnd);return 0;}
    pthread_mutex_lock(&mutex);if(!message_only)event_locked(w,WM_SIZE,0,point_parameter(width,height),milliseconds());
    if(w->visible)event_locked(w,WM_SHOWWINDOW,1,0,milliseconds());
    if(w->focused){event_locked(w,WM_ACTIVATE,1,0,milliseconds());event_locked(w,WM_SETFOCUS,0,0,milliseconds());}pthread_mutex_unlock(&mutex);notify();return hwnd;
}
static void key_removed(message_queue *q,const guest_msg *msg) {
    if(msg->message==WM_KILLFOCUS){memset(q->keys,0,sizeof(q->keys));return;}
    const unsigned down[]={WM_LBUTTONDOWN,WM_RBUTTONDOWN,WM_MBUTTONDOWN},mouse_up[]={WM_LBUTTONUP,WM_RBUTTONUP,WM_MBUTTONUP},mouse[]={1,2,4};
    for(unsigned i=0;i<3;++i)if(msg->message==down[i]||msg->message==mouse_up[i]){q->keys[mouse[i]]=msg->message==down[i]?0x80:0;return;}
    if(msg->message!=WM_KEYDOWN && msg->message!=WM_KEYUP && msg->message!=WM_SYSKEYDOWN && msg->message!=WM_SYSKEYUP)return;
    unsigned key=(unsigned)msg->wp;if(key>=256)return;int up=msg->message==WM_KEYUP || msg->message==WM_SYSKEYUP;
    if(!up && !(msg->lp&(UINT64_C(1)<<30)) && (key==0x14||key==0x90||key==0x91))q->keys[key]^=1;
    q->keys[key]=(uint8_t)((q->keys[key]&1)|(up?0:0x80));
}
static int eligible(const guest_msg *msg,uint64_t hwnd,unsigned low,unsigned high) {
    return (hwnd==UINT64_MAX?msg->hwnd==0:!hwnd || hwnd==msg->hwnd) && ((!low&&!high) || (msg->message>=low && msg->message<=high));
}
static uint64_t message_wait(CPU *cpu) {
    unsigned count=(uint32_t)win64_argument(cpu,0);uint64_t address=win64_argument(cpu,1);
    int all=(uint32_t)win64_argument(cpu,2)!=0;uint32_t timeout=(uint32_t)win64_argument(cpu,3),mask=(uint32_t)win64_argument(cpu,4);
    if(count>63)return failure(87,UINT32_MAX);
    /* shortcut: only the original WaitAny path is implemented; WaitAll needs
     * a separate queue eligibility/atomic-consumption contract before use. */
    if(all)return failure(50,UINT32_MAX);
    uint64_t ids[63];if(count)memcpy(ids,win64_pointer(address,count*8,0),count*8);
    pthread_mutex_lock(&mutex);message_queue *q=queue_locked();
    if(!q->event)q->event=win64_kernel_queue_event_create();
    if(!q->event){pthread_mutex_unlock(&mutex);return UINT32_MAX;}
    q->waiting=1;q->wake_mask=mask;queue_signal_locked(q);pthread_cond_broadcast(&changed);void *token=q->event;pthread_mutex_unlock(&mutex);
    uint32_t result=UINT32_MAX;
    if(start_pump()) {
        pump_events(0);pthread_mutex_lock(&mutex);int fresh=(q->new_bits&mask)||host_stopping;pthread_mutex_unlock(&mutex);
        /* Native MsgWait's already-new-input fast path precedes the handle
         * wait, so it must not consume an otherwise-ready auto event. */
        result=fresh?count:win64_kernel_queue_wait(ids,count,token,timeout);
    }
    pthread_mutex_lock(&mutex);q->waiting=0;queue_signal_locked(q);pthread_mutex_unlock(&mutex);return result;
}
/* A drain is a run of successful PeekMessage removals. A loop can alternate
 * IDs, so bound the total and diagnose the most frequent ID. Only consult
 * the present counter on the exceptional path. All accesses hold mutex. */
static void drain_record(peek_drain *d,uint32_t msg) {
    unsigned i=0;
    while(i<d->types && d->counts[i].msg!=msg)++i;
    if(i==d->types){d->counts[i].msg=msg;d->counts[i].n=0;++d->types;}
    ++d->counts[i].n;++d->total;
}
/* A forced empty Peek must not consume the wake for work it hid. On later
 * peeks keep just the deferred feedback fresh for MsgWaitForMultipleObjects. */
static void drain_rearm_locked(message_queue *q,int all) {
    for(unsigned i=0;i<q->count;++i)
        if(all || (q->kinds[i]&SYNTHETIC))q->new_bits|=message_bits(q->kinds[i],q->messages[i].message);
    if(q->quit)q->new_bits|=0x108;
    queue_signal_locked(q);
}
static int drain_yield(message_queue *q) {
    peek_drain *d=&q->drain;
    if(!d->limited && d->total<DRAIN_LIMIT)return 0;
    static uint64_t next_log;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    uint64_t now=(uint64_t)ts.tv_sec*1000000000+ts.tv_nsec;
    uint64_t frame=prey_touch_present_serial();
    if(d->limited && (frame!=d->frame || now>=d->retry_ns))d->limited=0;
    if(d->total<DRAIN_LIMIT)return 0;
    if(now>=next_log){
        unsigned peak=0;
        for(unsigned i=1;i<d->types;++i)if(d->counts[i].n>d->counts[peak].n)peak=i;
        fprintf(stderr,"PREY_PUMP msg=0x%x n=%u\n",d->counts[peak].msg,d->counts[peak].n);
        next_log=now+1000000000;
    }
    d->total=d->types=0;
    /* A loading screen or a worker queue may never present. Repeated bursts
     * of posted work must not push an existing retry deadline forward. */
    if(!d->limited){
        d->limited=1;d->frame=frame;d->retry_ns=now+DRAIN_RETRY_NS;
    }
    drain_rearm_locked(q,1);
    return 1;
}
/* A real move passed these warps only because the drain was limited. Drop
 * just the older warps for this HWND, preserving tickets and newer warps. */
static void discard_older_warps_locked(message_queue *q,unsigned before,uint64_t hwnd) {
    unsigned kept=0;
    for(unsigned i=0;i<q->count;++i){
        if(i<before && q->kinds[i]==(NATIVE_EVENT|SYNTHETIC) &&
           q->messages[i].message==WM_MOUSEMOVE && q->messages[i].hwnd==hwnd)continue;
        if(kept!=i){
            q->messages[kept]=q->messages[i];q->kinds[kept]=q->kinds[i];
            q->touch_tickets[kept]=q->touch_tickets[i];
        }
        ++kept;
    }
    q->count=kept;
}
static uint64_t retrieve(CPU *cpu,int blocking) {
    prey_port_pump(cpu);
    uint64_t output=win64_argument(cpu,0),hwnd=win64_argument(cpu,1);unsigned low=(uint16_t)win64_argument(cpu,2),high=(uint16_t)win64_argument(cpu,3);
    unsigned flags=blocking?1:(uint32_t)win64_argument(cpu,4);int remove=flags&1;
    if(flags&~3u)return failure(50,blocking?UINT32_MAX:0);
    if((low||high) && low>high)return failure(87,blocking?UINT32_MAX:0);
    win64_pointer(output,sizeof(guest_msg),1);pump_events(0);
    touch_park_due();
    for(;;) {
        pthread_mutex_lock(&mutex);message_queue *q=queue_locked();
        if(hwnd && hwnd!=UINT64_MAX) {guest_window *w=window_locked(hwnd);if(!w || w->queue!=q){pthread_mutex_unlock(&mutex);return failure(1400,blocking?UINT32_MAX:0);}}
        /* End this drain even under continuous input. Later pumps can take
         * posted work, player input and lifecycle events immediately. */
        if(!blocking && drain_yield(q)){pthread_mutex_unlock(&mutex);return 0;}
        int limited=!blocking && q->drain.limited;
        uint32_t checked=8;
        if(!low&&!high)checked|=0x107;
        else {
            if(low<=WM_SYSCHAR && high>=WM_KEYDOWN)checked|=1;
            if(low<=WM_MOUSEMOVE && high>=WM_MOUSEMOVE)checked|=2;
            if(low<=WM_MOUSEHWHEEL && high>=WM_LBUTTONDOWN)checked|=4;
        }
        q->new_bits&=~checked;
        if(!limited)queue_signal_locked(q);
        int selected=-1;
        for(unsigned kind=POSTED;kind<=NATIVE_EVENT && selected<0;++kind)for(unsigned i=0;i<q->count;++i)
            if((q->kinds[i]&KIND_MASK)==kind && !(limited && (q->kinds[i]&SYNTHETIC)) &&
               eligible(&q->messages[i],hwnd,low,high)){selected=(int)i;break;}
        guest_msg msg={0};int found=selected>=0;
        if(found){msg=q->messages[selected];
            if(remove && (q->kinds[selected]&KIND_MASK)==NATIVE_EVENT && msg.message>=WM_MOUSEMOVE && msg.message<=WM_MOUSEHWHEEL) {
                atomic_store(&phone_camera, (msg.pad & 3) != 0);
                atomic_store(&delivered_cursor,((uint64_t)msg.reserved<<32)|msg.pad);
            }
            msg.pad=0;msg.reserved=0;
            if(remove && (q->kinds[selected]&KIND_MASK)==POSTED)WINDOW_TRACE("WQ_GET tid=%u msg=0x%x wp=0x%llx left=%u\n",q->tid,msg.message,(unsigned long long)msg.wp,q->count-1);if(remove){key_removed(q,&msg);
            guest_window *restore=msg.message==WM_SETFOCUS?window_locked(msg.hwnd):NULL;int resized=0;
            if(restore&&restore->restore_focus_generation==restore->generation&&host_focus&&restore->native&&restore->visible){
                restore->restore_focus_generation=0;resized=restore->iconic;restore->iconic=0;restore->style&=~0x20000000u;restore->focused=1;
            }
            if(q->touch_tickets[selected]){delivered_touch=q->touch_tickets[selected];touch_delivery_epoch=ui_started;}
            int supersedes=limited && selected>0 && q->kinds[selected]==NATIVE_EVENT && msg.message==WM_MOUSEMOVE;
            --q->count;memmove(&q->messages[selected],&q->messages[selected+1],(q->count-(unsigned)selected)*sizeof(msg));memmove(&q->kinds[selected],&q->kinds[selected+1],q->count-(unsigned)selected);
            memmove(&q->touch_tickets[selected],&q->touch_tickets[selected+1],(q->count-(unsigned)selected)*sizeof(uint32_t));
            if(supersedes)discard_older_warps_locked(q,(unsigned)selected,msg.hwnd);
            if(resized){
                unsigned kept=0;
                for(unsigned i=0;i<q->count;++i){guest_msg *m=&q->messages[i];
                    if((q->kinds[i]&KIND_MASK)==NATIVE_EVENT&&m->hwnd==msg.hwnd&&(m->message==WM_KILLFOCUS||(m->message==WM_ACTIVATE&&!m->wp)||(m->message==WM_SIZE&&m->wp==1)))continue;
                    q->messages[kept]=*m;q->kinds[kept]=q->kinds[i];q->touch_tickets[kept++]=q->touch_tickets[i];
                }
                q->count=kept;synthetic_locked(restore,WM_SIZE,0,point_parameter(restore->width,restore->height),milliseconds());
            }
        }}
        else if(q->quit || (host_stopping && !limited)){msg=(guest_msg){.message=WM_QUIT,.wp=q->exit_code,.time=milliseconds(),.x=mouse_x,.y=mouse_y};found=1;if(remove)q->quit=0;}
        if(limited)drain_rearm_locked(q,0);
        if(!blocking && found && remove)drain_record(&q->drain,msg.message);
        if(blocking || !found)q->drain.total=q->drain.types=0;
        if(found){pthread_mutex_unlock(&mutex);memcpy(win64_pointer(output,sizeof(msg),1),&msg,sizeof(msg));return blocking && msg.message==WM_QUIT?0:1;}
        if(!blocking){pthread_mutex_unlock(&mutex);return 0;}
        const FrostpunkAndroidHost *host=platform;
        if(!host || atomic_load(&pump_running)){q->blocking=1;pthread_cond_broadcast(&changed);pthread_cond_wait(&changed,&mutex);q->blocking=0;pthread_mutex_unlock(&mutex);}
        else {pthread_mutex_unlock(&mutex);if(!start_pump())return UINT32_MAX;pump_events(0);}
    }
}
static uint64_t post_message(CPU *cpu,int thread) {
    uint64_t handle=win64_argument(cpu,0),wp=win64_argument(cpu,2),lp=win64_argument(cpu,3);uint32_t msg=(uint32_t)win64_argument(cpu,1);
    pthread_mutex_lock(&mutex);message_queue *q=NULL;uint64_t hwnd=0;
    if(thread){for(unsigned i=0;i<QUEUE_LIMIT;++i)if(queues[i].active && queues[i].tid==(uint32_t)handle){q=&queues[i];break;}}
    else if(!handle)q=queue_locked();
    else {guest_window *w=window_locked(handle);if(w){q=w->queue;hwnd=handle;}}
    if(!q){WINDOW_TRACE("WQ_POST from=%u thread=%d target=0x%llx msg=0x%x wp=0x%llx result=no_queue\n",thread_id(),thread,(unsigned long long)handle,msg,(unsigned long long)wp);
        pthread_mutex_unlock(&mutex);return failure(thread?1444:1400,0);}
    int result=post_locked(q,hwnd,msg,wp,lp,milliseconds());
    WINDOW_TRACE("WQ_POST from=%u thread=%d target=0x%llx tid=%u msg=0x%x wp=0x%llx count=%u result=%d\n",thread_id(),thread,(unsigned long long)handle,q->tid,msg,(unsigned long long)wp,q->count,result);
    pthread_mutex_unlock(&mutex);if(!result)return failure(1816,0);notify();return 1;
}
static unsigned translated_character(message_queue *q,unsigned key) {
    int shift=!!(q->keys[0x10]&0x80),control=!!(q->keys[0x11]&0x80),caps=q->keys[0x14]&1;
    if(key>='A' && key<='Z')return control?key-'A'+1:(shift^caps)?key:key+'a'-'A';
    if(key>='0' && key<='9')return shift?(unsigned char)")!@#$%^&*("[key-'0']:key;
    if(key==8 || key==9 || key==13 || key==27 || key==32)return key;
    const unsigned keys[]={0xba,0xbb,0xbc,0xbd,0xbe,0xbf,0xc0,0xdb,0xdc,0xdd,0xde};
    const char *normal=";=,-./`[\\]'",*shifted=":+<_>?~{|}\"";
    for(unsigned i=0;i<sizeof(keys)/sizeof(keys[0]);++i)if(key==keys[i])return (unsigned char)(shift?shifted[i]:normal[i]);
    return 0;
}
static uint64_t window_long(CPU *cpu,int setting,int wide_pointer) {
    uint64_t hwnd=win64_argument(cpu,0),value=setting?win64_argument(cpu,2):0;int index=(int)win64_argument(cpu,1);
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);uint64_t old=0;
    if(!w){pthread_mutex_unlock(&mutex);return failure(1400,0);}
    if(setting && w->queue->tid!=thread_id()){pthread_mutex_unlock(&mutex);return failure(5,0);}
    if(setting && !wide_pointer)value=(uint64_t)(int64_t)(int32_t)value;
    if(index==-4){if(setting && (!wide_pointer || !value)){pthread_mutex_unlock(&mutex);return failure(87,0);}old=w->proc;if(setting)w->proc=value;}
    else if(index==-21){old=w->userdata;if(setting)w->userdata=value;}
    else if(index==-6){old=w->instance;if(setting)w->instance=value;}
    else if(index==-12){old=w->menu;if(setting)w->menu=value;}
    else if(index==-16){old=w->style;if(setting){if(value&0x40000000u){pthread_mutex_unlock(&mutex);return failure(50,0);}w->style=(uint32_t)value;}}
    else if(index==-20){old=w->ex_style;if(setting)w->ex_style=(uint32_t)value;}
    else if(index==-8){if(setting && value){pthread_mutex_unlock(&mutex);return failure(50,0);}}
    else if(index>=0 && (unsigned)index+(wide_pointer?8u:4u)<=(unsigned)w->cls->data.window_extra){size_t n=wide_pointer?8:4;memcpy(&old,w->extra+index,n);if(setting)memcpy(w->extra+index,&value,n);}
    else {pthread_mutex_unlock(&mutex);return failure(1413,0);}
    pthread_mutex_unlock(&mutex);return wide_pointer?old:(uint32_t)old;
}
static uint64_t window_property(CPU *cpu,int operation) {
    uint64_t hwnd=cpu->rcx,key=cpu->rdx;
    pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);
    if(!w){pthread_mutex_unlock(&mutex);return failure(1400,0);}
    if(!key){pthread_mutex_unlock(&mutex);return operation==1?failure(87,0):0;}
    /* shortcut: only SDL's observed property is provided; add an atom/string
     * registry if another real consumer needs a different property name. */
    static const char expected[]="SDL_WindowData";
    int equal=key>=65536;
    if(equal && key>UINT64_MAX-(sizeof(expected)-1)*2)window_stop("property name address overflow");
    for(unsigned i=0;equal && i<sizeof(expected);++i){uint16_t unit;memcpy(&unit,win64_pointer(key+i*2,2,0),2);
        unsigned target=(unsigned char)expected[i];if(unit>='A'&&unit<='Z')unit+='a'-'A';if(target>='A'&&target<='Z')target+='a'-'A';equal=unit==target;}
    if(!equal){pthread_mutex_unlock(&mutex);return failure(50,0);}
    uint64_t value=w->sdl_window_data;
    if(operation==1){w->sdl_window_data=cpu->r8;value=1;}
    else if(operation==2)w->sdl_window_data=0;
    pthread_mutex_unlock(&mutex);return value;
}
void win64_window_drag_accept_files(CPU *cpu) {
    window_enter();pthread_mutex_lock(&mutex);guest_window *w=window_locked(cpu->rcx);
    if(w)w->ex_style=(w->ex_style&~UINT32_C(0x10))|((uint32_t)cpu->rdx?0x10u:0u);
    pthread_mutex_unlock(&mutex);if(!w)win64_set_error(1400);window_leave();
}
static int pointer_backend(const FrostpunkAndroidHost *host) {
    return host && host->struct_size>=offsetof(FrostpunkAndroidHost,set_pointer_visible)+sizeof(host->set_pointer_visible) && host->set_pointer_visible;
}
static uint64_t show_cursor(CPU *cpu) {
    int saved_errno=errno;uint32_t saved_error=win64_get_error();
    pthread_mutex_lock(&mutex);message_queue *q=queue_locked();guest_window *w=top_window;const FrostpunkAndroidHost *host=platform;
    int affected=w && w->active && !w->destroying && w->native && w->queue==q;
    if(affected && (host_stopping || !pointer_backend(host))){pthread_mutex_unlock(&mutex);window_stop("ShowCursor active window requires pointer backend");}
    int32_t old=q->cursor_count;int show=(uint32_t)cpu->rcx!=0;
    if((show&&old==INT32_MAX)||(!show&&old==INT32_MIN)){pthread_mutex_unlock(&mutex);window_stop("ShowCursor counter exceeds bounded int32 profile");}
    int32_t next=show?old+1:old-1;q->cursor_count=next;pthread_mutex_unlock(&mutex);
    /* The game shows its cursor (display count >= 0) in every menu screen and hides it in play:
     * GameActivity shows the touch controls only while the cursor is hidden. */
    if(affected && prey_ui_cursor_count)prey_ui_cursor_count(next);
    /* shortcut: the guest's current cursor is NULL: LoadCursorW has no backed
     * resources and SetCursor accepts only NULL. The per-thread display count
     * is real, but neither sign can make a NULL image visible. Hide the actual
     * Android pointer instead of fabricating an HCURSOR or an arrow image. */
    if(affected && !host->set_pointer_visible(host->context,0))window_stop("Android pointer hide request failed");
    win64_set_error(saved_error);errno=saved_errno;return(uint32_t)next;
}
static void hide_null_cursor(void) {
    int saved_errno=errno;uint32_t saved_error=win64_get_error();
    pthread_mutex_lock(&mutex);guest_window *w=top_window;const FrostpunkAndroidHost *host=platform;
    int available=w && w->active && !w->destroying && w->native && !host_stopping && w->queue->tid==thread_id() && pointer_backend(host);pthread_mutex_unlock(&mutex);
    if(available && !host->set_pointer_visible(host->context,0))window_stop("Android NULL cursor hide request failed");
    win64_set_error(saved_error);errno=saved_errno;
}
/* shortcut: one origin-zero guest desktop, own active native window, and
 * inbounds client coordinates only. Warp private guest input state and its
 * real queue; never inject Android/global pointer motion or invent an image. */
static uint64_t set_cursor_position(CPU *cpu) {
    int saved_errno=errno;uint32_t saved_error=win64_get_error();pump_events(0);
    int32_t x=(int32_t)(uint32_t)cpu->rcx,y=(int32_t)(uint32_t)cpu->rdx;uint32_t time=milliseconds();
    pthread_mutex_lock(&mutex);guest_window *w=top_window;
    int valid=w&&w->active&&!w->destroying&&w->native&&!host_stopping&&w->queue->tid==thread_id();
    if(!valid){pthread_mutex_unlock(&mutex);errno=saved_errno;return failure(50,0);}
    /* Windows clips SetCursorPos to the desktop. Prey warps outside the client after a
     * menu closes and reopens quickly (inventory Back, then I): clamp like the desktop. */
    if(x<0||y<0||x>=w->width||y>=w->height){
        static unsigned clamped;
        if(clamped++<8)fprintf(stderr,"PREY_CURSOR_CLAMP x=%d y=%d client=%dx%d\n",x,y,w->width,w->height);
        if(w->width<=0||w->height<=0){pthread_mutex_unlock(&mutex);errno=saved_errno;return failure(50,0);}
        x=x<0?0:x>=w->width?w->width-1:x;y=y<0?0:y>=w->height?w->height-1:y;
    }
    int moved=mouse_x!=x || mouse_y!=y;
    pointer_outside=0;
    if(moved){
        mouse_x=x;mouse_y=y;
        uint32_t buttons=mouse_buttons|((async_keys[0x10]&0x80)?4:0)|((async_keys[0x11]&0x80)?8:0);
        /* Collapse adjacent warps only. Keep real motion, touch hover,
         * contact metadata and every button edge in their original order. */
        message_queue *q=w->queue;
        if(q->count && q->kinds[q->count-1]==(NATIVE_EVENT|SYNTHETIC) &&
           q->messages[q->count-1].message==WM_MOUSEMOVE && q->messages[q->count-1].hwnd==(uintptr_t)w)
            --q->count;
        synthetic_locked(w,WM_MOUSEMOVE,buttons,point_parameter(x,y),time);
    }
    pthread_mutex_unlock(&mutex);
    if(moved)notify();errno=saved_errno;win64_set_error(saved_error);return 1;
}
static uint64_t track_mouse(CPU *cpu) {
    int saved_errno=errno;uint32_t saved_error=win64_get_error(),error=0,size;
    if(!cpu->rcx){errno=saved_errno;return failure(87,0);}
    memcpy(&size,win64_pointer(cpu->rcx,4,0),4);
    if(size!=sizeof(mouse_track)){errno=saved_errno;return failure(87,0);}
    mouse_track request;memcpy(&request,win64_pointer(cpu->rcx,sizeof(request),0),sizeof(request));
    /* shortcut: client LEAVE only; add hover timers/nonclient geometry on a
     * proven caller. SDL141B1EEE0 requests flags2 and leaves hover uninitialized. */
    if(request.flags&~UINT32_C(0xc0000002)){errno=saved_errno;return failure(50,0);}
    if(request.flags!=2 && request.flags!=UINT32_C(0x80000002) && request.flags!=UINT32_C(0x40000000)){
        errno=saved_errno;return failure(87,0);
    }
    void *output=request.flags==UINT32_C(0x40000000)?win64_pointer(cpu->rcx,sizeof(request),1):NULL;
    pump_events(0);pthread_mutex_lock(&mutex);message_queue *q=queue_locked();
    if(output) {
        request.flags=0;request.hwnd=0;request.hover=0;request.pad=0;
        for(unsigned i=0;i<window_count;++i)if(windows[i].active && windows[i].queue==q && windows[i].track_leave){
            request.flags=2;request.hwnd=(uintptr_t)&windows[i];break;
        }
    } else {
        guest_window *w=window_locked(request.hwnd);
        if(!w || w->destroying)error=1400;
        else if(w->message_only || w->queue!=q)error=50;
        else if(request.flags==UINT32_C(0x80000002))w->track_leave=0;
        else {w->track_leave=1;mouse_leave_locked(w,milliseconds());}
    }
    pthread_mutex_unlock(&mutex);
    if(output)memcpy(output,&request,sizeof(request));
    if(!error)notify();errno=saved_errno;
    if(error)return failure(error,0);win64_set_error(saved_error);return 1;
}
/* US English is the only layout GetKeyboardLayout publishes. HKL 0 is that layout. */
static int us_hkl(uint64_t hkl) { return !hkl || hkl==0x04090409ull; }
static int key_down(const uint8_t *state,unsigned vk) { return (state[vk]&0x80u)!=0; }
static const uint8_t us_lower[256]={
    [0x08]='\b',[0x09]='\t',[0x0D]='\r',[0x1B]=0x1B,[0x20]=' ',
    [0x30]='0',[0x31]='1',[0x32]='2',[0x33]='3',[0x34]='4',[0x35]='5',[0x36]='6',[0x37]='7',[0x38]='8',[0x39]='9',
    [0x41]='a',[0x42]='b',[0x43]='c',[0x44]='d',[0x45]='e',[0x46]='f',[0x47]='g',[0x48]='h',[0x49]='i',[0x4A]='j',
    [0x4B]='k',[0x4C]='l',[0x4D]='m',[0x4E]='n',[0x4F]='o',[0x50]='p',[0x51]='q',[0x52]='r',[0x53]='s',[0x54]='t',
    [0x55]='u',[0x56]='v',[0x57]='w',[0x58]='x',[0x59]='y',[0x5A]='z',
    [0x6A]='*',[0x6B]='+',[0x6D]='-',[0x6E]='.',[0x6F]='/',
    [0xBA]=';',[0xBB]='=',[0xBC]=',',[0xBD]='-',[0xBE]='.',[0xBF]='/',
    [0xC0]='`',[0xDB]='[',[0xDC]='\\',[0xDD]=']',[0xDE]='\'',
};
static const uint8_t us_upper[256]={
    [0x08]='\b',[0x09]='\t',[0x0D]='\r',[0x1B]=0x1B,[0x20]=' ',
    [0x30]=')',[0x31]='!',[0x32]='@',[0x33]='#',[0x34]='$',[0x35]='%',[0x36]='^',[0x37]='&',[0x38]='*',[0x39]='(',
    [0x41]='A',[0x42]='B',[0x43]='C',[0x44]='D',[0x45]='E',[0x46]='F',[0x47]='G',[0x48]='H',[0x49]='I',[0x4A]='J',
    [0x4B]='K',[0x4C]='L',[0x4D]='M',[0x4E]='N',[0x4F]='O',[0x50]='P',[0x51]='Q',[0x52]='R',[0x53]='S',[0x54]='T',
    [0x55]='U',[0x56]='V',[0x57]='W',[0x58]='X',[0x59]='Y',[0x5A]='Z',
    [0x6A]='*',[0x6B]='+',[0x6D]='-',[0x6E]='.',[0x6F]='/',
    [0xBA]=':',[0xBB]='+',[0xBC]='<',[0xBD]='_',[0xBE]='>',[0xBF]='?',
    [0xC0]='~',[0xDB]='{',[0xDC]='|',[0xDD]='}',[0xDE]='"',
};
static uint8_t us_char(unsigned vk,int shifted) { return vk<256?(shifted?us_upper[vk]:us_lower[vk]):0; }
/* ToAsciiEx / ToUnicodeEx for the keyboard-symbol builder. No dead keys on this layout.
 * Ctrl+Alt is not AltGr here, so it produces no character. Menu flag yields none. */
static uint64_t translate_key(CPU *cpu,int unicode) {
    uint32_t vk=(uint32_t)cpu->rcx;uint64_t state_p=cpu->r8,out=cpu->r9;
    if(!out || !state_p || vk>255)return 0;
    uint64_t hkl;uint32_t flags;
    if(unicode){
        if((int32_t)win64_argument(cpu,4)<1)return 0;
        flags=(uint32_t)win64_argument(cpu,5);(void)flags;
        /* ToUnicode uses the published layout. ToUnicodeEx takes an HKL. */
        hkl=unicode==1?win64_argument(cpu,6):0;
    } else {
        flags=(uint32_t)win64_argument(cpu,4);hkl=win64_argument(cpu,5);
        if(flags&~1u || (flags&1u))return 0;
    }
    if(!us_hkl(hkl))return 0;
    uint8_t state[256];memcpy(state,win64_pointer(state_p,256,0),256);
    int shift=key_down(state,0x10)||key_down(state,0xA0)||key_down(state,0xA1);
    int ctrl=key_down(state,0x11)||key_down(state,0xA2)||key_down(state,0xA3);
    int alt=key_down(state,0x12)||key_down(state,0xA4)||key_down(state,0xA5);
    uint8_t ch=0;
    if(!alt && ctrl){uint8_t base=us_char(vk,0);if(base>='a'&&base<='z')ch=(uint8_t)(base-'a'+1);}
    else if(!alt){uint8_t base=us_char(vk,0);int letter=base>='a'&&base<='z';ch=us_char(vk,letter?(shift^(state[0x14]&1)):shift);}
    if(!ch)return 0;
    uint16_t word=ch;memcpy(win64_pointer(out,2,1),&word,2);return 1;
}
/* shortcut: the virtual guest keyboard uses the native-oracle US layout only.
 * Scan-code modes 0..4 feed the original symbol builder. Other HKLs stay refused. */
static uint64_t map_virtual_key_ex(CPU *cpu) {
    static const uint16_t us_vk_to_vsc_ex[256]={
        0x0000,0x0000,0x0000,0xe046,0x0000,0x0000,0x0000,0x0000,0x000e,0x000f,0x0000,0x0000,0x004c,0x001c,0x0000,0x0000,
        0x002a,0x001d,0x0038,0xe11d,0x003a,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0001,0x0000,0x0000,0x0000,0x0000,
        0x0039,0x0049,0x0051,0x004f,0x0047,0x004b,0x0048,0x004d,0x0050,0x0000,0x0000,0x0000,0x0054,0x0052,0x0053,0x0063,
        0x000b,0x0002,0x0003,0x0004,0x0005,0x0006,0x0007,0x0008,0x0009,0x000a,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,
        0x0000,0x001e,0x0030,0x002e,0x0020,0x0012,0x0021,0x0022,0x0023,0x0017,0x0024,0x0025,0x0026,0x0032,0x0031,0x0018,
        0x0019,0x0010,0x0013,0x001f,0x0014,0x0016,0x002f,0x0011,0x002d,0x0015,0x002c,0xe05b,0xe05c,0xe05d,0x0000,0xe05f,
        0x0052,0x004f,0x0050,0x0051,0x004b,0x004c,0x004d,0x0047,0x0048,0x0049,0x0037,0x004e,0x0000,0x004a,0x0053,0xe035,
        0x003b,0x003c,0x003d,0x003e,0x003f,0x0040,0x0041,0x0042,0x0043,0x0044,0x0057,0x0058,0x0064,0x0065,0x0066,0x0067,
        0x0068,0x0069,0x006a,0x006b,0x006c,0x006d,0x006e,0x0076,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,
        0x0045,0x0046,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,
        0x002a,0x0036,0x001d,0xe01d,0x0038,0xe038,0xe06a,0xe069,0xe067,0xe068,0xe065,0xe066,0xe032,0xe020,0xe02e,0xe030,
        0xe019,0xe010,0xe024,0xe022,0xe06c,0xe06d,0xe06b,0xe021,0x0000,0x0000,0x0027,0x000d,0x0033,0x000c,0x0034,0x0035,
        0x0029,0x0073,0x007e,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,
        0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x001a,0x002b,0x001b,0x0028,0x0000,
        0x0000,0x0000,0x0056,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0071,0x005c,0x007b,0x0000,0x006f,0x005a,0x0000,
        0x0000,0x005b,0x0000,0x005f,0x0000,0x005e,0x0000,0x0000,0x0000,0x005d,0x0000,0x0062,0x0000,0x0000,0x0000,0x0000,
    };
    /* 0 and the US HKL published by GetKeyboardLayout are the same layout. */
    if(!us_hkl(cpu->r8))return failure(50,0);
    uint32_t mode=(uint32_t)cpu->rdx,code=(uint32_t)cpu->rcx;
    if(mode==4)return code<256?us_vk_to_vsc_ex[code]:0;
    if(mode==0)return code<256?(uint32_t)(us_vk_to_vsc_ex[code]&0xFFu):0;
    if(mode==2)return code<256?us_char(code,0):0;
    if(mode==1 || mode==3){
        static uint8_t plain[256],extended[256];static int ready;
        if(!ready){
            for(unsigned vk=0;vk<256;++vk){
                uint16_t scan=us_vk_to_vsc_ex[vk];if(!scan)continue;
                uint8_t *slot=(scan&0xFF00u)?&extended[scan&0xFFu]:&plain[scan];
                if(!*slot)*slot=(uint8_t)vk;
            }
            ready=1;
        }
        int use_extended=mode==3 && ((code&0xFF00u)==0xE000u || (code&0xFF00u)==0xE100u);
        return use_extended?extended[code&0xFFu]:plain[code&0xFFu];
    }
    return failure(50,0);
}
static void preview_ansi(uint64_t addr,char *out,size_t cap) {
    size_t n=0;
    if(addr)while(n+1<cap){
        unsigned char ch=*(unsigned char *)win64_pointer(addr+n,1,0);
        if(!ch)break;
        out[n]=(ch>=32&&ch<127)?(char)ch:'?';
        ++n;
    }
    out[n]=0;
}
static void preview_wide(uint64_t addr,char *out,size_t cap) {
    size_t n=0;
    if(addr)while(n+1<cap){
        uint16_t ch;memcpy(&ch,win64_pointer(addr+n*2,2,0),2);
        if(!ch)break;
        out[n]=(ch>=32&&ch<127)?(char)ch:'?';
        ++n;
    }
    out[n]=0;
}
/* SM_CXSCREEN / SM_CYSCREEN. Called without the window mutex: GetSystemMetrics
 * does not reenter window_call. */
static int desktop_metrics(uint32_t *width,uint32_t *height){
    CPU metrics={0};
    if(!win64_display_call(&metrics,"GetSystemMetrics") || !metrics.rax)return 0;
    *width=(uint32_t)metrics.rax;
    metrics.rcx=1;
    if(!win64_display_call(&metrics,"GetSystemMetrics") || !metrics.rax)return 0;
    *height=(uint32_t)metrics.rax;
    return 1;
}
static int window_call(CPU *cpu,const char *name) {
    /* Explicit virtual guest policy, independent of Android user settings. */
    if(!strcmp(name,"GetDoubleClickTime")){cpu->rax=500;return 1;}
    if(!strcmp(name,"GetKeyboardLayout")){
        cpu->rax=0x04090409ull;
        static int logged;if(logged<4){fprintf(stderr,"KEYBOARD_LAYOUT thread=%u hkl=0x%llx\n",(unsigned)cpu->rcx,(unsigned long long)cpu->rax);++logged;}
        return 1;
    }
    if(!strcmp(name,"MessageBoxW") || !strcmp(name,"MessageBoxA")){
        static int logged;if(logged<8){
            char text[81],caption[81];
            if(name[10]=='W'){preview_wide(cpu->rdx,text,sizeof(text));preview_wide(cpu->r8,caption,sizeof(caption));}
            else{preview_ansi(cpu->rdx,text,sizeof(text));preview_ansi(cpu->r8,caption,sizeof(caption));}
            fprintf(stderr,"MESSAGE_BOX type=0x%x caption=%s text=%s result=1\n",(unsigned)cpu->r9,caption,text);++logged;
        }
        cpu->rax=1;return 1;
    }
    /* shortcut: this touch-oriented backend has no native cursor resources.
     * Failed LoadCursorW leaves SDL's real allocated cursor object alive.
     * SetCursor(NULL) is a valid hidden/no-cursor transition; no handle is
     * invented, and non-NULL cursor operations remain unavailable. */
    if(!strcmp(name,"LoadCursorW") || !strcmp(name,"LoadCursorA")){cpu->rax=failure(50,0);return 1;}
    /* No icon resources are shipped. A null HICON is a legal class field. */
    if(!strcmp(name,"LoadIconA") || !strcmp(name,"LoadIconW")){
        static int logged;if(logged<8){fprintf(stderr,"WIN64_LOAD_ICON null resource=0x%llx\n",(unsigned long long)cpu->rdx);++logged;}
        cpu->rax=0;return 1;
    }
    if(!strcmp(name,"SetCursor")){if(cpu->rcx)cpu->rax=failure(50,0);else{hide_null_cursor();cpu->rax=0;}return 1;}
    if(!strcmp(name,"ShowCursor")){cpu->rax=show_cursor(cpu);return 1;}
    if(!strcmp(name,"SetCursorPos")){cpu->rax=set_cursor_position(cpu);return 1;}
    if(!strcmp(name,"TrackMouseEvent")){cpu->rax=track_mouse(cpu);return 1;}
    if(!strcmp(name,"DestroyCursor") || !strcmp(name,"DestroyIcon")){cpu->rax=failure(cpu->rcx?50:1402,0);return 1;}
    /* shortcut: no clipboard backend; SDL's zero initial sequence stays
     * unchanged, so this reports no fabricated external clipboard events. */
    if(!strcmp(name,"GetClipboardSequenceNumber")){cpu->rax=failure(50,0);return 1;}
    /* Android-generated messages carry no Windows extra-info metadata. */
    if(!strcmp(name,"GetMessageExtraInfo")){cpu->rax=0;return 1;}
    /* shortcut: no Windows-layout provider; SDL keeps its compiled keymap
     * on zero at all three original calls. Add real layouts when needed. */
    if(!strcmp(name,"MapVirtualKeyW")){cpu->rax=failure(50,0);return 1;}
    if(!strcmp(name,"MapVirtualKeyExA")){cpu->rax=map_virtual_key_ex(cpu);return 1;}
    if(!strcmp(name,"ToAsciiEx")){cpu->rax=translate_key(cpu,0);return 1;}
    if(!strcmp(name,"ToUnicode")){cpu->rax=translate_key(cpu,2);return 1;}
    if(!strcmp(name,"ToUnicodeEx")){cpu->rax=translate_key(cpu,1);return 1;}
    if(!strcmp(name,"GetPropW") || !strcmp(name,"SetPropW") || !strcmp(name,"RemovePropW")){cpu->rax=window_property(cpu,name[0]=='S'?1:name[0]=='R'?2:0);return 1;}
    if(!strcmp(name,"GetMenu")){pthread_mutex_lock(&mutex);guest_window *w=window_locked(cpu->rcx);uint64_t menu=w?w->menu:0;pthread_mutex_unlock(&mutex);cpu->rax=w?menu:failure(1400,0);return 1;}
    /* WS_SYSMENU is 0x80000. The created game window is WS_POPUP|WS_VISIBLE
     * (0x90000000) and has no system menu, so NULL is the real result and the
     * caller skips EnableMenuItem. bRevert also returns NULL. */
    if(!strcmp(name,"GetSystemMenu")){
        uint64_t hwnd=win64_argument(cpu,0);int revert=win64_argument(cpu,1)!=0;
        pthread_mutex_lock(&mutex);
        int desktop=hwnd==DESKTOP_HWND;guest_window *w=desktop?NULL:window_locked(hwnd);
        uint32_t style=w?w->style:0;int cross=w&&w->queue->tid!=thread_id();
        pthread_mutex_unlock(&mutex);
        if(!w&&!desktop)cpu->rax=failure(1400,0);
        else if(cross)cpu->rax=failure(50,0);
        else cpu->rax=(w&&!revert&&(style&0x00080000u))?((uintptr_t)w|1u):0;
        static int logged;if(logged<4){fprintf(stderr,"GET_SYSTEM_MENU hwnd=0x%llx revert=%d menu=0x%llx style=0x%x\n",(unsigned long long)hwnd,revert,(unsigned long long)cpu->rax,style);++logged;}
        return 1;
    }
    if(!strcmp(name,"EnableMenuItem")){
        uint64_t menu=win64_argument(cpu,0);uint32_t id=(uint32_t)win64_argument(cpu,1),flags=(uint32_t)win64_argument(cpu,2);
        pthread_mutex_lock(&mutex);
        guest_window *w=(menu&1u)?window_locked(menu&~UINT64_C(1)):NULL;
        int ok=w&&(w->style&0x00080000u)&&w->queue->tid==thread_id();
        pthread_mutex_unlock(&mutex);
        if(!ok){cpu->rax=failure(1401,UINT32_MAX);return 1;}
        static int logged;if(logged<4){fprintf(stderr,"ENABLE_MENU_ITEM menu=0x%llx id=0x%x flags=0x%x\n",(unsigned long long)menu,id,flags);++logged;}
        cpu->rax=0;return 1;
    }
    if(!strcmp(name,"SetFocus")){
        uint64_t hwnd=win64_argument(cpu,0);
        pthread_mutex_lock(&mutex);guest_window *w=hwnd==DESKTOP_HWND?NULL:window_locked(hwnd);
        if(!w){pthread_mutex_unlock(&mutex);cpu->rax=failure(1400,0);return 1;}
        if(w->message_only||w->queue->tid!=thread_id()){pthread_mutex_unlock(&mutex);cpu->rax=failure(50,0);return 1;}
        uint64_t previous=0;
        for(unsigned i=0;i<window_count;++i)if(windows[i].active&&windows[i].focused){previous=(uintptr_t)&windows[i];break;}
        if(!w->focused&&w->visible&&!w->iconic&&w->native&&host_focus){
            if(previous&&previous!=(uintptr_t)w){guest_window *old=window_locked(previous);if(old){old->focused=0;synthetic_locked(old,WM_KILLFOCUS,(uintptr_t)w,0,milliseconds());}}
            w->focused=1;synthetic_locked(w,WM_SETFOCUS,previous,0,milliseconds());
        }
        int focused=w->focused;pthread_mutex_unlock(&mutex);if(focused)notify();
        static int logged;if(logged<4){fprintf(stderr,"SET_FOCUS hwnd=0x%llx previous=0x%llx focused=%d\n",(unsigned long long)hwnd,(unsigned long long)previous,focused);++logged;}
        cpu->rax=focused?(previous?previous:(uintptr_t)w):0;return 1;
    }
    /* shortcut: Android owns the surface placement and pointer confinement;
     * SDL ignores these failures. Do not invent a move or WINDOWPOS event. */
    if(!strcmp(name,"SetWindowPos")){pthread_mutex_lock(&mutex);int valid=window_locked(cpu->rcx)!=NULL;pthread_mutex_unlock(&mutex);cpu->rax=failure(valid?50:1400,0);return 1;}
    if(!strcmp(name,"ClipCursor")){
        static int logged;if(logged<16){++logged;fprintf(stderr,"PREY_CLIP_CURSOR rect=%d\n",cpu->rcx!=0);}
        cpu->rax=failure(50,0);return 1;}
    /* shortcut: the empty-controller profile has no device-notification
     * backend. SDL's optional helper cleans up normally on this NULL result. */
    if(!strcmp(name,"RegisterDeviceNotificationW")){cpu->rax=failure(50,0);return 1;}
    if(!strcmp(name,"MsgWaitForMultipleObjects")){cpu->rax=message_wait(cpu);return 1;}
    if(!strcmp(name,"RegisterClassW") || !strcmp(name,"RegisterClassExW")){cpu->rax=register_class(cpu,!strcmp(name,"RegisterClassExW"),0);return 1;}
    if(!strcmp(name,"RegisterClassA")){cpu->rax=register_class_a(cpu);return 1;}
    if(!strcmp(name,"UnregisterClassA")){cpu->rax=unregister_class_a(cpu);return 1;}
    if(!strcmp(name,"UnregisterClassW") || !strcmp(name,"GetClassInfoExW")) {
        int query=name[0]=='G';uint64_t instance=win64_argument(cpu,query?0:1),key=win64_argument(cpu,query?1:0);
        pthread_mutex_lock(&mutex);window_class *cls=class_locked(instance,key);class_ex data;if(cls)data=cls->data;
        if(!cls || (!query && cls->windows)){uint32_t error=!cls?1411:1412;pthread_mutex_unlock(&mutex);cpu->rax=failure(error,0);return 1;}
        if(!query)cls->active=0;pthread_mutex_unlock(&mutex);
        if(query){uint64_t out=win64_argument(cpu,2);uint32_t size;memcpy(&size,win64_pointer(out,4,0),4);if(size!=80){cpu->rax=failure(87,0);return 1;}memcpy(win64_pointer(out,80,1),&data,80);}
        cpu->rax=1;return 1;
    }
    if(!strcmp(name,"CreateWindowExW")){cpu->rax=create(cpu);return 1;}
    if(!strcmp(name,"CreateWindowExA")){cpu->rax=create_a(cpu);return 1;}
    if(!strcmp(name,"DestroyWindow")){cpu->rax=destroy(cpu,win64_argument(cpu,0));return 1;}
    if(!strcmp(name,"SetWindowTextW") || !strcmp(name,"SetWindowTextA") || !strcmp(name,"GetWindowTextA")){
        uint64_t hwnd=cpu->rcx,text=cpu->rdx;
        int setting=name[0]=='S',ansi=name[13]=='A';
        pthread_mutex_lock(&mutex);
        guest_window *w=window_locked(hwnd);
        int own=w && w->queue->tid==thread_id(), proc_ansi=w && w->cls->ansi;
        pthread_mutex_unlock(&mutex);
        /* SetWindowText normalizes the full LRESULT != -1, including an invalid HWND's zero. */
        if(!w){cpu->rax=failure(1400,setting);return 1;}
        if(!own){cpu->rax=failure(50,0);return 1;}
        if(setting){
            uint64_t converted=0;
            if(text && ansi!=proc_ansi){
                if(text<65536){cpu->rax=failure(87,0);return 1;}
                if(ansi)converted=widen_ansi(text,32768);
                else {
                    uint16_t *wide;uint32_t length;
                    if(!copy_title(text,&wide,&length)){cpu->rax=failure(8,0);return 1;}
                    converted=win64_alloc((size_t)length+1,0);
                    if(converted)narrow_title(win64_pointer(converted,(size_t)length+1,1),wide,length);
                    free(wide);
                }
                if(!converted){cpu->rax=failure(87,0);return 1;}
                text=converted;
            }
            cpu->rax=send(cpu,hwnd,WM_SETTEXT,0,text)!=UINT64_MAX;
            win64_free(converted);
        }else{
            int32_t cap=(int32_t)cpu->r8;
            if(cap<=0 || !text){cpu->rax=0;return 1;}
            if(proc_ansi){cpu->rax=(uint32_t)send(cpu,hwnd,WM_GETTEXT,(uint32_t)cap,text);return 1;}
            if(cap>32768)cap=32768;
            uint64_t wide=win64_alloc((size_t)cap*2,1);
            if(!wide){cpu->rax=failure(8,0);return 1;}
            uint64_t result=send(cpu,hwnd,WM_GETTEXT,(uint32_t)cap,wide);
            size_t n=result<(uint32_t)cap?(size_t)result:0;
            narrow_title(win64_pointer(text,n+1,1),win64_pointer(wide,(n+1)*2,0),n);
            win64_free(wide);cpu->rax=n;
        }
        return 1;
    }
    if(!strcmp(name,"GetParent")){pthread_mutex_lock(&mutex);int valid=window_locked(win64_argument(cpu,0))!=NULL;pthread_mutex_unlock(&mutex);cpu->rax=valid?0:failure(1400,0);return 1;}
    if(!strcmp(name,"SendMessageW") || !strcmp(name,"SendMessageA")) {
        uint32_t msg=(uint32_t)win64_argument(cpu,1);if(name[11]=='A' && msg>=WM_SETTEXT && msg<=WM_GETTEXTLENGTH){cpu->rax=failure(50,0);return 1;}
        cpu->rax=send(cpu,win64_argument(cpu,0),msg,win64_argument(cpu,2),win64_argument(cpu,3));return 1;
    }
    if(!strcmp(name,"CallWindowProcW") || !strcmp(name,"CallWindowProcA")){
        pthread_mutex_lock(&mutex);guest_window *w=window_locked(win64_argument(cpu,1));int valid=w && w->queue->tid==thread_id();pthread_mutex_unlock(&mutex);
        cpu->rax=valid?invoke(cpu,win64_argument(cpu,0),win64_argument(cpu,1),(uint32_t)win64_argument(cpu,2),win64_argument(cpu,3),win64_argument(cpu,4)):failure(w?50:1400,0);return 1;
    }
    if(!strcmp(name,"DefWindowProcW") || !strcmp(name,"DefWindowProcA")) {
        uint32_t msg=(uint32_t)win64_argument(cpu,1);
        if((msg>=WM_SETTEXT&&msg<=WM_GETTEXTLENGTH) || (msg==WM_NCCREATE&&name[13]=='W')){
            int saved_errno=errno;
            if(msg==WM_NCCREATE){
                pthread_mutex_lock(&mutex);int valid=window_locked(cpu->rcx)!=NULL;pthread_mutex_unlock(&mutex);
                if(!valid)cpu->rax=failure(1400,0);
                else{create_struct data;memcpy(&data,win64_pointer(cpu->r9,sizeof(data),0),sizeof(data));cpu->rax=title_message(cpu,WM_SETTEXT,data.title,0);}
            }else cpu->rax=title_message(cpu,msg,cpu->r9,name[13]=='A');
            errno=saved_errno;return 1;
        }
        if(msg==WM_CLOSE)destroy(cpu,win64_argument(cpu,0));cpu->rax=msg==WM_NCCREATE?1:0;return 1;
    }
    if(!strcmp(name,"GetWindowLongPtrW") || !strcmp(name,"SetWindowLongPtrW") || !strcmp(name,"GetWindowLongW") || !strcmp(name,"SetWindowLongW") ||
       !strcmp(name,"GetWindowLongPtrA") || !strcmp(name,"SetWindowLongPtrA") || !strcmp(name,"GetWindowLongA") || !strcmp(name,"SetWindowLongA")) {
        cpu->rax=window_long(cpu,name[0]=='S',strstr(name,"Ptr")!=NULL);return 1;
    }
    if(!strcmp(name,"PeekMessageW") || !strcmp(name,"PeekMessageA") || !strcmp(name,"GetMessageW") || !strcmp(name,"GetMessageA")) {cpu->rax=retrieve(cpu,name[0]=='G');return 1;}
    if(!strcmp(name,"PostMessageW") || !strcmp(name,"PostMessageA") || !strcmp(name,"PostThreadMessageA") || !strcmp(name,"PostThreadMessageW")) {cpu->rax=post_message(cpu,!strncmp(name,"PostThread",10));return 1;}
    if(!strcmp(name,"PostQuitMessage")){pthread_mutex_lock(&mutex);message_queue *q=queue_locked();enqueue_locked(q,0,WM_QUIT,(uint32_t)win64_argument(cpu,0),0,milliseconds());pthread_mutex_unlock(&mutex);notify();return 1;}
    if(!strcmp(name,"DispatchMessageW") || !strcmp(name,"DispatchMessageA")) {
        guest_msg msg;memcpy(&msg,win64_pointer(win64_argument(cpu,0),48,0),48);cpu->rax=msg.hwnd && msg.message!=WM_QUIT?send(cpu,msg.hwnd,msg.message,msg.wp,msg.lp):0;return 1;
    }
    if(!strcmp(name,"TranslateMessage")) {
        guest_msg msg;memcpy(&msg,win64_pointer(win64_argument(cpu,0),48,0),48);int key=msg.message==WM_KEYDOWN||msg.message==WM_KEYUP||msg.message==WM_SYSKEYDOWN||msg.message==WM_SYSKEYUP;
        pthread_mutex_lock(&mutex);message_queue *q=queue_locked();
        unsigned character=(msg.message==WM_KEYDOWN||msg.message==WM_SYSKEYDOWN)?translated_character(q,(unsigned)msg.wp):0;
        if(character && !post_locked(q,msg.hwnd,msg.message==WM_SYSKEYDOWN?WM_SYSCHAR:WM_CHAR,character,msg.lp,msg.time))window_stop("translated character queue overflow");
        pthread_mutex_unlock(&mutex);if(character)notify();cpu->rax=key;return 1;
    }
    if(!strcmp(name,"IsRectEmpty")) {
        if(!cpu->rcx){cpu->rax=1;return 1;}
        guest_rect rect;memcpy(&rect,win64_pointer(cpu->rcx,sizeof(rect),0),sizeof(rect));
        cpu->rax=rect.left>=rect.right || rect.top>=rect.bottom;return 1;
    }
    if(!strcmp(name,"GetDesktopWindow")){
        cpu->rax=DESKTOP_HWND;
        static int logged;if(logged<2){fprintf(stderr,"DESKTOP_WINDOW hwnd=0x%" PRIx64 "\n",DESKTOP_HWND);++logged;}
        return 1;
    }
    if(!strcmp(name,"GetClientRect") || !strcmp(name,"GetWindowRect")) {
        uint64_t hwnd=win64_argument(cpu,0);
        if(hwnd==DESKTOP_HWND){
            uint32_t width,height;
            if(!desktop_metrics(&width,&height)){cpu->rax=failure(50,0);return 1;}
            guest_rect rect={0,0,(int32_t)width,(int32_t)height};
            memcpy(win64_pointer(win64_argument(cpu,1),16,1),&rect,16);
            static int logged;if(logged<2){fprintf(stderr,"DESKTOP_RECT %ux%u\n",width,height);++logged;}
            cpu->rax=1;return 1;
        }
        pump_events(0);pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);int message_only=w&&w->message_only;guest_rect rect={0,0,w?w->width:0,w?w->height:0};pthread_mutex_unlock(&mutex);
        if(!w)cpu->rax=failure(1400,0);else if(message_only)cpu->rax=failure(50,0);else{memcpy(win64_pointer(win64_argument(cpu,1),16,1),&rect,16);cpu->rax=1;}return 1;
    }
    if(!strcmp(name,"ShowWindow")) {
        int command=(int)win64_argument(cpu,1);if(command<0 || command>11){cpu->rax=failure(87,0);return 1;}
        pthread_mutex_lock(&mutex);guest_window *w=window_locked(win64_argument(cpu,0));
        if(!w){pthread_mutex_unlock(&mutex);cpu->rax=failure(1400,0);return 1;}
        if(w->message_only){pthread_mutex_unlock(&mutex);cpu->rax=failure(50,0);return 1;}
        if(w->queue->tid!=thread_id()){pthread_mutex_unlock(&mutex);cpu->rax=failure(50,0);return 1;}
        int before=w->visible,old_iconic=w->iconic;w->visible=command!=0;
        if(command){
            w->iconic=command==2 || command==6 || command==7 || command==11;
            if(w->iconic && old_iconic<=0 && activating_hwnd==(uintptr_t)w && !activating &&
               (!host_focus || !w->native))w->iconic=-1;
        }
        w->style=w->visible?w->style|0x10000000u:w->style&~0x10000000u;
        w->style=w->iconic?w->style|0x20000000u:w->style&~0x20000000u;
        mouse_leave_locked(w,milliseconds());
        if(before!=w->visible)event_locked(w,WM_SHOWWINDOW,w->visible,0,milliseconds());
        if(!!old_iconic!=!!w->iconic)synthetic_locked(w,WM_SIZE,w->iconic?1:0,w->iconic?0:point_parameter(w->width,w->height),milliseconds());
        int focused=host_focus && w->visible && !w->iconic && w->native;
        if(w->focused!=focused){
            w->focused=focused;
            /* Both fullscreen handlers (base 180F51DAB, Whiplash 180F751AB)
             * minimize on WA_INACTIVE and restore on gain. When both are
             * pending, echoing the current activation recreates the pair. */
            if(activating_hwnd!=(uintptr_t)w || activating!=focused){
                synthetic_locked(w,WM_ACTIVATE,focused,0,milliseconds());
                synthetic_locked(w,focused?WM_SETFOCUS:WM_KILLFOCUS,0,0,milliseconds());
            }
        }
        if(!focused)release_scans_locked(milliseconds());
        pthread_mutex_unlock(&mutex);notify();cpu->rax=before;return 1;
    }
    /* Already the activity window: nothing is above it. A different HWND is
     * not reordered. The occluded-present path ignores the BOOL and continues. */
    if(!strcmp(name,"BringWindowToTop")) {
        uint64_t hwnd=win64_argument(cpu,0);
        pump_events(0);
        pthread_mutex_lock(&mutex);
        guest_window *w=hwnd==DESKTOP_HWND?NULL:window_locked(hwnd);
        int top=w && w==top_window && w->native && w->visible && !w->iconic && !w->message_only && !w->destroying;
        pthread_mutex_unlock(&mutex);
        static unsigned logged;
        if(logged<8){++logged;fprintf(stderr,"PREY_BRING_TOP hwnd=0x%llx top=%d\n",(unsigned long long)hwnd,top);}
        if(!w)cpu->rax=failure(1400,0);
        else if(!top)cpu->rax=failure(50,0);
        else cpu->rax=1;
        return 1;
    }
    if(!strcmp(name,"GetActiveWindow")) {
        pump_events(0);pthread_mutex_lock(&mutex);guest_window *w=top_window;
        int same=w && w->queue && w->queue->tid==thread_id();
        uint64_t active=same && w->native && w->focused && w->visible && !w->iconic && !w->destroying?(uintptr_t)w:0;
        pthread_mutex_unlock(&mutex);
        static unsigned logged;
        if(logged<8){++logged;fprintf(stderr,"PREY_ACTIVE_WINDOW hwnd=0x%llx same_thread=%d\n",(unsigned long long)active,same);}
        cpu->rax=active;return 1;
    }
    if(!strcmp(name,"GetFocus") || !strcmp(name,"GetForegroundWindow") || !strcmp(name,"SetForegroundWindow")) {
        pump_events(0);pthread_mutex_lock(&mutex);guest_window *w=top_window;uint64_t focus=w && w->native && w->focused && w->visible && !w->iconic?(uintptr_t)w:0;pthread_mutex_unlock(&mutex);
        cpu->rax=name[0]=='S'?(focus && focus==win64_argument(cpu,0)?1:failure(50,0)):focus;return 1;
    }
    if(!strcmp(name,"IsWindow") || !strcmp(name,"IsWindowVisible") || !strcmp(name,"IsIconic")) {
        uint64_t hwnd=win64_argument(cpu,0);
        if(hwnd==DESKTOP_HWND){cpu->rax=strcmp(name,"IsIconic")?1:0;return 1;}
        pthread_mutex_lock(&mutex);guest_window *w=window_locked(hwnd);cpu->rax=w?(!strcmp(name,"IsWindow")?1:!strcmp(name,"IsWindowVisible")?w->visible:!!w->iconic):0;pthread_mutex_unlock(&mutex);return 1;
    }
    if(!strcmp(name,"GetKeyboardState") || !strcmp(name,"GetKeyState") || !strcmp(name,"GetAsyncKeyState")) {
        pump_events(0);pthread_mutex_lock(&mutex);message_queue *q=queue_locked();unsigned key=(uint32_t)win64_argument(cpu,0);
        if(!strcmp(name,"GetKeyboardState")){memcpy(win64_pointer(win64_argument(cpu,0),256,1),q->keys,256);cpu->rax=1;}
        else if(key>=256)cpu->rax=0;
        else if(!strcmp(name,"GetAsyncKeyState")){cpu->rax=(async_keys[key]&0x80?0x8000:0)|async_pressed[key];async_pressed[key]=0;}
        else cpu->rax=(q->keys[key]&0x80?0x8000:0)|(q->keys[key]&1);
        pthread_mutex_unlock(&mutex);return 1;
    }
    if(!strcmp(name,"GetCursorPos")){pump_events(0);touch_park_due();pthread_mutex_lock(&mutex);int valid=top_window && top_window->native;int32_t point[]={mouse_x,mouse_y};pthread_mutex_unlock(&mutex);if(!valid)cpu->rax=failure(50,0);else{memcpy(win64_pointer(win64_argument(cpu,0),8,1),point,8);cpu->rax=1;}return 1;}
    if(!strcmp(name,"ScreenToClient") || !strcmp(name,"ClientToScreen")){pthread_mutex_lock(&mutex);guest_window *w=window_locked(win64_argument(cpu,0));int valid=w&&!w->message_only;pthread_mutex_unlock(&mutex);if(valid)win64_pointer(win64_argument(cpu,1),8,1);cpu->rax=valid?1:failure(w?50:1400,0);return 1;}
    /* L_000180F540DC (r9b==0, r_Fullscreen=0) writes the client rect here.
     * Arg5 is the bottom, stored with wr32 at [rsp+0x20] before CALL, so the
     * handler sees it at rsp+0x28. A NULL dest returns FALSE and writes nothing. */
    if(!strcmp(name,"SetRect")) {
        uint64_t dest=win64_argument(cpu,0);
        if(!dest){cpu->rax=0;return 1;}
        guest_rect rect;
        rect.left=(int32_t)win64_argument(cpu,1);
        rect.top=(int32_t)win64_argument(cpu,2);
        rect.right=(int32_t)win64_argument(cpu,3);
        rect.bottom=(int32_t)win64_argument(cpu,4);
        memcpy(win64_pointer(dest,sizeof(rect),1),&rect,sizeof(rect));
        static int logged;
        if(logged<4){++logged;fprintf(stderr,"PREY_SETRECT l=%d t=%d r=%d b=%d\n",rect.left,rect.top,rect.right,rect.bottom);}
        cpu->rax=1;return 1;
    }
    return 0;
}
int win64_window_input_snapshot(uint64_t hwnd,uint8_t keys[256]) {
    if(!keys)return -1;
    window_enter();pump_events(0);pthread_mutex_lock(&mutex);
    guest_window *w=window_locked(hwnd);
    int result=-1;
    if(w && !w->destroying && !w->message_only)
        result=!host_stopping && w->native && w->visible && !w->iconic && w->focused?1:0;
    if(result==1)memcpy(keys,input_scans,256);else if(result==0)memset(keys,0,256);
    pthread_mutex_unlock(&mutex);window_leave();return result;
}
int win64_window_mouse_snapshot(uint64_t hwnd,int32_t axes[3],uint8_t buttons[8]) {
    if(!axes || !buttons)return -1;
    window_enter();pump_events(0);pthread_mutex_lock(&mutex);
    guest_window *w=window_locked(hwnd);
    int result=-1;
    if(w && !w->destroying && !w->message_only)
        result=!host_stopping && w->native && w->visible && !w->iconic && w->focused?1:0;
    if(result==1){
        axes[0]=mouse_dx;axes[1]=mouse_dy;axes[2]=mouse_dz;mouse_dx=mouse_dy=mouse_dz=0;
        memset(buttons,0,8);
        if(mouse_buttons&1)buttons[0]=0x80;if(mouse_buttons&2)buttons[1]=0x80;if(mouse_buttons&16)buttons[2]=0x80;
    } else if(result==0){memset(axes,0,sizeof(int32_t)*3);memset(buttons,0,8);}
    pthread_mutex_unlock(&mutex);window_leave();return result;
}
uint32_t win64_window_input_sequence(void) {
    pthread_mutex_lock(&mutex);uint32_t seq=edge_seq;pthread_mutex_unlock(&mutex);return seq;
}
void win64_window_record_scan(unsigned index,int down) {
    pthread_mutex_lock(&mutex);record_scan_locked(index,down,milliseconds());pthread_mutex_unlock(&mutex);
}
static int read_edges_locked(int mouse,uint32_t *cursor,uint32_t limit,win64_input_edge *out,uint32_t capacity,int peek,int *overflow) {
    uint32_t newest=edge_seq,cur=*cursor;int lost=0;
    if(newest){
        uint32_t oldest=newest>=INPUT_EDGE_CAP?newest-(INPUT_EDGE_CAP-1):1;
        if(cur+1<oldest){lost=1;cur=oldest-1;}
    }
    uint32_t match[INPUT_EDGE_CAP];uint32_t n=0;
    for(uint32_t seq=newest?cur+1:1;newest && seq<=newest;++seq){
        input_edge *edge=&edge_log[seq%INPUT_EDGE_CAP];
        if(edge->seq==seq && (int)edge->mouse==(mouse?1:0) && n<INPUT_EDGE_CAP)match[n++]=seq;
    }
    uint32_t begin=0;
    if(limit && n>limit){lost=1;begin=n-limit;}
    uint32_t available=n-begin,produce=out?(capacity<available?capacity:available):available,last=cur;
    if(out)for(uint32_t i=0;i<produce;++i){
        input_edge *edge=&edge_log[match[begin+i]%INPUT_EDGE_CAP];
        out[i].ofs=edge->ofs;out[i].data=edge->data;out[i].time=edge->time;out[i].sequence=edge->seq;last=edge->seq;
    }
    if(!peek && out){if(produce)*cursor=last;else if(lost && !available)*cursor=newest;}
    if(overflow)*overflow=lost;return (int)produce;
}
int win64_window_read_edges(int mouse,uint32_t *cursor,uint32_t limit,win64_input_edge *out,uint32_t capacity,int peek,int *overflow) {
    if(!cursor)return -1;
    window_enter();pump_events(0);pthread_mutex_lock(&mutex);
    int count=read_edges_locked(mouse,cursor,limit,out,capacity,peek,overflow);
    pthread_mutex_unlock(&mutex);window_leave();return count;
}
static void touch_park_due(void) {
    if(!park_due)return;
    pthread_mutex_lock(&mutex);
    uint32_t now=milliseconds();
    if(park_due && touch_state==TOUCH_IDLE && touch_velocity!=0) {
        uint32_t dt=now-fling_tick;
        if(!top_window || !top_window->focused || !top_window->native || dt>150)touch_velocity=0;
        else if(dt) {
            float decay=expf(-(float)dt/140.f);
            queued_cursor_kind=CURSOR_TOUCH;
            touch_scroll_locked(top_window,touch_velocity*140.f*(1.f-decay),now);
            queued_cursor_kind=CURSOR_PHYSICAL;
            touch_velocity*=decay;
            fling_tick=now;
            if(fabsf(touch_velocity)<touch_notch/350.f)touch_velocity=0;
        }
    }
    if(park_due && !touch_velocity && touch_state==TOUCH_IDLE && (int32_t)(now-park_due)>=0 && top_window && top_window->native){
        park_due=0;touch_park_locked(top_window,now);pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
/* Fast path for PeekMessageA/W. */
int win64_window_fast_peek(CPU *cpu) {
    window_enter();cpu->rax=retrieve(cpu,0);window_leave();return 1;
}
int win64_window_call(CPU *cpu,const char *name) {
    window_enter();int result=window_call(cpu,name);window_leave();return result;
}
void win64_window_ansi_self_test(void) {
    char name[]="PreyPortAnsiClass",lower[]="preyportansiclass";
    class_plain plain;memset(&plain,0,sizeof(plain));plain.style=0x2B;plain.proc=1;plain.instance=0xA11A;plain.name=(uintptr_t)name;
    uint64_t stack[16];memset(stack,0,sizeof(stack));
    win64_region_add((uintptr_t)name,sizeof(name),0);win64_region_add((uintptr_t)lower,sizeof(lower),0);
    win64_region_add((uintptr_t)&plain,sizeof(plain),1);win64_region_add((uintptr_t)stack,sizeof(stack),1);
    CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&plain;
    if(!win64_dispatch_import(&c,"USER32.dll","RegisterClassA") || !c.rax || c.rsp!=(uintptr_t)&stack[5])window_stop("RegisterClassA atom self-test");
    uint64_t atom=c.rax;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&plain;
    if(!win64_dispatch_import(&c,"USER32.dll","RegisterClassA") || c.rax || win64_get_error()!=1410)window_stop("RegisterClassA duplicate self-test");
    plain.name=(uintptr_t)lower;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&plain;
    if(!win64_dispatch_import(&c,"USER32.dll","RegisterClassA") || c.rax || win64_get_error()!=1410)window_stop("RegisterClassA case self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=atom;c.rdx=0xA11A;
    if(!win64_dispatch_import(&c,"USER32.dll","UnregisterClassW") || !c.rax)window_stop("UnregisterClassW atom self-test");
    plain.name=(uintptr_t)name;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&plain;
    if(!win64_dispatch_import(&c,"USER32.dll","RegisterClassA") || !c.rax || c.rsp!=(uintptr_t)&stack[5])window_stop("RegisterClassA after unregister self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)name;c.rdx=0xB22B;
    if(!win64_dispatch_import(&c,"USER32.dll","UnregisterClassA") || c.rax || win64_get_error()!=1411 || c.rsp!=(uintptr_t)&stack[5])window_stop("UnregisterClassA instance self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&plain;
    if(!win64_dispatch_import(&c,"USER32.dll","RegisterClassA") || c.rax || win64_get_error()!=1410)window_stop("UnregisterClassA kept class self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)name;c.rdx=0xA11A;
    if(!win64_dispatch_import(&c,"USER32.dll","UnregisterClassA") || !c.rax || c.rsp!=(uintptr_t)&stack[5])window_stop("UnregisterClassA name self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)name;c.rdx=0xA11A;
    if(!win64_dispatch_import(&c,"USER32.dll","UnregisterClassA") || c.rax || win64_get_error()!=1411 || c.rsp!=(uintptr_t)&stack[5])window_stop("UnregisterClassA missing self-test");
    uint32_t saved=win64_get_error();
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;c.rdx=0x65;
    if(!win64_dispatch_import(&c,"USER32.dll","LoadIconA") || c.rax || c.rsp!=(uintptr_t)&stack[5])window_stop("LoadIconA null self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;c.rdx=0x6e;
    if(!win64_dispatch_import(&c,"USER32.dll","LoadCursorA") || c.rax || win64_get_error()!=50)window_stop("LoadCursorA unavailable self-test");
    win64_set_error(saved);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=4;
    if(!win64_dispatch_import(&c,"GDI32.dll","GetStockObject") || c.rax || win64_get_error()!=saved || c.rsp!=(uintptr_t)&stack[5])window_stop("GetStockObject black brush self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=1000;
    if(!win64_dispatch_import(&c,"GDI32.dll","GetStockObject") || c.rax || win64_get_error()!=87)window_stop("GetStockObject invalid self-test");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;
    if(!win64_dispatch_import(&c,"USER32.dll","GetKeyboardLayout")||c.rax!=0x04090409ull||c.rsp!=(uintptr_t)&stack[5])window_stop("keyboard layout self-test");
    uint16_t text[]={'O','k',0},caption[]={'P','r','e','y',0};
    win64_region_add((uintptr_t)text,sizeof(text),0);win64_region_add((uintptr_t)caption,sizeof(caption),0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rdx=(uintptr_t)text;c.r8=(uintptr_t)caption;c.r9=0x20131;
    if(!win64_dispatch_import(&c,"USER32.dll","MessageBoxW")||c.rax!=1||c.rsp!=(uintptr_t)&stack[5])window_stop("message box self-test");
    win64_region_remove((uintptr_t)text);win64_region_remove((uintptr_t)caption);
    char atext[]="Ok",acaption[]="Prey";
    win64_region_add((uintptr_t)atext,sizeof(atext),0);win64_region_add((uintptr_t)acaption,sizeof(acaption),0);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rdx=(uintptr_t)atext;c.r8=(uintptr_t)acaption;c.r9=0x10;
    if(!win64_dispatch_import(&c,"USER32.dll","MessageBoxA")||c.rax!=1||c.rsp!=(uintptr_t)&stack[5])window_stop("message box ansi self-test");
    win64_region_remove((uintptr_t)atext);win64_region_remove((uintptr_t)acaption);
    uint32_t kept=win64_get_error();
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x1234;
    if(!win64_dispatch_import(&c,"USER32.dll","GetSystemMenu")||c.rax||win64_get_error()!=1400||c.rsp!=(uintptr_t)&stack[5])window_stop("GetSystemMenu bad window");
    win64_set_error(kept);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=DESKTOP_HWND;c.rdx=1;
    if(!win64_dispatch_import(&c,"USER32.dll","GetSystemMenu")||c.rax||win64_get_error()!=kept||c.rsp!=(uintptr_t)&stack[5])window_stop("GetSystemMenu desktop");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&c,"USER32.dll","SetFocus")||c.rax||win64_get_error()!=1400||c.rsp!=(uintptr_t)&stack[5])window_stop("SetFocus null");
    win64_set_error(kept);
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x55;c.rdx=0xF060;c.r8=3;
    if(!win64_dispatch_import(&c,"USER32.dll","EnableMenuItem")||c.rax!=UINT32_MAX||win64_get_error()!=1401||c.rsp!=(uintptr_t)&stack[5])window_stop("EnableMenuItem bad menu");
    uint8_t keys[256];uint16_t word;memset(keys,0,sizeof(keys));word=0;
    win64_region_add((uintptr_t)keys,sizeof(keys),1);win64_region_add((uintptr_t)&word,sizeof(word),1);
    memset(stack,0,sizeof(stack));
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x1E;c.rdx=1;c.r8=0x04090409ull;
    if(!win64_dispatch_import(&c,"USER32.dll","MapVirtualKeyExA")||c.rax!=0x41||c.rsp!=(uintptr_t)&stack[5])window_stop("scan to VK A");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x11;c.rdx=1;c.r8=0x04090409ull;
    if(!win64_dispatch_import(&c,"USER32.dll","MapVirtualKeyExA")||c.rax!=0x57)window_stop("scan to VK W");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=4;
    if(!win64_dispatch_import(&c,"USER32.dll","MapVirtualKeyExA")||c.rax!=0x1E)window_stop("VK to extended scan");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x1E;c.rdx=1;c.r8=0x04190419ull;
    if(!win64_dispatch_import(&c,"USER32.dll","MapVirtualKeyExA")||c.rax||win64_get_error()!=50)window_stop("foreign scan map");
    win64_set_error(kept);
    stack[9]=0;stack[10]=0x04090409ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToAsciiEx")||c.rax!=1||word!='a'||c.rsp!=(uintptr_t)&stack[5])window_stop("ToAsciiEx unshifted");
    keys[0x10]=0x80;word=0;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToAsciiEx")||c.rax!=1||word!='A')window_stop("ToAsciiEx shifted");
    keys[0x10]=0;keys[0x11]=0x80;word=0;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToAsciiEx")||c.rax!=1||word!=1)window_stop("ToAsciiEx control");
    keys[0x11]=0;word=0xABCD;stack[10]=0x04190419ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToAsciiEx")||c.rax||word!=0xABCD||win64_get_error()!=kept)window_stop("ToAsciiEx foreign layout");
    word=0;stack[9]=2;stack[10]=0;stack[11]=0x04090409ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x57;c.rdx=0x11;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToUnicodeEx")||c.rax!=1||word!='w'||c.rsp!=(uintptr_t)&stack[5])window_stop("ToUnicodeEx");
    word=0;stack[9]=8;stack[10]=0;stack[11]=0x04190419ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=(uintptr_t)&word;
    if(!win64_dispatch_import(&c,"USER32.dll","ToUnicode")||c.rax!=1||word!='a'||c.rsp!=(uintptr_t)&stack[5])window_stop("ToUnicode");
    word=0xABCD;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0x41;c.rdx=0x1E;c.r8=(uintptr_t)keys;c.r9=0;
    if(!win64_dispatch_import(&c,"USER32.dll","ToUnicode")||c.rax||word!=0xABCD||c.rsp!=(uintptr_t)&stack[5])window_stop("ToUnicode null");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&c,"USER32.dll","GetActiveWindow")||c.rax||c.rsp!=(uintptr_t)&stack[5])window_stop("GetActiveWindow empty");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;
    if(!win64_dispatch_import(&c,"USER32.dll","BringWindowToTop")||c.rax||win64_get_error()!=1400||c.rsp!=(uintptr_t)&stack[5])window_stop("BringWindowToTop null");
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=DESKTOP_HWND;
    if(!win64_dispatch_import(&c,"USER32.dll","BringWindowToTop")||c.rax||win64_get_error()!=1400||c.rsp!=(uintptr_t)&stack[5])window_stop("BringWindowToTop desktop");
    guest_rect rect;memset(&rect,0x5a,sizeof(rect));
    win64_region_add((uintptr_t)&rect,sizeof(rect),1);
    uint32_t rect_error=win64_get_error();
    memset(stack,0,sizeof(stack));stack[9]=0xDEADBEEF000001E0ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;c.rdx=1;c.r8=2;c.r9=3;
    if(!win64_dispatch_import(&c,"USER32.dll","SetRect")||c.rax||c.rsp!=(uintptr_t)&stack[5]||win64_get_error()!=rect_error)window_stop("SetRect null");
    if(memcmp(&rect,"\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a\x5a",16))window_stop("SetRect null wrote");
    stack[9]=0xDEADBEEF000001E0ull;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&rect;c.rdx=0;c.r8=0;c.r9=640;
    if(!win64_dispatch_import(&c,"USER32.dll","SetRect")||c.rax!=1||rect.left||rect.top||rect.right!=640||rect.bottom!=480||c.rsp!=(uintptr_t)&stack[5])window_stop("SetRect client");
    stack[9]=(uint64_t)(uint32_t)(int32_t)-20;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&rect;c.rdx=(uint64_t)(uint32_t)(int32_t)-8;c.r8=(uint64_t)(uint32_t)(int32_t)-4;c.r9=100;
    if(!win64_dispatch_import(&c,"USER32.dll","SetRect")||c.rax!=1||rect.left!=-8||rect.top!=-4||rect.right!=100||rect.bottom!=-20)window_stop("SetRect signed");
    int32_t set_l=rect.left,set_t=rect.top,set_r=rect.right,set_b=rect.bottom;
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=0;c.rdx=0x10CA0000ull;c.r8=0;c.r9=0x40000ull;
    if(!win64_dispatch_import(&c,"USER32.dll","AdjustWindowRectEx")||c.rax||rect.left!=set_l||rect.top!=set_t||rect.right!=set_r||rect.bottom!=set_b||win64_get_error()!=rect_error)window_stop("AdjustWindowRectEx null");
    rect=(guest_rect){0,0,2780,1264};
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&rect;c.rdx=0x10CA0000ull;c.r8=0;c.r9=0x40000ull;
    if(!win64_dispatch_import(&c,"USER32.dll","AdjustWindowRectEx")||c.rax!=1||rect.left||rect.top||rect.right!=2780||rect.bottom!=1264||c.rsp!=(uintptr_t)&stack[5])window_stop("AdjustWindowRectEx client");
    rect=(guest_rect){10,20,630,470};
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)&rect;c.rdx=0x10CA0000ull;c.r8=1;c.r9=0x40000ull;
    if(!win64_dispatch_import(&c,"USER32.dll","AdjustWindowRectEx")||c.rax!=1||rect.left!=10||rect.top!=20||rect.right!=630||rect.bottom!=470)window_stop("AdjustWindowRectEx menu");
    int32_t adj_l=rect.left,adj_t=rect.top,adj_r=rect.right,adj_b=rect.bottom;
    win64_region_remove((uintptr_t)&rect);
    win64_region_remove((uintptr_t)&word);win64_region_remove((uintptr_t)keys);
    fprintf(stderr,"PREY_KEY_TRANSLATE_SELF_TEST vsc_to_vk=1 vk_to_vsc_ex=1 ascii=1 shift=1 ctrl=1 unicode=1 foreign=1 tounicode=1 passed\n");
    win64_region_remove((uintptr_t)name);win64_region_remove((uintptr_t)lower);
    win64_region_remove((uintptr_t)&plain);win64_region_remove((uintptr_t)stack);
    win64_set_error(0);
    fprintf(stderr,"PREY_WINDOW_ANSI_SELF_TEST atom=0x%llx icon_null=1 cursor_error=50 stock_null=1 layout=0x04090409 message_ok=1 message_a=1 unregister=1 missing=1411 system_menu=1 set_focus=1 active=1 bring=1 setrect=%d,%d,%d,%d adjust=%d,%d,%d,%d passed\n",(unsigned long long)atom,set_l,set_t,set_r,set_b,adj_l,adj_t,adj_r,adj_b);
}
void win64_window_self_test(void) {
    uint32_t saved_error=win64_get_error();int saved_errno=errno;
    CPU cpu={0};cpu.rsp=0x12345678;cpu.rcx=0x12345678;
    if(!win64_window_call(&cpu,"IsWindow") || cpu.rax || cpu.rsp!=0x12345678 || win64_window_call(&cpu,"UnknownWindowFunction"))window_stop("ABI/no-op import protocol self-test");
    if(!win64_window_call(&cpu,"GetDoubleClickTime") || cpu.rax!=500)window_stop("virtual double-click policy self-test");
    cpu.rcx=0;cpu.rdx=0x7f00;
    if(!win64_window_call(&cpu,"LoadCursorW") || cpu.rax || win64_get_error()!=50)window_stop("cursor unavailable self-test");
    win64_set_error(0x5a17);
    if(!win64_window_call(&cpu,"SetCursor") || cpu.rax || win64_get_error()!=0x5a17)window_stop("hidden cursor self-test");
    if(!win64_window_call(&cpu,"DestroyIcon") || cpu.rax || win64_get_error()!=1402)window_stop("NULL icon self-test");
    win64_set_error(saved_error);errno=saved_errno;
    fprintf(stderr,"WIN64_WINDOW_SELF_TEST WNDCLASS=72 WNDCLASSEX=80 MSG=48 CREATESTRUCT=80 strict_HWND=1 virtual_doubleclick500=1 cursor_unavailable50=1 hidden_cursor=1 no_rsp_pop=1 passed\n");
}
