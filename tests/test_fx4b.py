"""Round 4b regressions execute the shipped queue and handle implementations."""
from pathlib import Path
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]


def test_travel_localization_and_mooncrash_gate(tmp_path):
    import re
    java = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    rows = re.findall(r'tr\("Travel: ([^"]+)", "Перейти: ([^"]+)"\)', java)
    assert len(rows) == 16
    assert rows[0] == ('Ending', 'Финал')
    assert rows[8] == ('Character selection', 'Выбор персонажа')
    assert all(re.search('[А-Яа-я]', russian) for _, russian in rows)
    travel = (ROOT / 'android/host/prey_qa_travel.inc').read_text()
    catalog = travel[travel.index('typedef struct'):travel.index('static const char *qa_level_name(')]
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
enum {TRAVEL_FIRST=11,CHEAT_COUNT=27};
''' + catalog + r'''
typedef int CPU;
static int prey_edition_is_base(void){return 0;}
typedef struct {struct {uint64_t game,is_dev_mode,set_dev_mode;} addresses;
 struct {unsigned game_framework,system_is_dev;} offsets;} Edition;
static Edition edition;
static Edition *prey_edition(void){assert(0);return &edition;}
static uint64_t invoke(CPU *c,uint64_t p,unsigned off,unsigned n,void *a){assert(0);return 0;}
static uint64_t rd64(uint64_t a){assert(0);return 0;}
static unsigned rd8(uint64_t a){assert(0);return 0;}
static uint64_t virtual_method(uint64_t p,unsigned off){assert(0);return 0;}
static const char *qa_level_name(CPU *c,uint64_t f){assert(0);return 0;}
static uint64_t settings_system(uint64_t c){assert(0);return 0;}
static int begin_cheat(CPU *c,uint64_t s,unsigned id){assert(0);return 0;}
static void method(CPU *c,uint64_t p,unsigned off,const char *s,void *a){assert(0);}
static void call_guest(CPU *c,uint64_t p,uint64_t a,unsigned n,void *args){assert(0);}
static unsigned world_frame;
#define atomic_store(p,v) assert(0)
''' + block(travel, 'static void qa_default_entry(') + block(travel, 'static int qa_travel(') + r'''
int main(void){CPU cpu=0;for(int i=0;i<16;++i)assert(!qa_travel(&cpu,0,qa_destinations[i].level));}
'''
    compile_run(tmp_path, source)


def test_split_paces_complete_pairs_and_validates_instances(tmp_path):
    app = (ROOT / 'android/app/app.c').read_text()
    bridge = (ROOT / 'android/host/prey_input_bridge.c').read_text()
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define EVENTS 256
#define AKEY_EVENT_ACTION_DOWN 0
#define AKEY_EVENT_ACTION_UP 1
#define FP_ANDROID_KEY 1
#define FP_ANDROID_CANCEL_INPUT 2
#define FP_ANDROID_FOCUS 3
#define FP_ANDROID_RELATIVE 4
#define FP_ANDROID_MOTION 5
#define AMOTION_EVENT_ACTION_MOVE 2
#define AMOTION_EVENT_ACTION_HOVER_MOVE 7
#define AINPUT_SOURCE_KEYBOARD 0x101
typedef struct {int type,action,keycode,window_generation,source,buttons,pointer_id;
 float x,y,scroll_x,scroll_y;uint64_t time_ns;} FrostpunkAndroidEvent;
typedef struct {int mutex,changed,generation,count,head,wake_sequence;FrostpunkAndroidEvent events[EVENTS];} app_context;
static app_context queue;
static void pthread_mutex_lock(int *p){}
static void pthread_mutex_unlock(int *p){}
static void pthread_cond_broadcast(int *p){}
static int controls_mu;
static app_context *controls_context=&queue;
struct timespec {uint64_t tv_sec,tv_nsec;};
#define CLOCK_MONOTONIC 1
static void clock_gettime(int clock,struct timespec *t){t->tv_sec=1;t->tv_nsec=0;}
''' + ''.join(block(app, name) for name in (
        'static int merge_motion(', 'static int push_pair(', 'static void push(',
        'int prey_android_key_pair(')) + r'''
static void press_key(int key){assert(0);}
#define JNIEXPORT
#define JNICALL
#define atomic_load(p) (*(p))
#define atomic_store(p,v) (*(p)=(v))
typedef void JNIEnv;typedef void *jclass;typedef int jint,jboolean;
typedef struct {unsigned rax,rsp;} CPU;
static unsigned split_actions[32],split_read,split_write,split_instance;
static int split_focused=1,split_mu;
static uint64_t now=100,split_visible_until;
static uint64_t split_millis(void){return now;}
''' + block(bridge, 'JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(') + block(bridge, 'static unsigned split_action_pop(unsigned instance) {') + block(bridge, 'void prey_split_focus(') + r'''
static void report(const char *args){CPU state={0},*c=&state;const char *cmd="portInventorySplit";
''' + block(bridge, 'if (!strcmp(cmd, "portInventorySplit")) {') + r'''
}
static void action(int a,int n){Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(0,0,a,n,0,split_instance);}
int main(void){
 report("open|1");action(1,100);action(1,100);action(3,1);
 int delivered=0;
 while(delivered<201){
   while(split_action_pop(1)){}
   assert(queue.count<=256 && queue.count%2==0);
   /* Backpressure must preserve every accepted pair and retry the pending action. */
   for(int i=0;i<queue.count;i+=2){
     FrostpunkAndroidEvent a=queue.events[(queue.head+i)%256],b=queue.events[(queue.head+i+1)%256];
     assert(a.action==0 && b.action==1 && a.keycode==b.keycode);
     assert(a.keycode==(delivered==200?66:51));++delivered;
   }
   queue.head=(queue.head+queue.count)%256;queue.count=0;
 }
 assert(split_read==split_write);
 action(3,1);now=1000;assert(!split_action_pop(1)); /* expired pop preserves it */
 report("visible|1");assert(split_action_pop(1)==19);queue.count=0;
 action(3,1);report("close|1");report("open|2");report("visible|1");
 assert(!split_action_pop(1));assert(!split_action_pop(2));
 action(3,1);report("visible|1");assert(split_action_pop(2)==19);queue.count=0;
 assert(!Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(0,0,3,1,0,1));
 report("open|3");action(3,1);prey_split_focus(0);report("visible|3");
 assert(!split_action_pop(3));prey_split_focus(1);report("visible|3");assert(!split_action_pop(3));
 queue.count=255;assert(!prey_android_key_pair(51));assert(queue.count==255);
 /* Overflow cancels held input before the incoming event; no orphaned down survives. */
 queue.count=0;queue.head=101;queue.generation=7;
 for(int i=0;i<128;++i)assert(prey_android_key_pair(51));
 assert(queue.count==256 && !prey_android_key_pair(66));
 push(&queue,(FrostpunkAndroidEvent){.type=FP_ANDROID_KEY,.keycode=99,.action=AKEY_EVENT_ACTION_UP});
 assert(queue.count==2);
 FrostpunkAndroidEvent cancel=queue.events[queue.head],up=queue.events[(queue.head+1)%EVENTS];
 assert(cancel.type==FP_ANDROID_CANCEL_INPUT && cancel.window_generation==7);
 assert(up.type==FP_ANDROID_KEY && up.keycode==99 && up.action==AKEY_EVENT_ACTION_UP && up.window_generation==7);
 assert(prey_android_key_pair(66));
 assert(queue.count==4 && queue.events[2].keycode==66 && queue.events[2].action==AKEY_EVENT_ACTION_DOWN);
 assert(queue.events[3].keycode==66 && queue.events[3].action==AKEY_EVENT_ACTION_UP);
}
'''
    compile_run(tmp_path, source)


