"""The camera touch button is hidden by default in both editions; the More pie takes the picture instead.

The production load / save / reset and pie code of TouchControls runs against stubs of the Android view.
"""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
JAVA = r'''
package com.prey.staticrecomp;
import java.util.*;
class PortPreferences {
 final Map<String,Object> map=new TreeMap<>();
 boolean getBoolean(String k,boolean d){return map.containsKey(k)?(Boolean)map.get(k):d;}
 float getFloat(String k,float d){return map.containsKey(k)?(Float)map.get(k):d;}
 Editor edit(){return new Editor();}
 class Editor {
  Editor putBoolean(String k,boolean v){map.put(k,v);return this;}
  Editor putFloat(String k,float v){map.put(k,v);return this;}
  Editor remove(String k){map.remove(k);return this;}
  void apply(){}
 }
}
class TouchIcons {static final int @ICONS@;}
class HapticFeedbackConstants {static final int VIRTUAL_KEY=1,CLOCK_TICK=2;}
class Log {static void i(String a,String b){}}
class GameActivity {static void nativePulseBinding(int a,int b,int c){ScreenshotCapture.view.other++;}}
class ScreenshotCapture {
 static int requests;static CameraPie view;
 static void request(){if(view.pieOpen)throw new AssertionError("the pie is still open");requests++;}
 static String label(){return "Screenshot";}
}
public class CameraPie {
 @IDS@
 private static final int PIE_ACTIONS = 0, PIE_SLOTS = 1;
 static final int HINT_MORE=2,HINT_WEAPON=8;
 static final PortPreferences file=new PortPreferences();
 static final int CAMERA=TouchLayout.SCREENSHOT;
 interface Host {PortPreferences layout();void portSettings();void editLayout();void menu();}
 final Host host=new Host(){public PortPreferences layout(){return file;}public void portSettings(){other++;}public void editLayout(){other++;}public void menu(){other++;}};
 boolean layoutDirty,showAll,pieOpen,pieDragged,pieSticky;String pieHint;
 int pieId=-1,pieKind,pieSelected=-1,pieSource=-1,hintsSeen=-1,swallowed,other,scopeBinding,buttons;int[] pieItems=new int[0];
 float pieX,pieY,pieR,pieStartX,pieStartY,dp=2.5f,layoutScale=1,w=2400,h=1080;
 static class Safe {float left,top,right,bottom;} final Safe safe=new Safe();
 final boolean[] hidden=new boolean[TouchLayout.COUNT];
 final float[] customX=new float[TouchLayout.COUNT],customY=new float[TouchLayout.COUNT],customSize=new float[TouchLayout.COUNT];
 float getWidth(){return w;}float getHeight(){return h;}float width(){return w;}float height(){return h;}
 void configureInput(){}void invalidate(){}void release(){}void haptic(int a){}void updateGyro(){}void markHint(int a){}
 void pulseAction(int item,Runnable then){other++;}boolean actionAvailable(int action){return true;}
 String text(String en,String ru){return en;}
 static float clamp(float v,float a,float b){return Math.max(a,Math.min(b,v));}
 static float floatPref(PortPreferences p,String k,float d){return p.getFloat(k,d);}
 CameraPie(){load(host.layout());ScreenshotCapture.view=this;}
 void load(PortPreferences l){
@LOAD@
 }
@METHODS@
 static void want(String what,boolean hidden){if(new CameraPie().hidden[CAMERA]!=hidden)throw new AssertionError(what+": hidden="+!hidden+" "+file.map);}
 static void check(boolean ok,String what){if(!ok)throw new AssertionError(what);}
 public static void main(String[] args){
  want("no saved layout",true);
  new CameraPie().saveLayout();check(file.map.isEmpty(),"defaults were written "+file.map);
  file.map.put("touchXscreenshot",.4f);file.map.put("touchYscreenshot",.4f);want("moved in an older version, which saved no flag",false);
  CameraPie old=new CameraPie();old.saveLayout();want("older layout saved again",false);
  old.hidden[CAMERA]=true;old.saveLayout();want("older layout, hidden now",true);
  file.map.put("touchHiddenscreenshot",true);want("hidden in an older version",true);
  CameraPie v=new CameraPie();v.hidden[CAMERA]=false;v.saveLayout();
  check(Boolean.FALSE.equals(file.map.get("touchHiddenscreenshot")),"the choice was not written "+file.map);want("shown in the editor",false);
  v=new CameraPie();v.saveLayout();want("saved again",false);
  v.resetEditedLayout();v.saveLayout();want("reset",true);check(file.map.isEmpty(),"reset left "+file.map);
  // A new player who moves the hidden button in the editor has the same position key as a player of an older version.
  v=new CameraPie();v.customX[CAMERA]=.4f;v.customY[CAMERA]=.4f;v.saveLayout();want("new player, moved while hidden",true);
  new CameraPie().saveLayout();want("new player, saved again",true);
  v=new CameraPie();v.hidden[CAMERA]=false;v.saveLayout();want("new player, moved and shown",false);
  file.map.clear();v=new CameraPie();v.customX[TouchLayout.FIRE]=.8f;v.customY[TouchLayout.FIRE]=.5f;v.saveLayout();file.map.remove("touchHiddenscreenshot");
  want("only another button was moved",true);check(!file.map.containsKey("touchHiddenfire"),"flag of Fire "+file.map);
  file.map.clear();file.map.put("touchSizescreenshot",60f);want("older layout, camera only resized",true);
  file.map.clear();

  v=new CameraPie();v.openPie(1,1200,540,PIE_ACTIONS,0);int n=v.pieItems.length,at=-1;
  for(int i=0;i<n;i++)if(v.pieItems[i]==SCREENSHOT)at=i;
  check(at>=0,"no camera in the pie "+Arrays.toString(v.pieItems));check(n==9,"items "+n);check(n<=20,"accessibility ids");
  for(int item:v.pieItems)check(pieIcon(item)!=0&&!v.pieLabel(item,true).isEmpty()&&!v.pieLabel(item,false).isEmpty(),"icon or name of "+item);
  check(pieIcon(SCREENSHOT)==TouchIcons.CAMERA&&v.pieLabel(SCREENSHOT,true).equals("Screenshot"),"camera icon or name");
  int big=v.pieItems.length;float room=v.pieCaptionWidth(big);v.pieR=128*v.dp;check(room>=v.pieCaptionWidth(8)-.01f,"captions got less room than eight items had");
  v.closePie();
  // Hold and slide: exactly one picture, after the pie has closed. Every other sector takes none.
  for(int i=0;i<n;i++){
   int before=ScreenshotCapture.requests;double a=TouchLayout.sectorAngle(i,n);
   v.openPie(1,1200,540,PIE_ACTIONS,0);v.pieUp(1200+(float)Math.sin(a)*200,540-(float)Math.cos(a)*200);
   check(!v.pieOpen,"pie stayed open "+i);check(ScreenshotCapture.requests-before==(i==at?1:0),"slide "+i);
  }
  // Tap to keep it open, then tap the item; a tap in the middle only closes.
  int before=ScreenshotCapture.requests,was=v.other;double a=TouchLayout.sectorAngle(at,n);
  v.openPie(1,1200,540,PIE_ACTIONS,0);v.pieUp(1200,540);check(v.pieOpen,"a tap keeps it open");
  float x=v.pieX+(float)Math.sin(a)*v.pieRing(),y=v.pieY-(float)Math.cos(a)*v.pieRing();
  v.pieDown(2,x,y);v.pieUp(x,y);check(ScreenshotCapture.requests==before+1&&!v.pieOpen&&v.other==was,"tap on the camera");
  v.openPie(1,1200,540,PIE_ACTIONS,0);v.pieUp(1200,540);v.pieDown(2,v.pieX,v.pieY);v.pieUp(v.pieX,v.pieY);
  check(ScreenshotCapture.requests==before+1&&!v.pieOpen,"a tap in the middle");
  // More stands at the top edge, which pushes the pie down: a slide onto the drawn item takes that item.
  float sx=2300,sy=30*v.dp;
  for(int i=0;i<n;i++)for(float far:new float[]{1,2}){
   v.openPie(1,sx,sy,PIE_ACTIONS,0);check(v.pieY-sy>24*v.dp,"the pie was not pushed");a=TouchLayout.sectorAngle(i,n);
   x=v.pieX+(float)Math.sin(a)*v.pieRing()*far;y=v.pieY-(float)Math.cos(a)*v.pieRing()*far;
   if(Math.hypot(x-sx,y-sy)<24*v.dp){v.closePie();continue;} // the finger already rests on it: a tap
   v.pieMove((sx+x)/2,(sy+y)/2);v.pieMove(x,y);check(v.pieSelected==i,"pushed pie: item "+i+" gave "+v.pieSelected);
   before=ScreenshotCapture.requests;v.pieUp(x,y);check(ScreenshotCapture.requests-before==(i==at?1:0)&&!v.pieOpen,"pushed pie: release "+i);
  }
  before=ScreenshotCapture.requests;was=v.other;v.openPie(1,sx,sy,PIE_ACTIONS,0);v.pieUp(v.pieX,v.pieY);
  check(!v.pieOpen&&v.other==was&&ScreenshotCapture.requests==before,"pushed pie: release in the middle");
  // A tap on More that slips (the Flashlight item lies under it) and a way back to More choose nothing.
  for(float slip:new float[]{-16,-20,16,20}){v.openPie(1,sx,sy,PIE_ACTIONS,0);v.pieUp(sx+slip*v.dp,sy);
   check(!v.pieOpen&&v.other==was&&ScreenshotCapture.requests==before,"a slipped tap "+slip);}
  v.openPie(1,sx,sy,PIE_ACTIONS,0);v.pieMove(v.pieX-v.pieRing(),v.pieY);check(v.pieSelected>=0,"on the way");v.pieUp(sx,sy);
  check(!v.pieOpen&&v.other==was&&ScreenshotCapture.requests==before,"back to More");
  // Away from the edges a short stroke in the item's direction stays enough.
  for(int i=0;i<n;i++){a=TouchLayout.sectorAngle(i,n);v.openPie(1,1200,540,PIE_ACTIONS,0);
   v.pieMove(1200+(float)Math.sin(a)*30*v.dp,540-(float)Math.cos(a)*30*v.dp);check(v.pieSelected==i,"short stroke "+i);v.closePie();}
  // The quick slots keep their size and have no camera.
  v.openPie(1,1200,540,PIE_SLOTS,0);for(int item:v.pieItems)check(item!=SCREENSHOT,"camera in the slots");
  check(v.pieR==128*v.dp,"slots pie size");
  System.out.println("CAMERA_PIE_OK");
 }
}
'''


