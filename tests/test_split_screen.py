"""A window of another shape (split screen, unfolded phone): the picture keeps its shape between black bars, and touch
hits what lies under the finger. The drawing with bars in all four rotations is in test_present_rotation.py."""
from pathlib import Path

from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
FIT = (ROOT / 'android/vulkan/present_fit.h').read_text(encoding='utf-8')


def test_fit_rectangle(tmp_path):
    compile_run(tmp_path, '#include <assert.h>\n' + FIT + r'''
static int x,y,w,h;
static int fit(int ww,int wh,int gw,int gh){return prey_present_fit(ww,wh,gw,gh,&x,&y,&w,&h);}
int main(void){
 /* The split screen of the report: bars above and below. */
 assert(fit(1132,1080,1200,540)&&x==0&&y==285&&w==1132&&h==509);
 /* Taller and wider windows, larger and smaller than the game. */
 assert(fit(1080,2400,1200,540)&&x==0&&w==1080&&h==486&&y==957);
 assert(fit(2400,1080,960,540)&&y==0&&h==1080&&w==1920&&x==240);
 assert(fit(600,200,1200,540)&&y==0&&h==200&&w==444&&x==78);
 /* An unfolded phone. */
 assert(fit(2208,1840,1200,540)&&x==0&&w==2208&&h==994&&y==423);
 /* Same shape, or rounding of the render scale: the whole window, as before. */
 assert(!fit(2400,1080,1200,540)&&!x&&!y&&w==2400&&h==1080);
 assert(!fit(1080,486,1200,540)&&w==1080&&h==486);
 assert(!fit(2424,1080,1216,544)&&!fit(2400,1080,483,216)&&w==2400&&h==1080);
 assert(!fit(1019,500,1000,500)&&fit(1021,500,1000,500)&&w==1000&&x==10);
 /* Nothing to divide by, extreme sizes. */
 assert(!fit(0,0,1200,540)&&!fit(1080,2400,0,540)&&!w==0);
 assert(fit(1,16384,16384,1)&&w==1&&h==1&&fit(16384,1,1,16384)&&w==1&&h==1);
 for(int ww=100;ww<3000;ww+=97)for(int wh=100;wh<3000;wh+=89){
  int bars=fit(ww,wh,1200,540);
  assert(w>0&&h>0&&x>=0&&y>=0&&x+w<=ww&&y+h<=wh);
  if(bars){assert(w==ww||h==wh);assert(w*540-h*1200<=1200&&h*1200-w*540<=1200);assert(2*x+w>=ww-1&&2*y+h>=wh-1);}
 }
}
''')


def test_touch_points_and_bars(tmp_path):
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    begin = window.index('/* From the Android window to the guest')
    gesture = window[begin:window.index('void prey_physical_pad_input(void) {')]
    rest = window[window.index('static int touch_trace;'):window.index('static void touch_gesture_locked(')]
    rest += block(window, 'static void touch_gesture_locked(')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PROP_VALUE_MAX 92
enum {AMOTION_EVENT_ACTION_DOWN,AMOTION_EVENT_ACTION_UP,AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_ACTION_CANCEL,
      AMOTION_EVENT_ACTION_POINTER_DOWN=5,AMOTION_EVENT_ACTION_POINTER_UP};
enum {CURSOR_PHYSICAL,CURSOR_TOUCH,CURSOR_SWIPE_LEFT,CURSOR_SWIPE_RIGHT};
enum {WM_MOUSEMOVE=0x200,WM_LBUTTONDOWN,WM_LBUTTONUP,WM_RBUTTONDOWN=0x204,WM_RBUTTONUP,WM_MBUTTONDOWN=0x207,WM_MBUTTONUP,WM_MOUSEWHEEL=0x20a};
typedef struct {int32_t width,height,surface_width,surface_height;} guest_window;
typedef struct {uint32_t action;int pointer_id,width,height;float x,y;} FrostpunkAndroidEvent;
static const char *bars_property="";static int popups;static uint32_t clock_ms=1000;
static int __system_property_get(const char *n,char *v){strcpy(v,strcmp(n,"debug.prey.rdvk_bars")?"":bars_property);return (int)strlen(v);}
static uint32_t milliseconds(void){return clock_ms;}
static uint32_t mouse_buttons,gesture_mouse_buttons,contact_serial,contact_origin;
static uint8_t async_keys[256],async_pressed[256];
static int32_t mouse_x,mouse_y,mouse_dz;static int pointer_outside,pointer_valid,primary_pointer=-1,prompt_contact;
static unsigned queued_cursor_kind,contact_kind=CURSOR_TOUCH;static _Atomic uint64_t delivered_cursor;
static uint32_t source_buttons(int s,uint32_t b){return gesture_mouse_buttons=b;}
static void push_edge_locked(unsigned a,unsigned b,uint32_t c,uint32_t t){}
static uint64_t point_parameter(int32_t x,int32_t y){return (uint16_t)x|(uint64_t)(uint16_t)y<<16;}
static struct {unsigned msg;int x,y;} log_[64];static int logged;
static void event_locked(guest_window *w,unsigned m,uint64_t wp,uint64_t lp,uint32_t t){
 log_[logged].msg=m;log_[logged].x=(int16_t)lp;log_[logged++].y=(int16_t)(lp>>16);assert(logged<60);}