def test_iocp_real_handles_grow_close_and_reuse(tmp_path):
    text = (ROOT / 'android/host/win64_kernel.c').read_text()
    declarations = text[text.index('enum { OBJ_EVENT='):text.index('typedef struct view {')]
    table = text[text.index('static handle **handle_table;'):text.index('static object *find_name(')]
    quarantine = text[text.index('#define SEM_QUARANTINE'):text.index('static object *new_object(')]
    assoc = text[text.index('#define IOCP_ASSOC_CAP'):text.index('static void iocp_post_locked(')]
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <stdatomic.h>
#include <inttypes.h>
#include <io.h>
#define close _close
#define strcasecmp _stricmp
#define strdup _strdup
typedef int pthread_t,pthread_mutex_t,pthread_cond_t,dev_t,ino_t,DIR,fp_data_file;
static void pc_release(void *p){assert(0);}
static int pthread_mutex_destroy(int *p){assert(0);return 0;}
static void fp_data_close(fp_data_file *f){assert(0);}
static int closedir(DIR *p){assert(0);return 0;}
static int pthread_cond_destroy(int *p){return 0;}
static int pthread_cond_broadcast(int *p){return 0;}
static void prey_diag_level_pak(const char *p){}
enum {ERROR_INVALID_HANDLE=6,ERROR_NOT_ENOUGH_MEMORY=8,ERROR_ACCESS_DENIED=5};
static unsigned error;
static uint64_t error_value(unsigned e,uint64_t v){error=e;return v;}
static void win64_set_error(unsigned e){error=e;}
static int pthread_cond_init(int *p,int *a){return 0;}
static int wait_clock;
''' + declarations + r'''
static object *objects;static handle *handles;
static uint64_t next_handle=UINT64_C(0xe5e60000);
static void fast_handle_set(uint64_t id,object *o){assert(0);}
''' + table + quarantine + r'''
static int fail_alloc;
static void *assoc_realloc(void *p,size_t n){return fail_alloc?NULL:realloc(p,n);}
#define realloc assoc_realloc
''' + assoc + r'''
#undef realloc
''' + ''.join(block(text, name) for name in (
        'static object *new_object(', 'static void release_object(', 'static uint64_t new_handle(',
        'static int close_handle(')) + r'''
