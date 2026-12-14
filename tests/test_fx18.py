"""Execute the shipped HWND restore: pad uses the keyboard/touch input path."""
from pathlib import Path

from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def test_pad_restore_uses_input_path_not_surface_install(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    accept = block(window, 'static void accept_event(')
    preamble = accept[accept.index('    int input_restore='):accept.index('    if(event->type==FP_ANDROID_WINDOW && w)')]
    surface = block(accept, 'if(event->type==FP_ANDROID_WINDOW && w)')
    focus = block(accept, 'if(event->type==FP_ANDROID_FOCUS) {')
    deferred = window[window.index('            guest_window *restore=msg.message==WM_SETFOCUS?'):window.index('            if(q->touch_tickets[selected])')]
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    axis = block(app, 'static int pad_axis_significant(')
    note = block(app, 'static void pad_note_restore(')
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
enum {FP_ANDROID_WINDOW=1,FP_ANDROID_FOCUS,FP_ANDROID_KEY,FP_ANDROID_TEXT,FP_ANDROID_MOTION,
 FP_ANDROID_RELATIVE=7,FP_ANDROID_CANCEL_INPUT=8,FP_ANDROID_PAD_RESTORE=9};
enum {WM_SIZE=5,WM_ACTIVATE,WM_SETFOCUS,WM_KILLFOCUS};
typedef int ANativeWindow;
typedef struct {int type,focused,action;uint64_t window_generation;uint32_t keycode;} FrostpunkAndroidEvent;
typedef struct {ANativeWindow *native;int visible,iconic,focused;uint32_t style;
 int width,height,surface_width,surface_height;uint64_t generation,restore_focus_generation;} guest_window;
static guest_window state;static int host_focus,pointer_outside;
static int sizes,activations,focuses,traces,keys;static ANativeWindow native;
static char line[160];static uint64_t last_size;
static void cancel_input_locked(int discard){}
static void release_scans_locked(uint32_t time){}
static void mouse_leave_locked(guest_window *w,uint32_t time){}
static uint64_t point_parameter(int x,int y){return (uint16_t)x|((uint32_t)(uint16_t)y<<16);}
static void event_locked(guest_window *w,int msg,uint64_t wp,uint64_t lp,uint32_t time){
 if(msg==WM_SIZE&&!wp){++sizes;last_size=lp;}
 if(msg==WM_ACTIVATE&&wp)++activations;
 if(msg==WM_SETFOCUS)++focuses;
 if(msg!=WM_SIZE&&msg!=WM_ACTIVATE&&msg!=WM_SETFOCUS&&msg!=WM_KILLFOCUS)++keys;
}
static int trace(FILE *file,const char *format,...){
 va_list ap;va_start(ap,format);vsnprintf(line,sizeof line,format,ap);va_end(ap);++traces;return 0;
}
#define fprintf trace
static void accept(const FrostpunkAndroidEvent *event,ANativeWindow *replacement,uint64_t generation){
 guest_window *w=&state;ANativeWindow *release=NULL;
 int cancel_input=0,width=1280,height=720;uint32_t time=1;
''' + preamble + surface + ' else ' + focus + r'''
}
static void send(int type,int focused,uint64_t gen,ANativeWindow *replacement){
 FrostpunkAndroidEvent event={type,focused,0,gen,0};accept(&event,replacement,gen);
}
static void setup(void){
 state=(guest_window){.native=&native,.visible=1,.iconic=1,.style=0x20000000u,
  .width=1390,.height=632,.generation=1};
 host_focus=pointer_outside=sizes=activations=focuses=traces=keys=0;line[0]=0;last_size=0;
}
static guest_window *window_locked(uint64_t hwnd){return hwnd==1?&state:NULL;}
static int remove_focus(void){struct {int message;uint64_t hwnd;} msg={WM_SETFOCUS,1};
''' + deferred + r'''
 return resized;
}
int main(void){
 /* Resume arrives before the replacement surface: install does not restore. */
 setup();send(FP_ANDROID_FOCUS,0,1,NULL);send(FP_ANDROID_WINDOW,0,2,NULL);
 send(FP_ANDROID_FOCUS,1,2,NULL);
 assert(state.iconic&&!state.focused&&!sizes&&!focuses&&!traces);
 send(FP_ANDROID_WINDOW,0,3,&native);
 assert(state.iconic&&!state.focused&&!sizes&&!traces);
 assert(state.generation==3&&host_focus);
 /* The first pad sample takes the input restore, exactly once. */
 send(FP_ANDROID_PAD_RESTORE,0,3,NULL);
 assert(!state.iconic&&state.focused&&sizes==1&&activations==1&&focuses==1&&traces==1&&!keys);
 assert(!(state.style&0x20000000u));
 assert(!strcmp(line,"PREY_FOCUS_RESTORE reason=pad iconic=1 focused=0 gen=3 size=1390x632\n"));
 assert(last_size==point_parameter(1390,632));
 send(FP_ANDROID_PAD_RESTORE,0,3,NULL);send(FP_ANDROID_WINDOW,0,3,&native);
 assert(sizes==1&&activations==1&&focuses==1&&traces==1);
 /* Deferred generation repair stays available for SDL minimizing while draining loss. */
 state.iconic=1;state.style|=0x20000000u;state.focused=0;state.restore_focus_generation=3;
 assert(remove_focus()==1&&!state.iconic&&state.focused&&!state.restore_focus_generation);
 state.iconic=1;state.restore_focus_generation=2;assert(!remove_focus()&&state.iconic);
 state.restore_focus_generation=3;host_focus=0;assert(!remove_focus()&&state.iconic);
 host_focus=1;state.visible=0;assert(!remove_focus()&&state.iconic);
 state.visible=1;state.native=NULL;assert(!remove_focus()&&state.iconic);
 /* Resume with an existing surface still takes the original focus path and does not log. */
 setup();send(FP_ANDROID_FOCUS,1,1,NULL);
 assert(!state.iconic&&state.focused&&sizes==1&&focuses==1&&!traces);
 /* A second pause/resume rearms exactly one pad diagnostic. */
 send(FP_ANDROID_FOCUS,0,1,NULL);state.iconic=1;state.focused=0;state.style|=0x20000000u;
 send(FP_ANDROID_WINDOW,0,2,NULL);send(FP_ANDROID_FOCUS,1,2,NULL);send(FP_ANDROID_WINDOW,0,3,&native);
 assert(state.iconic&&sizes==1&&traces==0);
 send(FP_ANDROID_PAD_RESTORE,0,3,NULL);assert(sizes==2&&traces==1&&!state.iconic);
 send(FP_ANDROID_PAD_RESTORE,0,3,NULL);assert(sizes==2&&traces==1);
 /* Keyboard and touch keep the same-generation repair, with one line each. */
 setup();host_focus=1;send(FP_ANDROID_KEY,0,1,NULL);
 assert(!state.iconic&&state.focused&&sizes==1&&focuses==1&&traces==1);
 assert(!strcmp(line,"PREY_FOCUS_RESTORE reason=key iconic=1 focused=0 gen=1 size=1390x632\n"));
 send(FP_ANDROID_KEY,0,1,NULL);assert(sizes==1&&traces==1);
 setup();host_focus=1;send(FP_ANDROID_TEXT,0,1,NULL);
 assert(!strcmp(line,"PREY_FOCUS_RESTORE reason=key iconic=1 focused=0 gen=1 size=1390x632\n"));
 setup();host_focus=1;send(FP_ANDROID_MOTION,0,1,NULL);
 assert(!strcmp(line,"PREY_FOCUS_RESTORE reason=touch iconic=1 focused=0 gen=1 size=1390x632\n"));
 send(FP_ANDROID_MOTION,0,1,NULL);assert(sizes==1&&traces==1);
 setup();host_focus=1;send(FP_ANDROID_KEY,0,0,NULL);assert(state.iconic&&!sizes&&!traces);
 setup();send(FP_ANDROID_KEY,0,1,NULL);assert(state.iconic&&!sizes&&!traces);
 setup();send(FP_ANDROID_MOTION,0,1,NULL);assert(state.iconic&&!sizes&&!traces);
 /* Hidden, background, absent surface, stale generation: pad does not restore. */
 setup();host_focus=1;state.visible=0;send(FP_ANDROID_PAD_RESTORE,0,1,NULL);
 assert(state.iconic&&!sizes&&!traces);
 setup();send(FP_ANDROID_PAD_RESTORE,0,1,NULL);assert(state.iconic&&!sizes&&!traces);
 setup();host_focus=1;state.native=NULL;send(FP_ANDROID_PAD_RESTORE,0,1,NULL);
 assert(state.iconic&&!sizes&&!traces);
 setup();host_focus=1;send(FP_ANDROID_PAD_RESTORE,0,0,NULL);assert(state.iconic&&!sizes&&!traces);
}
'''
    compile_run(tmp_path, source)
    gates = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#define EVENTS 4
#define FP_ANDROID_PAD_RESTORE 9
typedef struct {int type;} FrostpunkAndroidEvent;
typedef struct {int count,head;FrostpunkAndroidEvent events[EVENTS];int mutex;} app_context;
static int pushes;
static void push(app_context *c,FrostpunkAndroidEvent event){
 assert(event.type==FP_ANDROID_PAD_RESTORE);
 c->events[(c->head+c->count)%EVENTS]=event;if(c->count<EVENTS)++c->count;++pushes;
}
#define pthread_mutex_lock(m) (void)(m)
#define pthread_mutex_unlock(m) (void)(m)
''' + axis + '\n' + note + r'''
int main(void){
 assert(!pad_axis_significant(0,0,0,0,0,0,0,0));
 assert(!pad_axis_significant(.25f,.5f,.15f,.15f,.25f,.25f,.25f,.25f));
 assert(pad_axis_significant(.51f,0,0,0,0,0,0,0));
 assert(pad_axis_significant(0,-.51f,0,0,0,0,0,0));
 assert(pad_axis_significant(0,0,.16f,0,0,0,0,0));
 assert(pad_axis_significant(0,0,0,0,0,-.26f,0,0));
 app_context c={0};
 pad_note_restore(&c);pad_note_restore(&c);assert(pushes==1&&c.count==1);
 c.count=0;pad_note_restore(&c);assert(pushes==2);
}
'''
    compile_run(tmp_path, gates)
