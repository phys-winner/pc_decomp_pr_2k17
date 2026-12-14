"""Replay shared HUD QTE lifecycle, scoped bindings, leases and frame-aware pulses."""
import os
from pathlib import Path
import re
import shutil
import subprocess

import pytest
from tools.gfx_rules import QTE_HUD, RULES

ROOT = Path(__file__).resolve().parents[1]


def test_qte_movie_lifecycle_and_repair_binding():
    script = r'''
const assert = require('node:assert/strict');
let now=1000, touch=1, repair=71, pad=100;
const getTimer=()=>now, reports=[];
const fscommand=(cmd,args)=>reports.push([cmd,args]);
const Key={getAscii:(a,b,id)=>id===20590?touch:id===20593?repair:pad};
const mash={_visible:true,_alpha:100};
const safe={_visible:true,_alpha:100,quadrant_C:{mash_mc:mash}};
const util={isPaused:false}; let pdaIsOpen=false;
const action={mashIsOpen:true};
let portQtePlatform='key',portQteAction='jump',portQteToken='Space',portQteAt=-1000,portQteShown;
'''
    replay = r'''
portQteTick(); assert.deepEqual(reports.at(-1),['portQte','1|jump|Space|-1']);
assert.equal(mash._alpha,0); // touch uses the large Android target
now+=199; portQteTick(); assert.equal(reports.length,1);
now++; touch=0; portQteTick(); assert.equal(reports.length,2); assert.equal(mash._alpha,100);
util.isPaused=true; portQteTick(); assert.equal(reports.at(-1)[1],'0');
util.isPaused=false; now+=200; portQteTick(); assert.equal(reports.at(-1)[1],'1|jump|Space|-1');
pdaIsOpen=true; portQteTick(); assert.equal(reports.at(-1)[1],'0');
pdaIsOpen=false; safe._visible=false; now+=200; portQteTick(); assert.equal(reports.at(-1)[1],'0');
safe._visible=true; action.mashIsOpen=false; now+=200; portQteTick(); assert.equal(reports.at(-1)[1],'0');
action.mashIsOpen=true; portQtePlatform=undefined; now+=200; portQteTick(); assert.equal(reports.at(-1)[1],'0');
assert.equal(portSpecialPrompt('g'),true); assert.equal(portSpecialPrompt('xi_y'),true);
repair=72; assert.equal(portSpecialPrompt('g'),false); assert.equal(portSpecialPrompt('h'),true);
pad=99; assert.equal(portSpecialPrompt('xi_y'),false); assert.equal(portSpecialPrompt('pad_square'),true);
repair=1026; assert.equal(portSpecialPrompt('mouse 2'),true);
repair=391; assert.equal(portSpecialPrompt('f5'),true);
'''
    subprocess.run(['node', '-'], input=script+QTE_HUD+replay, text=True, encoding='utf8', check=True, capture_output=True)


@pytest.mark.parametrize('edition', ['base', 'whiplash'])
def test_qte_rules_apply_to_both_retail_huds(edition, monkeypatch):
    export = ROOT / ('build/gfx/as/ffdec-26.5.0' if edition == 'base' else 'build/whiplash-features/gfx-build/as')
    if not export.exists(): pytest.skip('private retail exports unavailable')
    selected = RULES
    if edition == 'whiplash':
        monkeypatch.syspath_prepend(str(ROOT/'tools'))
        from tools.whiplash_gfx_rules import rules
        selected, _ = rules(export)
    texts = {}
    for path, old, new in selected['danielle_hud.gfx']:
        if path not in texts: texts[path] = (export/'danielle_hud/scripts'/path).read_text(encoding='utf8')
        assert texts[path].count(old) == 1, (edition,path,old)
        texts[path] = texts[path].replace(old,new)
    assert QTE_HUD in texts['frame_1/DoAction.as']
    assert 'if(portSpecialPrompt(key))' in texts['frame_1/DoAction.as']
    interact = texts['__Packages/code/HUD/Interact.as']
    assert 'eval("_root").portQteToken = KeyString' in interact
    assert 'eval("_root").portQteAction = "attack1"' in interact
    assert 'fscommand("portQte","0")' in interact


def test_qte_pulses_are_distinct_frame_aware_and_cancelled(tmp_path):
    javac = shutil.which('javac') or r'C:\Portable\jdk-24.0.1\bin\javac.exe'
    if not Path(javac).exists(): pytest.skip('JDK unavailable')
    java = str(Path(javac).with_name('java.exe' if os.name == 'nt' else 'java'))
    source = tmp_path/'QtePulseTest.java'
    source.write_text('''package com.prey.staticrecomp;
import java.util.ArrayList;
public class QtePulseTest {
 public static void main(String[] args) {
  ArrayList<Boolean> edges=new ArrayList<>(); QtePulse p=new QtePulse(edges::add);
  p.start(0,0); p.lift(); p.tick(54,4); p.tick(55,1);
  if(edges.size()!=1) throw new AssertionError("minimum time AND frames");
  p.tick(55,2); p.tick(110,4); if(!edges.toString().equals("[true, false]")) throw new AssertionError(edges);
  edges.clear(); p.start(200,10);
  for(int i=1;i<=20;i++) p.tick(200+55*i,10+2*i);
  if(edges.size()!=21) throw new AssertionError("9Hz hold: "+edges);
  p.cancel(); p.tick(5000,200);
  if(edges.size()!=22 || edges.get(21)) throw new AssertionError("cancel releases and stops");
  p.start(6000,300); p.cancel(); p.cancel();
  if(edges.size()!=24 || p.down()) throw new AssertionError("idempotent cancel");
  edges.clear(); p.start(7000,400); p.lift(); p.start(7010,400); p.lift();
  p.tick(7055,402); p.tick(7110,404); p.tick(7165,406); p.tick(7220,408);
  if(!edges.toString().equals("[true, false, true, false]")) throw new AssertionError("queued tap: "+edges);
  edges.clear(); p.start(7300,410); p.lift(); p.start(7310,410);
  p.tick(7355,412); p.tick(7410,414); p.tick(7465,416); p.tick(7520,418);
  if(edges.size()!=5 || !p.down()) throw new AssertionError("recontact hold: "+edges);
  p.cancel();
 }
}''',encoding='utf8')
    subprocess.run([javac,'--release','8','-d',str(tmp_path),str(ROOT/'android/app/QtePulse.java'),str(source)],check=True,capture_output=True)
    subprocess.run([java,'-cp',str(tmp_path),'com.prey.staticrecomp.QtePulseTest'],check=True,capture_output=True)