typedef struct {uint64_t rcx,rdx,r8;} CPU;
enum {ERROR_INVALID_PARAMETER=87};
#define RETURN(v) return (v)
static uint64_t associate(uint64_t file,uint64_t port,uint64_t key){
 CPU state={file,port,key},*c=&state;const char *name="CreateIoCompletionPort";
''' + block(text, 'if(!strcmp(name,"CreateIoCompletionPort")){') + r'''
 return 0;
}
int main(void){
 FILE *seed=tmpfile();assert(seed);uint64_t ids[600],port,key;
 uint64_t completion=associate(UINT64_MAX,0,0);assert(completion);
 for(int i=0;i<600;++i){
   object *o=new_object(OBJ_FILE,NULL);assert(o);o->u.file.fd=_dup(_fileno(seed));assert(o->u.file.fd>=0);
   ids[i]=new_handle(o,0,0);assert(ids[i]);
   if(i==256){fail_alloc=1;assert(!associate(ids[i],completion,i+1)&&error==8);fail_alloc=0;}
   assert(associate(ids[i],completion,i+1)==completion && !error);
 }
 for(int i=0;i<600;++i){assert(iocp_lookup_locked(ids[i],&port,&key)&&port==completion&&key==i+1);}
 for(int i=0;i<600;++i){assert(close_handle(ids[i]));assert(!iocp_lookup_locked(ids[i],0,0));}
 next_handle=ids[0]-8;
 object *o=new_object(OBJ_FILE,NULL);o->u.file.fd=_dup(_fileno(seed));
 uint64_t reused=new_handle(o,0,0);assert(reused==ids[0]);assert(!iocp_lookup_locked(reused,0,0));
 assert(iocp_remember_locked(reused,19,999));assert(iocp_lookup_locked(reused,&port,&key)&&port==19&&key==999);
 assert(close_handle(reused));assert(close_handle(completion));fclose(seed);free(iocp_assoc);free(handle_table);
}
'''
    compile_run(tmp_path, source)
