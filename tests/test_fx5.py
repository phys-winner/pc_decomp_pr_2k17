"""Travel regressions execute shipped C; the fixture is projected from doors.csv."""
from pathlib import Path
import ast
import csv
import json
import subprocess
import sys
from test_fx2 import block, compile_run

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / 'android/host'


def test_door_fixture_and_shipped_travel(tmp_path):
    fixture = list(csv.DictReader((ROOT/'tests/travel_doors.csv').open()))
    original = ROOT/'build/ak/n/doors.csv'
    if original.exists():
        projected = [dict(source=r['source'], destination=r['destination'],
                          entry=r['authored_arrival_tokens']) for r in csv.DictReader(original.open())]
        assert fixture == projected
    text = (HOST/'prey_qa_travel.inc').read_text()
    catalog = text[text.index('typedef struct'):text.index('static const char *qa_level_name(')]
    pairs = {}
    for row in fixture:
        if row['destination']:
            pairs.setdefault((row['source'], row['destination']), set()).update(filter(None, row['entry'].split('|')))
    checks = []
    for (source, destination), entries in pairs.items():
        args = ','.join(json.dumps(s) for s in (source, destination))
        allowed = ' || '.join('!strcmp(entry,'+json.dumps(e)+')' for e in sorted(entries)) or '1'
        checks.append('{ setup('+args+'); assert(qa_travel(&cpu,1,destination)); assert('+allowed+'); }')
        for entry in entries:
            checks.append('{ setup('+args+'); assert(qa_travel(&cpu,1,'+json.dumps(destination+','+entry)+')); assert(!strcmp(entry,'+json.dumps(entry)+')); }')
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
enum {TRAVEL_FIRST=10,CHEAT_COUNT=26};
''' + catalog + r'''
typedef int CPU;
static int base=1,busy;
static int prey_edition_is_base(void){return base;}
typedef struct {struct {uint64_t game,is_dev_mode,set_dev_mode;} addresses;
 struct {unsigned game_framework,system_is_dev;} offsets;} Edition;
static Edition edition={.addresses={10,20,30},.offsets={4,8}};
static Edition *prey_edition(void){return &edition;}
static uint64_t invoke(CPU *c,uint64_t p,unsigned off,unsigned n,void *a){return 100;}
static uint64_t rd64(uint64_t a){return 100;}
static unsigned rd8(uint64_t a){return busy;}
static uint64_t virtual_method(uint64_t p,unsigned off){return off==0x2a8?UINT64_C(0x1805C8A80):20;}
static const char *source,*destination; static char entry[96];
static const char *qa_level_name(CPU *c,uint64_t f){return source;}
static uint64_t settings_system(uint64_t c){return 1;}
static int begin_cheat(CPU *c,uint64_t s,unsigned id){return 0;}
static void method(CPU *c,uint64_t p,unsigned off,const char *s,void *a){
 if(off==0x120){const char *v=strstr(s,",'");assert(v);v+=2;size_t n=strcspn(v,"'");memcpy(entry,v,n);entry[n]=0;}
 else {assert(off==0x2a8);assert(!strcmp(s,qa_destination(destination)->path));}
}
static void call_guest(CPU *c,uint64_t p,uint64_t a,unsigned n,void *args){assert(0);}
static atomic_int world_frame;
static void setup(const char *s,const char *d){source=s;destination=d;entry[0]=0;}
''' + block(text, 'static void qa_default_entry(') + block(text, 'static int qa_travel(') + r'''
int main(void){CPU cpu=0;
''' + '\n'.join(checks) + r'''
setup("CargoBay","Exterior");assert(qa_travel(&cpu,1,destination));assert(!strcmp(entry,"From_CargoBayGate1"));
setup("Exterior","CargoBay");assert(qa_travel(&cpu,1,destination));assert(!strcmp(entry,"From_ExteriorGate1"));
busy=1;assert(!qa_travel(&cpu,1,destination));busy=0;base=0;assert(!qa_travel(&cpu,1,destination));
}
''')


def test_world_property_baseline_and_launch_gate(tmp_path):
    settings = (HOST/'prey_port_settings.c').read_text()
    travel = (HOST/'prey_qa_travel.inc').read_text()
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#define PROP_VALUE_MAX 92
typedef int CPU;
static int state_lock,qa_travel_world,base=1,selected,dispatches,mode=1;
static uint64_t qa_travel_next_poll,now;
static char qa_travel_consumed[92],property[92];
static atomic_int world_frame,pending,capabilities=1;
enum{APPLY_SSDO=128,QA_CHEATS=16,QA_TRAVEL=256};
static int (*rdvk_gpu_is_adreno8xx)(void);
static void pthread_mutex_lock(int *p){}
static void pthread_mutex_unlock(int *p){}
static int prey_qa_cheats_waiting(void){return 0;}
static int prey_edition_is_base(void){return base;}
static int prey_ui_mode(void){return mode;}
static uint64_t monotonic_ms(void){return now+=600;}
static int __system_property_get(const char *name,char *out){assert(!strcmp(name,"debug.prey.qa_travel"));strcpy(out,property);return strlen(out);}
static char *mock_getenv(const char *name){assert(!strcmp(name,"PREY_QA_PROFILE_SELECTED"));return selected?"1":"0";}
#define getenv mock_getenv
static int qa_travel(CPU *c,uint64_t console,const char *r){++dispatches;return 1;}
''' + block(settings, 'static int qa_travel_profile(') + block(settings, 'void prey_port_world_frame(') + block(travel, 'static int qa_travel_poll(') + r'''
int main(void){CPU c=0;
 strcpy(property,"CargoBay");prey_port_world_frame();assert(!(pending&QA_TRAVEL));assert(!qa_travel_poll(&c,1));
 selected=1;mode=0;prey_port_world_frame();assert(!qa_travel_world);assert(!qa_travel_poll(&c,1));
 mode=1;capabilities=-1;prey_port_world_frame();assert(!qa_travel_world);
 capabilities=1;prey_port_world_frame();assert(pending&QA_TRAVEL);assert(!qa_travel_poll(&c,1));
 strcpy(property,"Exterior");assert(qa_travel_poll(&c,1));assert(dispatches==1);assert(!qa_travel_poll(&c,1));
 /* portLoad starts another world; title/loading writes become its baseline. */
 qa_travel_world=0;strcpy(property,"LifeSupport");assert(!qa_travel_poll(&c,1));prey_port_world_frame();assert(!qa_travel_poll(&c,1));
 property[0]=0;assert(!qa_travel_poll(&c,1));strcpy(property,"LifeSupport");assert(qa_travel_poll(&c,1));
 base=0;pending=0;prey_port_world_frame();assert(!(pending&QA_TRAVEL));
}
''')
    app = (ROOT/'android/app/app.c').read_text()
    java = (ROOT/'android/app/GameActivity.java').read_text()
    assert 'setPortEnv("PREY_QA_PROFILE_SELECTED", "profile-qa".equals(selectedProfile) ? "1" : "0")' in java
    assert 'int qa_profile = selected_qa && !strcmp(selected_qa, "1")' in app
    assert 'travel_pending = qa_travel_world = 0;' in block(settings, 'int prey_port_movie_report(')