static void mouse_leave_locked(guest_window *w,uint32_t t){}
static int32_t coordinate(float value,float scale){return (int32_t)floor((double)value*scale+.5);}
''' + FIT + gesture.replace('int prey_info_popups(void) __attribute__((weak));', 'static int prey_info_popups(void){return popups;}')
        + rest + r'''
static guest_window game={1200,540,0,0};static int back;
static void touch(unsigned action,float x,float y){
 FrostpunkAndroidEvent e={action,0,1132,1080,x,y};clock_ms+=20;touch_gesture_locked(&game,&e,clock_ms,&back);}
static int count(unsigned msg){int n=0;for(int i=0;i<logged;++i)n+=log_[i].msg==msg;return n;}
static void tap(float x,float y){logged=0;back=0;touch(0,x,y);touch(1,x,y);assert(touch_state==TOUCH_IDLE&&!mouse_buttons);}
static void hits(float x,float y,int gx,int gy){tap(x,y);assert(count(WM_LBUTTONDOWN)==1&&count(WM_LBUTTONUP)==1);
 for(int i=0;i<logged;++i)assert(abs(log_[i].x-gx)<=1&&abs(log_[i].y-gy)<=1&&log_[i].x>=0&&log_[i].x<1200&&log_[i].y>=0&&log_[i].y<540);}
static void nothing(float x,float y){tap(x,y);assert(!logged&&!back);}
int main(void){
 /* The picture is 1132x509 at 0,285: its corners and its middle. */
 hits(0,285,0,0);hits(1131.9f,285,1199,0);hits(0,793.9f,0,539);hits(1131.9f,793.9f,1199,539);hits(566,539.5f,600,270);
 /* Bars above and below, right beside the picture too. */
 nothing(566,284.5f);nothing(566,794.5f);nothing(0,0);nothing(1131,1079);nothing(400,950); /* the last: a tap of B5, traced as game=424,539 */
 /* Neither a swipe nor a long press on a bar does anything, even when it enters the picture. */
 logged=0;touch(0,300,100);touch(2,300,200);touch(2,300,600);clock_ms+=500;touch(2,310,600);touch(1,310,600);assert(!logged&&touch_state==TOUCH_IDLE);
 logged=0;touch(0,300,100);clock_ms+=500;touch(2,300,100);touch(1,300,100);assert(!logged);
 /* The next contact works. A drag from the picture into the bar ends at the edge, with its release. */
 logged=0;touch(0,566,500);touch(2,700,500);touch(2,700,1000);assert(mouse_buttons==1);touch(1,700,1000);
 assert(!mouse_buttons&&count(WM_LBUTTONDOWN)==1&&count(WM_LBUTTONUP)==1&&log_[logged-1].y==539);
 /* A help panel closes by a tap beside it: the bar is beside it. Nothing is pressed. */
 popups=1;tap(566,100);assert(back&&!logged);
 logged=0;back=0;touch(0,566,100);clock_ms+=500;touch(2,566,540);assert(!logged&&!mouse_buttons);touch(1,566,540);assert(!logged);popups=0;
 /* Bars at the sides. */
 game=(guest_window){540,540,0,0};hits(26.5f,540,0,270);hits(1105,540,539,270);nothing(25,540);nothing(1107,540);
 /* The window has the shape of the game: as before, up to the last pixel. */
 game=(guest_window){566,540,0,0};hits(1,1,1,1);tap(1131.9f,1079.9f);assert(count(WM_LBUTTONDOWN)==1&&log_[0].x==566&&log_[0].y==540);
 /* Switched off: stretched, as before. */
 game=(guest_window){1200,540,0,0};bars_property="0";hits(566,100,600,50);
}
''')


def test_renderer_and_input_share_the_rule():
    present = (ROOT / 'android/vulkan/lib/present.cpp').read_text(encoding='utf-8')
    window = (ROOT / 'android/host/win64_window.c').read_text(encoding='utf-8')
    for text in (present, window):
        assert '../vulkan/present_fit.h"' in text or '../present_fit.h"' in text
        assert 'debug.prey.rdvk_bars' in text and 'prey_present_fit(' in text
    assert window.count('picture_point(w,event,') == 2 and '(float)w->width/physical_width' not in window