def block(text, start):
    begin = text.index(start)
    depth = 0
    for at in range(text.index('{', begin), len(text)):
        depth += {'{': 1, '}': -1}.get(text[at], 0)
        if not depth:
            return text[begin:at + 1]
    raise AssertionError(start)


def run(tmp_path, layout=lambda text: text, controls=lambda text: text):
    javac = shutil.which('javac')
    if not javac:
        pytest.skip('javac unavailable: the touch code of the app needs a JDK')
    read = lambda name: (ROOT / 'android/app' / name).read_text(encoding='utf-8')
    source = controls(read('TouchControls.java'))
    ids = re.search(r'private static final int MORE = -1.*?;', source).group(0)
    icons = sorted(set(re.findall(r'TouchIcons\.([A-Z]+)\b', block(source, 'private static int pieIcon('))))
    load = source.index('for (int i = 0; i < TouchLayout.COUNT; ++i) {', source.index('void reloadSettings()'))
    methods = '\n'.join(block(source, name) for name in (
        'void saveLayout(', 'void resetEditedLayout(', 'private int[] pieItems(', 'private static int pieIcon(',
        'private String pieLabel(', 'private void openPie(', 'private float pieRing(', 'private float pieRadius(',
        'private float pieCaptionWidth(', 'private void closePie(', 'private boolean pieDown(', 'private void pieMove(',
        'private void pieUp(', 'private void pieSelect('))
    java = JAVA
    for key, value in (('@ICONS@', ','.join(f'{name}={i + 1}' for i, name in enumerate(icons))), ('@IDS@', ids),
                       ('@LOAD@', block(source[load:], 'for (')), ('@METHODS@', methods)):
        java = java.replace(key, value)
    files = {'TouchLayout.java': layout(read('TouchLayout.java')), 'TouchInput.java': read('TouchInput.java'), 'CameraPie.java': java}
    for name, text in files.items():
        (tmp_path / name).write_text(text, encoding='utf-8')
    built = subprocess.run([javac, '--release', '8', '-encoding', 'UTF-8', '-d', str(tmp_path)] + [str(tmp_path / name) for name in files],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    java = str(Path(javac).with_name('java.exe' if Path(javac).suffix == '.exe' else 'java'))
    return subprocess.run([java, '-cp', str(tmp_path), 'com.prey.staticrecomp.CameraPie'], capture_output=True, text=True)


def swap(old, new):
    def change(text):
        assert text.count(old) == 1, old
        return text.replace(old, new)
    return change


def test_camera_is_hidden_and_in_the_pie(tmp_path):
    result = run(tmp_path)
    assert result.returncode == 0 and 'CAMERA_PIE_OK' in result.stdout, result.stderr


@pytest.mark.parametrize('part, old, new, message', [
    ('layout', 'false, false, false, false, false, false, true};', 'false, false, false, false, false, false, false};', 'no saved layout'),
    ('controls', 'TouchLayout.HIDDEN[i] && !kept', 'TouchLayout.HIDDEN[i]', 'moved in an older version'),
    ('controls', 'TouchLayout.HIDDEN[i] && !flag', 'TouchLayout.HIDDEN[i]', 'older layout, hidden now'),
    ('controls', 'SETTINGS, EDITOR, SCREENSHOT};', 'SETTINGS, EDITOR};', 'no camera in the pie'),
    ('controls', 'if (item == SCREENSHOT) { ScreenshotCapture.request(); return; }', '', 'slide 8'),
    ('controls', 'pushed ? TouchLayout', 'false ? TouchLayout', 'pushed pie: item'),
    ('controls', 'y - pieStartY) < 24 * dp ? -1', 'y - pieStartY) < 12 * dp ? -1', 'a slipped tap'),
    ('controls', 'pieKind == PIE_ACTIONS && count > 8 ? 140 : ', '', 'captions'),
])
def test_notices_each_missing_part(tmp_path, part, old, new, message):
    result = run(tmp_path, **{part: swap(old, new)})
    assert result.returncode != 0 and message in result.stderr, result.stdout + result.stderr