def test_qte_native_lease_and_scoped_profile(tmp_path):
    ndk = Path(os.environ.get('LOCALAPPDATA',''))/'Android/Sdk/ndk/27.2.12479018'
    keycodes = ndk/'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include/android/keycodes.h'
    if not keycodes.exists(): pytest.skip('Android keycode definitions unavailable')
    app = (ROOT/'android/app/app.c').read_text(encoding='utf8')
    bindings = app[app.index('static int binding_name_keycode'):app.index('JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_QteTouch_nativeState')]
    constants = dict(re.findall(r'(AKEYCODE_\w+)\s*=\s*(\d+)',keycodes.read_text()))
    defines = '\n'.join('#define '+n+' '+constants[n] for n in set(re.findall(r'AKEYCODE_\w+',bindings)))
    runner = ['wsl','--cd',str(ROOT),'--exec'] if os.name=='nt' else []
    work = subprocess.check_output([*runner,'wslpath','-u',str(tmp_path)],text=True).strip() if runner else str(tmp_path)
    profile = tmp_path/'Saved Games/Arkane Studios/Prey/Profiles/default'
    profile.mkdir(parents=True)
    (profile/'actionmaps.xml').write_text('''<profile><actionmap name="player"><action name="jump"><rebind device="keyboard" input="j"/></action><action name="specialUse"><rebind device="mouse" input="mouse2"/><rebind device="xboxpad" input="xi_x"/></action></actionmap>
<actionmap version="1" name="button_mash"><action name="jump"><rebind input="space" device="keyboard"/></action>
<action name="prone"><rebind device="keyboard" input="rshift"/><rebind device="xboxpad" input="xi_thumbr"/></action></actionmap>
<actionmap name="other"><action name="prone"><rebind device="keyboard" input="c"/></action></actionmap></profile>''')
    preamble = '#include <assert.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <ctype.h>\n#include <pthread.h>\n#include "prey_qte.h"\n'
    preamble += defines+'\nstatic pthread_mutex_t controls_mu=PTHREAD_MUTEX_INITIALIZER;\nstruct context {const char *profile;};\nstatic struct context ctx; static struct context *controls_context=&ctx;\n'
    main = r'''int main(int argc,char **argv) {
ctx.profile=argv[1]; assert(qte_binding(1,0)==AKEYCODE_SPACE); assert(qte_binding(2,0)==AKEYCODE_SHIFT_RIGHT);
assert(prey_qte_prompt_action("key","Space")==1); assert(prey_qte_prompt_action("key","Right Shift")==2);
assert(prey_qte_prompt_action("xbox","xi_thumbr")==2); assert(prey_qte_prompt_action("key","J")==0);
assert(prey_qte_prompt_action("xbox","")==3); assert(prey_qte_prompt_action("mouse","")==3);
assert(prey_qte_prompt_action("key","Mouse 1")==3); assert(qte_binding(3,0)==-1);
assert(prey_qte_prompt_action("attack1","Space")==3); assert(prey_qte_prompt_action("prone","Space")==2);
assert(prey_qte_binding_value(20593)==1026); assert(prey_qte_binding_value(20594)==AKEYCODE_BUTTON_X);
PreyQte q={0}; prey_qte_report(&q,100,1,-1); assert(prey_qte_active(&q,799,0));
assert(!prey_qte_active(&q,800,0)); assert(!prey_qte_active(&q,101,1));
prey_qte_report(&q,200,2,500); assert(q.progress==500); prey_qte_report(&q,201,0,500); assert(!prey_qte_active(&q,202,0));
prey_qte_report(&q,300,9,2000); assert(q.action==0 && q.progress==-1);
FILE *f=fopen(argv[2],"wb"); assert(f);
fputs("<profile><actionmap name=\"button_mash\"><action name=\"attack1\"><rebind device=\"keyboard\" input=\"\"/></action></actionmap></profile>",f);
fclose(f); assert(qte_binding(3,0)==0); assert(prey_qte_prompt_action("attack1","Mouse1")==0);
return 0;
}'''
    source=tmp_path/'qte_native.c'; source.write_text(preamble+bindings+main,encoding='utf8')
    subprocess.run([*runner,'cc','-std=c11','-pthread','-Iandroid/host',work+'/qte_native.c','-o',work+'/qte_native'],check=True,capture_output=True)
    subprocess.run([*runner,work+'/qte_native',work,work+'/Saved Games/Arkane Studios/Prey/Profiles/default/actionmaps.xml'],check=True,capture_output=True)
