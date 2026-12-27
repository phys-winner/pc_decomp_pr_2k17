"""Exercise the production USER32 queue with the two editions' fullscreen callback."""
from pathlib import Path

from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def harness(window):
    def region(first, after):
        begin = window.index(first)
        return window[begin:window.index(after, begin)]

    def functions(*names):
        return '\n'.join(block(window, name) for name in names)

    declarations = (region('#define MESSAGE_LIMIT', 'static const FrostpunkAndroidHost *platform;')
                    + region('static unsigned api_users;', 'static pthread_key_t queue_key;')
                    + region('static int host_focus,', 'static _Atomic unsigned any_key_prompts;'))
    queue = (block(window, 'static uint64_t point_parameter(')
             + region('static void queue_signal_locked(', 'void win64_window_ime_key(')
             + functions('static uint64_t invoke(', 'static void key_removed(', 'static int eligible(')
             + region('static void drain_record(', 'static unsigned translated_character(')
             + block(window, 'static uint64_t set_cursor_position('))
    return r'''
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
typedef int ANativeWindow, FrostpunkAndroidHost;
typedef struct { uint64_t rcx,rdx,r8,r9,arg5,rsp,rax; } CPU;
#define pthread_t int
#define pthread_mutex_lock(x) ((void)0)
#define pthread_mutex_unlock(x) ((void)0)
#define pthread_cond_broadcast(x) ((void)0)
#define pthread_cond_wait(x,y) abort()
#define WINDOW_TRACE(...) ((void)0)
#define QUEUE_LIMIT 1
static int seconds=10,nanos,logs;
static char last_log[128];
static int record_log(FILE *file,const char *format,...){
    va_list ap;va_start(ap,format);
    int n=vsnprintf(last_log,sizeof last_log,format,ap);va_end(ap);++logs;return n;
}
#define fprintf record_log
#define clock_gettime(id,ts) (*(ts)=(struct timespec){.tv_sec=seconds,.tv_nsec=nanos})
''' + declarations + r'''
static message_queue queues[1];
static guest_window state,*top_window=&state;
static ANativeWindow surface;
static uint64_t frame,ui_started,touch_delivery_epoch;
static uint32_t delivered_touch,completed_touch;
static uint8_t async_keys[256],async_pressed[256];
static _Atomic int pump_running;
static int active=1,activations,sizes;
static FrostpunkAndroidHost *platform;
static uint64_t prey_touch_present_serial(void){return frame;}
static uint32_t milliseconds(void){return 1;}
static unsigned thread_id(void){return 123;}
static message_queue *queue_locked(void){return queues;}
static guest_window *window_locked(uint64_t h){assert(h==(uintptr_t)&state);return &state;}
static int signaled;
static void win64_kernel_queue_event_set(void *token,int value){signaled=value;}
static void touch_reset_locked(void){}
static void touch_park_due(void){}
static void push_edge_locked(int m,unsigned o,unsigned d,unsigned t){}
static void release_scans_locked(unsigned t){}
static void mouse_leave_locked(guest_window *w,unsigned t){}
static void notify(void){}
static void prey_port_pump(CPU *c){}
static void pump_events(int t){}
static int start_pump(void){abort();}
static void window_stop(const char *s){fprintf(stderr,"%s",s);abort();}
static unsigned win64_get_error(void){return 0;}
static void win64_set_error(unsigned e){}
static uint64_t failure(unsigned e,uint64_t v){abort();}
static void *win64_pointer(uint64_t a,unsigned n,int w){return (void *)(uintptr_t)a;}
static uint64_t win64_argument(CPU *c,int i){
    return (uint64_t[]){c->rcx,c->rdx,c->r8,c->r9,c->arg5}[i];
}
static void push64(CPU *c,uint64_t a){c->rsp-=8;}
static void dispatch(CPU *c,uint64_t proc);
''' + queue + r'''
enum {FP_ANDROID_WINDOW=1,FP_ANDROID_FOCUS,FP_ANDROID_KEY,FP_ANDROID_TEXT,FP_ANDROID_MOTION,
      FP_ANDROID_CANCEL_INPUT,FP_ANDROID_PAD_RESTORE,AKEY_EVENT_ACTION_DOWN,AMOTION_EVENT_ACTION_DOWN};
typedef struct {int type,focused,action,scroll_y;uint32_t keycode;uint64_t time_ns,window_generation;} FrostpunkAndroidEvent;
static unsigned event_milliseconds(uint64_t ns){return 1;}
static void prey_port_weapon_cycle(int direction){}
static int accept(const FrostpunkAndroidEvent *event,ANativeWindow *replacement,
                  uint64_t generation,int width,int height){
    guest_window *w=&state;ANativeWindow *release=NULL;int cancel_input=0;
    int ahead=event->window_generation>w->generation;
''' + region('    FrostpunkAndroidEvent current;', '    } else if(event->type==FP_ANDROID_DESTROY)') + r'''
    } else ''' + block(window, 'if(w && event->window_generation==w->generation && w->native && w->visible && !w->iconic && w->focused && event->type==FP_ANDROID_TEXT)') + r'''
    return cancel_input;
}
static void resize(ANativeWindow *replacement,uint64_t generation,int width,int height){
    FrostpunkAndroidEvent event={.type=FP_ANDROID_WINDOW,.window_generation=generation};
    accept(&event,replacement,generation,width,height);
}
static void focus(int focused){
    FrostpunkAndroidEvent event={.type=FP_ANDROID_FOCUS,.focused=focused,.window_generation=state.generation};
    accept(&event,NULL,0,0,0);
}
static int show(CPU *cpu){
    const char *name="ShowWindow";
''' + block(window, 'if(!strcmp(name,"ShowWindow"))') + r'''
    abort();
}
/* WM_ACTIVATE -> event 13 -> if active changes, fullscreen ShowWindow.
 * Base 181767694/1816B3520/180F7572C/180F51DAB
 * Whiplash 1818953CB/1817DD2F0/180F988FC/180F751AB. */
static void dispatch(CPU *c,uint64_t proc){
    if(c->rdx==WM_ACTIVATE){
        ++activations;
        int next=(uint16_t)c->r8!=0;
        if(next!=active){c->rdx=next?9:6;assert(show(c));active=next;}
    }
    else if(c->rdx==WM_SIZE)++sizes;
    c->rsp+=8;
}
static guest_msg m;
static int peek(int remove){
    CPU c={.rcx=(uintptr_t)&m,.rdx=(uintptr_t)&state,.arg5=remove};
    return retrieve(&c,0);
}
static int pump(int bound){
    int n=0;CPU c={.rsp=4096};
    while(n<bound && peek(1)){invoke(&c,1,m.hwnd,m.message,m.wp,m.lp);++n;}
    return n;
}
static void setup(void){
    host_focus=1;queues[0]=(message_queue){.active=1,.tid=123};
    active=1;activations=sizes=0;
    state=(guest_window){.active=1,.native=&surface,.queue=queues,.focused=1,.visible=1,
        .generation=1,.width=1200,.height=540};
}
'''