def test_queue_transition_barrier_and_busy_continuation(tmp_path):
    settings = (HOST/'prey_port_settings.c').read_text()
    compile_run(tmp_path, r'''
#include <assert.h>
#include <stdio.h>
#include <stdatomic.h>
typedef int JNIEnv,jclass,jint,jboolean,CPU;
#define JNIEXPORT
#define JNICALL
static int state_lock,cheats_enabled=1,travel_pending;
static unsigned fifo[16],head,count;
static atomic_int cheat_choices=(1<<26)-1,capabilities=1,pending;
enum {TRAVEL_FIRST=10,CHEAT_COUNT=26,RUN_CHEATS=4};
static void pthread_mutex_lock(int *p){}
static void pthread_mutex_unlock(int *p){}
static int local_player(CPU *c){return 1;}
static int calls,ids[16],succeed;
static int update_player_cheat(CPU *c,int con,unsigned id,int restore){ids[calls++]=id;return id<TRAVEL_FIRST||succeed;}
''' + block(settings, 'JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeQueueCheat(') + r'''
static void pump(void){CPU state=0,*cpu=&state;int console=1,work=atomic_exchange(&pending,0);
''' + block(settings, 'while (work & RUN_CHEATS) {') + r'''
done:;}
#define enqueue(id) Java_com_prey_staticrecomp_GameActivity_nativeQueueCheat(0,0,id)
int main(void){
 assert(enqueue(1));assert(enqueue(10));assert(!enqueue(2));pump();assert(calls==2&&ids[0]==1&&ids[1]==10&&!travel_pending);
 assert(enqueue(2));pump();assert(calls==3&&ids[2]==2);
 /* Also exercise a pre-existing queue behind a rejected transition. */
 head=0;count=2;fifo[0]=10;fifo[1]=3;travel_pending=1;pending=RUN_CHEATS;pump();assert(count==0&&calls==5&&ids[4]==3);
 succeed=1;assert(enqueue(11));pump();assert(travel_pending&&!enqueue(4));
}
''')


def test_qa_helper_checks_selected_profile(monkeypatch):
    sys.path.insert(0,str(ROOT/'tools'))
    import qa_play as q
    monkeypatch.setattr(q,'shell',lambda *a,**k:b'1')
    monkeypatch.setattr(q,'pid',lambda:'123')
    monkeypatch.setattr(q,'native_log',lambda:'PREY_EDITION id=base ')
    import pytest
    with pytest.raises(RuntimeError,match='selected at launch'):q.travel('Exterior')
    monkeypatch.setattr(q,'native_log',lambda:'PREY_EDITION id=base \nPREY_PROFILE selected=profile-qa\n')
    monkeypatch.setattr(q.time,'sleep',lambda n:None)
    monkeypatch.setattr(q,'log_tail',lambda n:'PREY_PT scene=world ')
    monkeypatch.setattr(q,'touch_shown',lambda pid:True)
    assert q.travel('Exterior')['phase']=='requested'