def test_window_pump(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    compile_run(tmp_path, harness(window) + r'''
int main(void){
    setup();
    resize(&surface,2,540,242);
    assert(!pump(16) && state.focused && state.surface_width==540 && state.width==1200);
    resize(&surface,3,1200,540);
    assert(!pump(16) && !activations);
    /* A real loss and gain before the next Peek used to feed back forever. */
    resize(NULL,4,0,0);
    resize(&surface,5,1200,540);
    resize(&surface,6,1200,540);
    assert(pump(16)==6 && activations==2 && sizes==2);
    assert(state.focused && !state.iconic && !queues->count);
    /* ShowWindow outside activation still emits genuine transitions. */
    CPU c={.rcx=(uintptr_t)&state,.rdx=6};
    assert(show(&c) && show(&c) && pump(16)==3 && state.iconic);
    c.rdx=9;assert(show(&c) && pump(16)==3 && state.focused);
    c=(CPU){.rcx=5,.rdx=8};
    assert(set_cursor_position(&c) && set_cursor_position(&c) && queues->count==1);
    c.rcx=9;assert(set_cursor_position(&c) && queues->count==1);
    event_locked(&state,WM_MOUSEMOVE,0,42,1);
    c.rcx=10;assert(set_cursor_position(&c) && queues->count==3);
    assert(peek(1) && m.x==9 && peek(1) && m.lp==42 && peek(1) && m.x==10 && !peek(1));
    /* Reposting even a private ID cannot keep the PM_REMOVE loop alive. */
    c=(CPU){.rcx=(uintptr_t)&state,.rdx=0x8123};
    for(int pass=0;pass<3;pass++){
        if(pass==2)++seconds;
        assert(post_message(&c,0));
        for(int i=0;i<DRAIN_LIMIT;++i){
            assert(peek(0) && peek(1) && m.message==c.rdx);
            c.rdx=i%4==0?0x8124:0x8123;
            assert(post_message(&c,0));
        }
        assert(!peek(1) && (queues->new_bits&0x108)==0x108);
        assert(peek(0) && peek(1) && m.message==0x8123);
        assert(logs==(pass==2?2:1));
        assert(!strcmp(last_log,"PREY_PUMP msg=0x8123 n=384\n"));
        c=(CPU){.rcx=50+pass,.rdx=80};
        assert(set_cursor_position(&c));
        event_locked(&state,WM_LBUTTONDOWN,1,123,1);
        event_locked(&state,WM_LBUTTONUP,0,123,1);
        assert(peek(1) && m.message==WM_LBUTTONDOWN && queues->keys[1]==128);
        assert(peek(1) && m.message==WM_LBUTTONUP && !queues->keys[1]);
        assert(!peek(1) && !peek(0) && queues->count==1 && (queues->new_bits&2));
        ++frame;
        assert(peek(1) && m.message==WM_MOUSEMOVE && m.x==50+pass && !peek(1));
        c=(CPU){.rcx=(uintptr_t)&state,.rdx=0x8123};
    }
}
''')


def test_coalesced_replacement_keeps_releases(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    compile_run(tmp_path, harness(window) + r'''
int main(void){
    setup();
    event_locked(&state,WM_LBUTTONDOWN,1,123,1);
    event_locked(&state,WM_KEYDOWN,65,1,1);
    assert(pump(8)==2 && queues->keys[1] && queues->keys[65]);
    event_locked(&state,WM_MOUSEMOVE,0,123,1);
    event_locked(&state,WM_LBUTTONUP,0,123,1);
    event_locked(&state,WM_KEYUP,65,1,1);
    ANativeWindow other;
    FrostpunkAndroidEvent term={.type=FP_ANDROID_WINDOW,.window_generation=2};
    assert(accept(&term,&other,3,1200,540));
    resize(&other,3,1200,540);
    assert((queues->new_bits&7)==5 && state.generation==3 && state.native==&other);
    assert(peek(1) && m.message==WM_LBUTTONUP);
    assert(peek(1) && m.message==WM_KEYUP && m.wp==65 && !peek(1));
    assert(!queues->keys[1] && !queues->keys[65] && state.focused && active && !activations);
}
''')


def test_resize_preserves_input_and_restores_host_minimize(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    compile_run(tmp_path, harness(window) + r'''
int main(void){
    setup();
    event_locked(&state,WM_KEYDOWN,65,1,1);
    event_locked(&state,WM_LBUTTONDOWN,1,123,1);
    assert(peek(1) && m.message==WM_KEYDOWN && peek(1) && m.message==WM_LBUTTONDOWN);
    async_keys[65]=async_keys[1]=128;
    physical_mouse_buttons=mouse_buttons=1;
    /* Two pending WINDOW events. acquire_window already sees generation 3. */
    FrostpunkAndroidEvent extent={.type=FP_ANDROID_WINDOW,.window_generation=2};
    assert(!accept(&extent,&surface,3,540,242) && state.generation==2);
    assert(queues->keys[65]==128 && async_keys[65]==128 && queues->keys[1]==128 && async_keys[1]==128);
    assert(mouse_buttons==1 && physical_mouse_buttons==1 && !queues->count);
    physical_mouse_buttons=mouse_buttons=async_keys[1]=0;
    event_locked(&state,WM_LBUTTONUP,0,123,1);
    queues->touch_tickets[0]=42;
    resize(&surface,3,1200,540);
    assert(state.focused && queues->keys[1]==128 && peek(1) && m.message==WM_LBUTTONUP);
    assert(!queues->keys[1] && delivered_touch==42 && !peek(1));
    assert(queues->keys[65]==128 && async_keys[65]==128);
    ANativeWindow other;
    /* A controls event can beat the WINDOW packet into the host queue. */
    FrostpunkAndroidEvent text={.type=FP_ANDROID_TEXT,.window_generation=4,.keycode=65};
    assert(!accept(&text,&surface,4,0,0) && peek(1) && m.message==WM_CHAR && m.wp==65);
    assert(state.generation==3 && !accept(&text,&other,4,0,0) && !peek(1));
    extent.window_generation=4;
    assert(accept(&extent,&other,4,1200,540) && !queues->keys[65] && !async_keys[65]);
    text.window_generation=3;
    assert(!accept(&text,&other,4,0,0) && !peek(1));

    /* Dispatch the entire loss before RESUME, with no surface until later. */
    setup();
    resize(NULL,2,0,0);
    assert(pump(16)==3 && state.iconic && !active && !state.focused);
    focus(0);focus(1);
    assert(host_focus && !state.native && state.iconic && !pump(16));
    resize(&surface,3,1200,540);
    assert(state.focused && !state.iconic && !(state.style&0x20000000u));
    assert(pump(16)==3 && activations==2 && sizes==2 && active && !queues->count);
    resize(&surface,4,1200,540);
    assert(!pump(16));

    /* PAUSE can also precede TERM_WINDOW. */
    focus(0);assert(pump(16)==3 && !active);
    resize(NULL,5,0,0);focus(1);resize(&surface,6,1200,540);
    assert(pump(16)==3 && active && state.focused && !state.iconic);
    /* An explicit, independent guest minimize survives surface acquisition. */
    CPU c={.rcx=(uintptr_t)&state,.rdx=6};
    assert(show(&c) && pump(16)==3 && state.iconic);
    resize(NULL,7,0,0);focus(0);focus(1);resize(&surface,8,1200,540);
    assert(!pump(16) && state.iconic && !state.focused);
}
''')


def test_deferred_feedback_deadline_wake_and_warp_order(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    compile_run(tmp_path, harness(window) + r'''
static void burst(void){
    CPU c={.rcx=(uintptr_t)&state,.rdx=0x8123};
    for(unsigned i=0;i<513;++i){c.r8=i;assert(post_message(&c,0));}
    for(unsigned i=0;i<512;++i)assert(peek(1) && m.message==0x8123 && m.wp==i);
    assert(!peek(1) && queues->count>=1 && (queues->new_bits&0x108)==0x108 && signaled);
    assert(peek(1) && m.message==0x8123 && m.wp==512);
}
int main(void){
    setup();
    queues->event=queues;queues->waiting=1;queues->wake_mask=0x108;
    burst();
    assert(!peek(1) && !queues->count && !signaled);
    synthetic_locked(&state,WM_SIZE,0,123,1);
    assert(!peek(1) && !peek(0) && signaled && (queues->new_bits&0x108)==0x108);
    /* Even a guest-posted feedback ID must be visible while the host's is held. */
    CPU c={.rcx=(uintptr_t)&state,.rdx=WM_SIZE,.r9=456};
    assert(post_message(&c,0) && peek(1) && m.message==WM_SIZE && m.lp==456 && signaled);
    assert(!peek(1));
    nanos=40000000;burst();assert(!peek(1) && signaled);
    nanos=50000000;
    assert(peek(1) && m.message==WM_SIZE && m.lp==123 && !signaled && !peek(1));

    burst();assert(!peek(1));
    queues->wake_mask=2;
    c=(CPU){.rcx=10,.rdx=20};
    assert(set_cursor_position(&c) && !peek(1) && signaled);
    mouse_x=50;event_locked(&state,WM_MOUSEMOVE,0,point_parameter(50,20),1);
    event_locked(&state,WM_LBUTTONDOWN,1,123,1);queues->touch_tickets[queues->count-1]=77;
    assert(peek(0) && m.x==50 && queues->count==3);
    assert(peek(1) && m.message==WM_MOUSEMOVE && m.x==50 && !signaled);
    assert(peek(1) && m.message==WM_LBUTTONDOWN && delivered_touch==77);
    ++frame;assert(!peek(1) && !queues->count && !(queues->new_bits&2));
    /* A warp requested after the real move must survive the compaction. */
    queues->wake_mask=0x108;burst();assert(!peek(1));
    assert(set_cursor_position(&c));
    mouse_x=60;event_locked(&state,WM_MOUSEMOVE,1,point_parameter(60,20),1);
    c.rcx=70;assert(set_cursor_position(&c));
    assert(peek(1) && m.x==60 && !peek(1) && queues->count==1);
    ++frame;assert(peek(1) && m.x==70 && !peek(1));
}
''')


def test_pointer_wake_only_on_change(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    compile_run(tmp_path, r'''
#include <assert.h>
typedef struct {int looper;} App;
typedef struct {App *app;int pointer_wanted;} app_context;
static int pointer_class=1,pointer_show=1,wakes;
static void ALooper_wake(int looper){assert(looper==7);++wakes;}
''' + block(app, 'static int set_pointer_visible(') + r'''
int main(void){
    App app={7};app_context c={.app=&app};
    for(int i=0;i<10000;++i)assert(set_pointer_visible(&c,0));
    assert(wakes==1 && c.pointer_wanted==1);
    assert(set_pointer_visible(&c,1) && set_pointer_visible(&c,1));
    assert(wakes==2 && c.pointer_wanted==2);
}
''')