def test_host_setter_invalidates_temporary_restore(tmp_path):
    threads=(HOST/'win64_threads.c').read_text()
    setter=block(threads,'if(!strcmp(name,"SetThreadAffinityMask")||!strcmp(name,"SetThreadPriority")) {')
    compile_run(tmp_path,r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
typedef int pid_t,id_t;
typedef struct {uint64_t rcx,rdx,rax;} CPU;
typedef struct {int tid,finishing;uint64_t priority_changes;} thread_state;
static thread_state state={123},*current=&state;
static int threads_mutex,locked,nice_value,deny;
#define PRIO_PROCESS 0
static void pthread_mutex_lock(int *p){assert(!locked);locked=1;}
static void pthread_mutex_unlock(int *p){assert(locked);locked=0;}
static int setpriority(int kind,id_t tid,int value){assert(locked&&tid==123);if(deny){errno=EACCES;return -1;}nice_value=value;return 0;}
static int getpriority(int kind,id_t tid){assert(locked);errno=0;return nice_value;}
static thread_state *acquire_thread(uint64_t h,int rights,void **token){return &state;}
static void win64_kernel_thread_release(void *token){}
static uint64_t failure(int error,uint64_t value){return value;}
static int apply_thread_affinity(CPU *c,thread_state *s,pid_t t,uint64_t *old){assert(0);return 0;}
''' + (HOST/'win64_priority.inc').read_text() + r'''
static int call(CPU *c,const char *name){
''' + setter + r'''
 return 0;
}
int main(void){int saved;uint64_t version;CPU c={.rdx=2};
 assert(win64_priority_temporary(5,&saved,&version)&&nice_value==5&&saved==0);
 assert(call(&c,"SetThreadPriority")&&c.rax==1&&nice_value==-4&&state.priority_changes==1);
 assert(!win64_priority_restore(saved,version)&&nice_value==-4);
 assert(win64_priority_temporary(5,&saved,&version));deny=1;
 call(&c,"SetThreadPriority");assert(c.rax==0&&state.priority_changes==1);
 assert(win64_priority_restore(saved,version));deny=0;
 assert(!win64_priority_restore(saved,version)&&nice_value==-4);
}
''')


def test_staged_java_cheats_put_one_transition_last(tmp_path):
    sys.path.insert(0,str(ROOT/'tools'))
    import build_android as build
    java=(ROOT/'android/app/GameActivity.java').read_text()
    start=java.index('if (id >= 10) selected.removeIf(')
    end=java.index('selected.add(at, id);',start)+len('selected.add(at, id);')
    code='''import java.util.ArrayList;
class Stage {
 static void stage(ArrayList<Integer> selected,int id){
'''+java[start:end]+'''
 }
 public static void main(String[] args){
  ArrayList<Integer> values=new ArrayList<>();
  stage(values,10);stage(values,2);stage(values,11);stage(values,3);
  if(!values.toString().equals("[2, 3, 11]"))throw new AssertionError(values);
 }
}
'''
    source=tmp_path/'Stage.java';source.write_text(code)
    java_tool=build.find_java()
    r=subprocess.run([str(java_tool.parent/'javac.exe'),'--release','8',str(source)],capture_output=True,text=True)
    assert r.returncode==0,r.stderr
    r=subprocess.run([str(java_tool),'-cp',str(tmp_path),'Stage'],capture_output=True,text=True)
    assert r.returncode==0,r.stderr


def test_fx5_native_compile_both_editions(tmp_path):
    sys.path.insert(0,str(ROOT/'tools'))
    import build_android as build
    tree=ast.parse((ROOT/'tools/build_android.py').read_text())
    flags=next(ast.literal_eval(n.value) for n in ast.walk(tree) if isinstance(n,ast.Assign)
               and any(isinstance(t,ast.Name) and t.id=='base_c' for t in n.targets))
    common=['-I'+str(ROOT/p) for p in ('android/host','android/app','android/steam','native/runtime64')]
    common+=['-I'+str(build.launcher_root()/p) for p in ('native','native/replacements')]
    glue=build.clang_bin().parents[4]/'sources/android/native_app_glue'
    for edition,gen in (('base','preydll'),('whiplash','whiplash')):
        for source in ('android/host/prey_port_settings.c','android/host/prey_native.c',
                       'android/host/win64_threads.c','android/app/app.c','android/editions/base_native.c'):
            command=[str(build.clang_bin()/'clang.exe'),*flags,*common,'-I'+str(glue),
                     '-I'+str(ROOT/'generated'/gen),'-c',str(ROOT/source),
                     '-o',str(tmp_path/(edition+'-'+Path(source).stem+'.o'))]
            r=subprocess.run(command,capture_output=True,text=True)
            assert r.returncode==0,r.stderr
