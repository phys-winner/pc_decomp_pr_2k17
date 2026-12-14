"""Text rules applied to JPEXS-decompiled ActionScript 2 of Prey's retail menus (tools/gfx_mods.py).

Each rule: (movie file, script path relative to the export's scripts/ folder, old text, new text).
`old` must occur exactly once. The decompiled retail scripts are never stored in the repository;
gfx_mods.py exports them from the device dumps and applies these rules.

Touch adaptations:
- TILT: query the host for the source of the delivered pointer before rotating the camera.
- PROMPT_TAP: every footer prompt ("Esc Back", "Del Delete", ...) sends fscommand("portKey", <the
  key text it shows>) when tapped or clicked; prey_fscommand (prey_input_bridge.c) presses that key.
- SAVE_TAP: a single click/tap on a save row selects it (the retail double click).
- Port settings use the Android display options rows.
"""

TILT_OLD = 'camera.rotateOffset((_root._xmouse - 960) / 960,(_root._ymouse - 540) / 540);'
TILT_NEW = '''var portTouch = Key.getAscii(0,0,20562) != 0;
   if(mouseListener.portTouch !== portTouch)
   {
      mouseListener.portTouch = portTouch;
      fscommand("portTouchLog","TILT touch=" + Number(portTouch));
   }
   if(portTouch)
   {
      portApplyTilt(true);
   }
   else
   {
      camera.rotateOffset((_root._xmouse - 960) / 960,(_root._ymouse - 540) / 540);
   }'''

PROMPT_OLD = '''   function formatPromptLine(MC, isVis, Icon, IsHold, HoldValue, Text, isEnabled)
   {'''
PROMPT_NEW = '''
   static function portRegister(MC)
   {
      if(_root.portClips == undefined)
      {
         _root.portClips = new Array();
         var _portListener = new Object();
         _portListener.onMouseDown = function(button)
         {
            if(button == undefined || button == 1)
            {
               code.HUD.Common.PromptFormat.portHoldStart();
            }
         };
         _portListener.onMouseUp = function(button)
         {
            if(button == undefined || button == 1)
            {
               if(code.HUD.Common.PromptFormat.portHoldStop()) { return; }
               code.HUD.Common.PromptFormat.portClick();
            }
         };
         _root.portPromptListener = _portListener;
         Mouse.addListener(_portListener);
      }
      _root.portClips.push(MC);
   }
   static function portShown(MC)
   {
      var _m = MC;
      while(_m != undefined && _m != null)
      {
         if(!_m._visible || _m._alpha <= 0)
         {
            return false;
         }
         if(_m == _root)
         {
            return true;
         }
         _m = _m._parent;
      }
      return false;
   }
   static function portTarget()
   {
      var _list = _root.portClips;
      var _i = _list.length - 1;
      // A 6.7 inch 2400x1080 panel has 15.47 physical pixels per mm.
      // All footer movies have a 1920x1080 design stage, fitted inside that window.
      var _size = 139.2 / Math.min(2400 / 1920,1080 / 1080);
      var _best;
      var _distance = 1e20;

      var _c;
      while(_i >= 0)
      {
         _c = _list[_i];
         if(_c._parent == undefined || _c._parent == null)
         {
            _list.splice(_i,1);
         }
         else if(_c.portKey != undefined && _c.portKey != "" && code.HUD.Common.PromptFormat.portShown(_c))
         {
            var _b = _c.getBounds(_root);
            var _x = _root._xmouse;
            var _y = _root._ymouse;
            // Root-space getBounds does not project a 3D PDA footer. Its
            // layout advances by text_txt._x + text_txt._width for each prompt.
            if(_c._parent == _root.master_mc.footer_mc.prompts_mc || _c.portLocal == true)
            {
               _x = _c._xmouse;
               _y = _c._ymouse;
               _b = {xMin:0,xMax:_c.text_txt._x + _c.text_txt._width,
                     yMin:_c.text_txt._y,yMax:_c.text_txt._y + _c.text_txt._height};
            }
            var _dx = Math.max(0,Math.max(_b.xMin - _x,_x - _b.xMax));
            var _dy = Math.max(0,Math.max(_b.yMin - _y,_y - _b.yMax));
            var _px = Math.max(6,(_size - (_b.xMax - _b.xMin)) / 2);
            var _py = Math.max(6,(_size - (_b.yMax - _b.yMin)) / 2);
            var _d = _dx * _dx + _dy * _dy;
            // Reject empty or implausibly large layout bounds before padding.
            var _w = _b.xMax - _b.xMin;
            var _h = _b.yMax - _b.yMin;
            if(_w > 0 && _w <= 640 && _h > 0 && _h <= 120 &&
               _dx <= _px && _dy <= _py && _d < _distance)
            {
               _best = _c;
               _distance = _d;
            }
         }
         _i = _i - 1;
      }
      return _best;
   }
   // Held Increase/Decrease prompt (inventory split amount): a tap is one step on release;
   // holding repeats after 0.3 s at 8/s, 40/s after 1.3 s, 200/s after 2.6 s (<= 10 per tick).
   static function portRepeatable(MC)
   {
      var _l = String(MC.portLabel);
      return _l.indexOf("величить") >= 0 || _l.indexOf("меньшить") >= 0 ||
             _l.indexOf("ncrease") >= 0 || _l.indexOf("ecrease") >= 0;
   }
   static function portHoldStart()
   {
      code.HUD.Common.PromptFormat.portHoldStop();
      var _best = code.HUD.Common.PromptFormat.portTarget();
      if(_best == undefined) { return; }
      var _drop = code.HUD.Common.PromptFormat.portDrop(_best);
      if(!_drop && !code.HUD.Common.PromptFormat.portRepeatable(_best)) { return; }
      _root.portHoldDrop = _drop;
      _root.portHoldBlocked = _drop && getTimer() < _root.portDropUntil;
      _root.portHoldClip = _best;
      _root.portHoldKey = _best.portKey;
      _root.portHoldAt = getTimer();
      _root.portHoldSent = 0;
      _root.portHoldTimer = setInterval(code.HUD.Common.PromptFormat.portHoldTick,50);
   }
   static function portHoldTick()
   {
      var _c = _root.portHoldClip;
      if(_c == undefined || _c.portKey != _root.portHoldKey || !code.HUD.Common.PromptFormat.portShown(_c))
      {
         code.HUD.Common.PromptFormat.portHoldStop();
         return;
      }
      var _t = getTimer() - _root.portHoldAt;
      if(_root.portHoldDrop)
      {
         // A blocked press never becomes armed just by waiting out the cooldown.
         if(!_root.portHoldBlocked && _t >= 450 && _root.portHoldSent == 0 &&
            getTimer() >= _root.portDropUntil &&
            code.HUD.Common.PromptFormat.portTarget() == _c)
         {
            fscommand("portTouchLog","PROMPT_DROP held=" + _t);
            fscommand("portKey",_root.portHoldKey);
            _root.portHoldSent = 1;
         }
         return;
      }
      var _due = 0;
      if(_t >= 2600) { _due = 61 + Math.floor((_t - 2600) * 0.2); }
      else if(_t >= 1300) { _due = 9 + Math.floor((_t - 1300) * 0.04); }
      else if(_t >= 300) { _due = 1 + Math.floor((_t - 300) * 0.008); }
      var _n = Math.min(10,_due - _root.portHoldSent);
      while(_n > 0)
      {
         fscommand("portKey",_root.portHoldKey);
         _root.portHoldSent = _root.portHoldSent + 1;
         _n = _n - 1;
      }
   }
   static function portHoldStop()
   {
      if(_root.portHoldTimer != undefined) { clearInterval(_root.portHoldTimer); }
      var _sent = _root.portHoldSent;
      var _drop = _root.portHoldDrop;
      _root.portHoldDrop = false;
      _root.portHoldTimer = undefined;
      _root.portHoldClip = undefined;
      _root.portHoldSent = 0;
      if(_sent > 0) { fscommand("portTouchLog","PROMPT_HOLD sent=" + _sent); }
      return _drop || _sent > 0;
   }
   static function portDrop(MC)
   {
      var _l = String(MC.portLabel).toLowerCase();
      return String(MC.portKey).toLowerCase() == "x" ||
             _l.indexOf("выбросить") >= 0 || _l.indexOf("drop") >= 0 ||
             _l.indexOf("wegwerfen") >= 0 || _l.indexOf("upuść") >= 0;
   }
   static function portClick()
   {
      if(_root.portSuppressRelease != undefined && _root.portSuppressRelease()) { return; }
      var _best = code.HUD.Common.PromptFormat.portTarget();
      if(_best != undefined && !code.HUD.Common.PromptFormat.portDrop(_best) &&
         !(_root.portPromptAction != undefined && _root.portPromptAction(_best)))
      {
         fscommand("portKey",_best.portKey);
      }
   }
   function formatPromptLine(MC, isVis, Icon, IsHold, HoldValue, Text, isEnabled)
   {
      var _oldKey = MC.portKey;
      MC.portKey = isVis && isEnabled ? Icon : "";
      MC.portLabel = Text;
      if(MC.portKey != "" && MC.portKey != _oldKey && code.HUD.Common.PromptFormat.portDrop(MC))
      {
         _root.portDropUntil = getTimer() + 1000;
      }
      if(MC.portTap != true)
      {
         MC.portTap = true;
         code.HUD.Common.PromptFormat.portRegister(MC);
      }'''

SAVE_TAP_OLD = '''      if(button == 1 && dblClick)
      {
         if(this.hoverBtn == this.lastClickBtn)
         {
            this.isDoubleClick = true;
         }
      }'''
SAVE_TAP_NEW = '''      if(button == 1 && this.hoverBtn != undefined && this.hoverBtn != null)
      {
         this.lastClickBtn = this.hoverBtn;
         this.isDoubleClick = true;
      }'''

PREVIEW_OLD = '''      if(button == 1 && dblClick)
      {
         if(this.hoverBtn != undefined && this.hoverBtn != null)
         {
            this.btnSelect();
         }
      }'''
PREVIEW_NEW = '''      if(button == 1)
      {
         if(this.hoverBtn != undefined && this.hoverBtn != null)
         {
            this.btnSelect();
         }
      }'''

# The title's "Press Any Key" ignores mouse buttons (C++ listens for keys): a tap or click there
# presses Enter.
ATTRACT_RULES = [
    ('__Packages/code/Shell/Attract.as', '''   var isOpenBool = false;''', '''   var isOpenBool = false;
   var portListener;'''),
    ('__Packages/code/Shell/Attract.as', '''         this.isOpenBool = true;''', '''         this.isOpenBool = true;
         fscommand("portAttract","open");
         if(this.portListener == undefined)
         {
            var _attract = this;
            this.portListener = new Object();
            this.portListener.onMouseUp = function()
            {
               if(_attract.isOpenBool && Key.getAscii(0,0,20562) == 0)
               {
                  fscommand("portKey","Enter");
               }
            };
            Mouse.addListener(this.portListener);
         }'''),
    ('__Packages/code/Shell/Attract.as', 'this.isOpenBool = false;', 'this.isOpenBool = false;\n         fscommand("portAttract","closed");'),
    ('frame_1/DoAction.as', 'var start = new code.Shell.Attract();',
     'var start = new code.Shell.Attract();\n_root.onUnload = function() { fscommand("portAttract","closed"); };'),
]

PROMPT = ('__Packages/code/HUD/Common/PromptFormat.as', PROMPT_OLD, PROMPT_NEW)
TILT = ('frame_1/DoAction.as', TILT_OLD, TILT_NEW)

RULES = {
    'danielle_savegame.gfx': [TILT, PROMPT,
                              ('__Packages/code/Shell/SaveLoad.as', SAVE_TAP_OLD, SAVE_TAP_NEW),
                              ('__Packages/code/Shell/SavePreview.as', PREVIEW_OLD, PREVIEW_NEW)],
    'danielle_shell.gfx': [TILT, PROMPT] + ATTRACT_RULES + [
                           ('__Packages/code/Shell/SavePreview.as', PREVIEW_OLD, PREVIEW_NEW)],
    'danielle_options.gfx': [TILT, PROMPT],
    'danielle_pausemenu.gfx': [TILT, PROMPT],
    'danielle_dialog.GFX': [TILT, PROMPT],
    'danielle_PDA.gfx': [TILT, PROMPT],
}

# Add transparent geometry to the retail button without replacing its hitArea.
# Compute the rectangle before creating its child so reopening cannot grow it.
PAD_HELPER = ("frame_1/DoAction.as", "_global.gfxExtensions = true;", """function portPad(mc, width, height, extendUp)
{
   if(mc == undefined || mc.portHit != undefined)
   {
      return;
   }
   var b = mc.getBounds(mc);
   var dx = Math.max(0,(width - (b.xMax - b.xMin)) / 2);
   var dy = Math.max(0,(height - (b.yMax - b.yMin)) / 2);
   var hit = mc.createEmptyMovieClip("portHit",mc.getNextHighestDepth());
   // Both fabricator page arrows have their own +y edge against the recipe
   // grid (Next is rotated 180 degrees). Grow only the edge away from it.
   if(extendUp)
   {
      b.yMin -= dy;
      b.yMax -= dy;
   }
   hit.beginFill(0,0);
   hit.moveTo(b.xMin - dx,b.yMin - dy);
   hit.lineTo(b.xMax + dx,b.yMin - dy);
   hit.lineTo(b.xMax + dx,b.yMax + dy);
   hit.lineTo(b.xMin - dx,b.yMax + dy);
   hit.lineTo(b.xMin - dx,b.yMin - dy);
   hit.endFill();
   // Leave the transparent geometry in the existing button's display subtree.
   // Its parent owns the original Scaleform mouse handlers.
}
_global.gfxExtensions = true;
var portMouseTrace = new Object();
portMouseTrace.onMouseDown = function(button,targetPath,index,x,y)
{
   fscommand("portMouseTrace",[button,targetPath,x,y,_root._xmouse,_root._ymouse]);
};
Mouse.addListener(portMouseTrace);""")


# A direct _root reference makes FFDec preload an extra AVM1 register.
# Retail _locN_ names pin register numbers, so a new preload can alias a row.
def after(script, anchor, addition):
    return ("__Packages/code/" + script + ".as", anchor, anchor + "\n" + addition)


# Session methods, not file lifetime: this HUD can remain loaded between hacks.
# A root child ticks only while its movie advances; ancestors must be visible.
RULES['danielle_hacking_2.gfx'] = [after('HUD/HackingMinigame2',
    'function ' + method + '\n   {', addition) for method, addition in [
    ('HackingMinigame2()', '''      var portRoot = eval("_root");
      portRoot.portHackRunning = false;
      portRoot.portHackToken = "";
      portRoot.portHackReport = function(visible)
      {
         var state = visible ? "1|" + this.portHackToken : "hide|";
         var now = getTimer();
         if(state != this.portHackLast || (visible && now - this.portHackAt >= 200))
         {
            this.portHackLast = state;
            this.portHackAt = now;
            fscommand("portHack",state);
         }
      };
      var portTick = portRoot.createEmptyMovieClip("portHackTick",portRoot.getNextHighestDepth());
      portTick.onEnterFrame = function()
      {
         var visible = this._parent.portHackRunning && !this._parent.portHackPaused;
         var mc = code.HUD.HackingMinigame2.screenMC;
         while(mc != undefined)
         {
            if(!mc._visible || mc._alpha == 0) visible = false;
            mc = mc._parent;
         }
         this._parent.portHackReport(visible);
      };'''),
    ('hackingOpen(target, level)', '      eval("_root").portHackRunning = true; eval("_root").portHackPaused = false; eval("_root").portHackToken = ""; eval("_root").portHackLast = undefined; fscommand("portHack","open|");'),
    ('hackingClose()', '      eval("_root").portHackRunning = false; eval("_root").portHackLast = undefined; fscommand("portHack","0|");'),
    ('hackingSuccess()', '      eval("_root").portHackRunning = false; eval("_root").portHackLast = undefined; fscommand("portHack","0|");'),
    ('hackingFail(How)', '      eval("_root").portHackRunning = false; eval("_root").portHackLast = undefined; fscommand("portHack","0|");'),
    ('pauseHacking(Value)', '      eval("_root").portHackPaused = Value; if(Value) eval("_root").portHackReport(false); else { eval("_root").portHackLast = undefined; fscommand("portHack","open|"); }'),
    ('updatePrompt(icon, x, y, vis, flashRed)', '''      var portFaces = ["xi_x","xi_y","xi_a","xi_b"];
      for(var portI = 0; portI < 4; portI++)
      {
         if(icon == portFaces[portI])
         {
            var portAscii = Key.getAscii(0,0,20581 + portI);
            if(portAscii != 0)
            {
               if(portAscii == 1) icon = "Mouse";
               else if(portAscii < 256) icon = portAscii == 32 ? "Space" : String.fromCharCode(portAscii);
               else
               {
                  var portKey = portAscii - 256;
                  var portNames = {k19:"Up",k20:"Down",k21:"Left",k22:"Right",k55:",",k56:".",k57:"Left Alt",k58:"Right Alt",k59:"Left Shift",k60:"Right Shift",k61:"Tab",k66:"Enter",k67:"Backspace",k68:"`",k69:"-",k70:"=",k71:"[",k72:"]",k73:"\\\\",k74:";",k75:"'",k76:"/",k92:"Page Up",k93:"Page Down",k111:"Escape",k112:"Delete",k113:"Left Ctrl",k114:"Right Ctrl",k115:"Caps Lock",k122:"Home",k123:"End",k124:"Insert"};
                  icon = portKey >= 131 && portKey <= 142 ? "F" + (portKey - 130) : portNames["k" + portKey];
               }
            }
         }
      }
      // Retail keeps the visible glyph when an update carries icon "": keep the token too.
      if(!vis) eval("_root").portHackToken = "";
      else if(icon != "" && icon != undefined) eval("_root").portHackToken = icon;
      if(eval("_root").portHackRunning && !eval("_root").portHackPaused)
         eval("_root").portHackReport(true);''')]]
RULES.setdefault('danielle_death_screen.gfx', []).append(after('Menus/Death',
    'function deathScreenDim()\n   {', '      fscommand("portHack","0|");'))


RULES['danielle_savegame.gfx'] += [PAD_HELPER, after(
    'Shell/SaveLoad', 'MC.gotoAndStop("_default");\n      MC.inner_mc.text_mc._visible = true;',
    '      eval("_root").portPad(MC.hitbox_mc,1312,90);')]

PREVIEW_PAD = after('Shell/SavePreview', '_loc7_.push(_loc2_);',
                    '            eval("_root").portPad(_loc2_.hitbox_mc,0,72);')
RULES['danielle_savegame.gfx'].append(PREVIEW_PAD)
# The global mouse-up listener fires before the row clip's on(release).
# Resolve the pressed row before btnSelect reads currentIndex.
RULES['danielle_savegame.gfx'].append((
    '__Packages/code/Shell/SaveLoad.as',
    '         this.btnSelect();\n         this.isDoubleClick = false;',
    '''         if(this.hoverBtn == this.lastClickBtn && listMC[this.hoverBtn] != undefined)
         {
            this.mouseBtnPress(listMC[this.hoverBtn],false);
            this.btnSelect();
         }
         this.isDoubleClick = false;'''))
RULES['danielle_shell.gfx'] += [PAD_HELPER, PREVIEW_PAD]

# Base's entitlement-dependent PurchaseWhiplash row becomes the same normal
# retail row as RelaunchWhiplash. Whiplash adapts the target/key to RelaunchPrey.
# Do this in the movie rather than claiming Steam DLC ownership globally.
EDITION_ROW_METHODS = '''   function portEditionRow(N)
   {
      var command = "RelaunchWhiplash";
      var label = "@ui_RelaunchWhiplash";
      var selected = this.btnArray[N];
      var found = false;
      var i = 0;
      while(i < this.btnArray.length)
      {
         var row = this.btnArray[i];
         if(row[0] == command || row[0] == "PurchaseWhiplash")
         {
            if(found)
            {
               if(row == selected) { selected = undefined; }
               this.btnArray.splice(i,1);
               continue;
            }
            row[0] = command;
            row[1] = label;
            row[2] = true;
            row[3] = 0;
            found = true;
         }
         i++;
      }
      if(!found)
      {
         // Defensive fallback for a retail list without either DLC row.
         i = 0;
         while(i < this.btnArray.length && this.btnArray[i][0] != "Options") { i++; }
         this.btnArray.splice(i,0,[command,label,true,0]);
      }
      if(selected != undefined)
      {
         for(i = 0; i < this.btnArray.length; i++)
         {
            if(this.btnArray[i] == selected) { return i; }
         }
      }
      return N == undefined ? N : Math.min(N,this.btnArray.length - 1);
   }
   function portEditionLabel(field, ID)
   {
      // Older base installs can omit the patch pack containing this DLC key.
      if(ID == "RelaunchWhiplash" && (field.text.charAt(0) == "@" ||
         field.text.toLowerCase() == "ui_relaunchwhiplash" || field.text == ""))
      {
         field.text = "PREY: MOONCRASH";
      }
   }
'''
RULES['danielle_shell.gfx'] += [
    ('__Packages/code/Shell/MainMenu.as', '   function clearButtons()',
     EDITION_ROW_METHODS + '   function clearButtons()'),
    after('Shell/MainMenu', 'function updateList(N)\n   {', '      N = this.portEditionRow(N);'),
    after('Shell/MainMenu', '_loc5_.text = this.btnArray[_loc3_][iText];',
          '            this.portEditionLabel(_loc5_,this.btnArray[_loc3_][iID]);'),
    # A pointer tap on a row must leave base's separate advertisement column.
    after('Shell/MainMenu', 'function mouseBtnPress(MC, PlaySound)\n   {',
          '      this.columnNum = 1;'),
]
RULES['danielle_pausemenu.gfx'] += [PAD_HELPER, after(
    'Shell/PauseMenu', '_loc2_.hitbox_mc.enabled = true;',
    '               eval("_root").portPad(_loc2_.hitbox_mc,0,60);')]
RULES['danielle_dialog.GFX'] += [PAD_HELPER, after(
    'Component/TextButton', 'this.m_hitMC._width = _loc2_;',
    '      eval("_root").portPad(this.m_hitMC,0,96);')]

RULES['danielle_options.gfx'] += [PAD_HELPER, after(
    'Shell/ListOptionWidget', 'this.m_rightMC.onPress = mx.utils.Delegate.create(this,this.onPressRight);',
    '      eval("_root").portPad(this.m_leftMC,110,50);\n      eval("_root").portPad(this.m_rightMC,110,50);'), after(
    'Shell/SliderOptionWidget', 'this.m_thumbPad = this.m_thumbMC._width / 2;',
    '''      if(this.m_thumbMC.portHalfWidth == undefined)
      {
         this.m_thumbMC.portHalfWidth = this.m_thumbPad;
      }
      this.m_thumbPad = this.m_thumbMC.portHalfWidth;
      eval("_root").portPad(this.m_thumbMC,48,50);
      eval("_root").portPad(this.m_trackMC,0,50 * 100 / Math.abs(this.m_trackMC._yscale));''')]

RULES['danielle_PDA.gfx'] += [PAD_HELPER] + [
    after('PDA/' + page, 'Loc.exit_mc._visible = true;', '            eval("_root").portPad(Loc.exit_mc,96,96);')
    for page in ('Tutorial', 'WeaponUpgrade', 'QuickSelect')]

# Both keypad layouts place digits and backspace on 70-unit centres. Fill
# the corners of each cell without taking any part of its neighbour.
RULES['danielle_keypad.gfx'] = [PAD_HELPER, after(
    'WorldUI/KeyPad', 'keypadSimpleMC.btn_9.number_txt.text = 9;',
    '''      for(var i = 0; i < 10; i++)
      {
         eval("_root").portPad(code.WorldUI.KeyPad.keypadMC["btn_" + i],70,70);
         eval("_root").portPad(code.WorldUI.KeyPad.keypadSimpleMC["btn_" + i],70,70);
      }
      eval("_root").portPad(code.WorldUI.KeyPad.keypadMC.back_btn,70,70);
      eval("_root").portPad(code.WorldUI.KeyPad.keypadSimpleMC.back_btn,70,70);
      eval("_root").portPad(code.WorldUI.KeyPad.keypadMC.admin,70,70);
      eval("_root").portPad(code.WorldUI.KeyPad.keypadSimpleMC.admin,70,70);''')]

RULES['danielle_fabricator.gfx'] = [PAD_HELPER, after(
    'WorldUI/Fabricator', 'DetailsLoc.description_mc.imageHolder_mc._visible = false;',
    '''      eval("_root").portPad(code.WorldUI.Fabricator.mainLoc.Prev,0,70,true);
      eval("_root").portPad(code.WorldUI.Fabricator.mainLoc.Next,0,70,true);''')]

# The item background receives the retail press. Its visible inset is three
# units per cell. A sibling hit clip covers exactly the item's occupied cells
# and does not change the background scale or the drag grid calculation.
RULES['danielle_inventory_external.gfx'] = [PROMPT, after(
    'Menus/InventoryExternal', '_loc3_.bg_mc._y = _loc10_;',
    '''      var hit = _loc3_.portCell;
      if(hit == undefined)
      {
         hit = _loc3_.createEmptyMovieClip("portCell",_loc3_.getNextHighestDepth());
      }
      hit.clear();
      hit.beginFill(0,100);
      hit.moveTo(-32.5,-32.5);
      hit.lineTo(_loc15_ - 32.5,-32.5);
      hit.lineTo(_loc15_ - 32.5,_loc16_ - 32.5);
      hit.lineTo(-32.5,_loc16_ - 32.5);
      hit.lineTo(-32.5,-32.5);
      hit.endFill();
      hit._visible = false;
      _loc3_.bg_mc.hitArea = hit;''')]

# The X has a retail release handler. Test its projected local
# coordinates so the padded margin invokes the same close on this modal.
_weapon = '__Packages/code/PDA/WeaponUpgrade.as'
RULES['danielle_PDA.gfx'] += [
    (_weapon, '   function onMouseDown(button, targetPath, mouseIdx, x, y, dblClick)',
     """   var portExitPressed;
   function portOverExit()
   {
      var mc = code.PDA.WeaponUpgrade.Loc.exit_mc;
      var b = mc.getBounds(mc);
      return mc._visible && Math.abs(mc._xmouse - (b.xMin + b.xMax) / 2) <= 48 &&
             Math.abs(mc._ymouse - (b.yMin + b.yMax) / 2) <= 48;
   }
   function onMouseDown(button, targetPath, mouseIdx, x, y, dblClick)"""),
    after('PDA/WeaponUpgrade', 'var _loc3_ = _root.btn.hoverBtn;',
          '      this.portExitPressed = button == 1 && this.portOverExit();'),
    after('PDA/WeaponUpgrade', 'function onMouseUp(button)\n   {',
          """      if(button == 1 && this.portExitPressed && this.portOverExit())
      {
         this.closeWeaponUpgrade();
         return;
      }"""),
    after('PDA/WeaponUpgrade', 'function closeWeaponUpgrade()\n   {',
          '''      if(!this.upgradeIsOpen) { return; }
      this.upgradeIsOpen = false;'''),
    (_weapon, '_root.btn.lastClickBtn = null;\n      fscommand("weaponUpgradeClose",true);\n      this.upgradeIsOpen = false;',
     '_root.btn.lastClickBtn = null;\n      fscommand("weaponUpgradeClose",true);')]

RULES['danielle_options.gfx'] += [
    after('Shell/MenuOption', 'function onClick()\n   {',
          """      if(this.m_widget.portClickArrow != undefined && this.m_widget.portClickArrow())
      {
         return;
      }"""),
    ('__Packages/code/Shell/ListOptionWidget.as', '   function enabled(Value)',
     """   function portClickArrow()
   {
      var y = this.m_baseMC._ymouse;
      var x = this.m_baseMC._xmouse;
      var left = this.m_leftMC;
      var right = this.m_rightMC;
      if(left.enabled && Math.abs(x - left._x) <= 48 && Math.abs(y - left._y) <= 26)
      {
         this.onPressLeft();
         return true;
      }
      if(right.enabled && Math.abs(x - right._x) <= 48 && Math.abs(y - right._y) <= 26)
      {
         this.onPressRight();
         return true;
      }
      return false;
   }
   function enabled(Value)""")]

# Attach Back/Close to the formatted hint's own coordinates. The common
# listener already resolves one closest visible clip on primary release.
def frame_after(anchor, script):
    return ('frame_1/DoAction.as', anchor, anchor + '\n' + script)


def local_prompts():
    return after('HUD/Common/PromptFormat', 'MC.portKey = isVis && isEnabled ? Icon : "";',
                 '      MC.portLocal = true;')


OPTIONS_BACK = frame_after('var global = new code.Shell.Common.Global();', """
function portOverBackButton(mc)
{
   var h = mc.hitbox_mc;
   if(h == undefined || !h.enabled || !code.HUD.Common.PromptFormat.portShown(mc)) { return false; }
   var b = h.getBounds(h);
   return h._xmouse >= b.xMin && h._xmouse <= b.xMax && h._ymouse >= b.yMin && h._ymouse <= b.yMax;
}
function portBackHint(mc)
{
   if(mc == undefined || mc._parent._name != "footer_mc") { return false; }
   var key = String(mc.portKey).toLowerCase();
   return key == "backspace" || key == "bksp" || key == "back space" ||
          key == "xi_b" || key == "ps4_circle" || key == "pad_b";
}
function portPromptAction(mc)
{
   if(!portBackHint(mc)) { return false; }
   fscommand("portTouchLog","OPTIONS_BACK " + mc.portKey);
   global.backPressed(mc);
   return true;
}""")
RULES['danielle_options.gfx'] += [local_prompts(), OPTIONS_BACK, after(
    'Shell/OptionMenu', 'prompt.formatPromptLine(R2MC,true,this.R2String,false,0,"",true);',
    '''      // The retail headers own tab taps. These keyboard/controller
      // hints have no text label and are not touch buttons.
      L1MC.portKey = "";
      R1MC.portKey = "";
      L2MC.portKey = "";
      R2MC.portKey = "";'''), after(
    'Shell/OptionMenu', 'if(button == 1 && this.isDropOpen)\n      {',
    '         if(_root.portBackHint(code.HUD.Common.PromptFormat.portTarget()) || _root.portOverBackButton(_root.master_mc.options_mc.back_mc)) { return; }')]

# A retail tab selects its page on press. Its release can also hit the
# enlarged Q/E or subpage prompt, which would navigate a second time.
for callback in ('onPressTab', 'onPressSubTab'):
    RULES['danielle_options.gfx'].append(after(
        'Shell/OptionMenu', 'function ' + callback + '(id)\n   {',
        '      if(Key.getAscii(0,0,20562) != 0) { _root.portTabContact = Key.getAscii(0,0,20564); }'))

# Only the pressed MenuOption owns the gesture. A row's arrows and its body
# share this capture. The native classifier supplies the latched direction
# even when GFx receives a complete short swipe in a single update.
_swipe = frame_after('var optionMenu = new code.Shell.OptionMenu();', """
// Resolve a coalesced drag to the row at the original down position.
function portContains(mc, x, y)
{
   if(mc == undefined) { return false; }
   var p = {x:x,y:y};
   mc.globalToLocal(p);
   var b = mc.getBounds(mc);
   return p.x >= b.xMin && p.x <= b.xMax && p.y >= b.yMin && p.y <= b.yMax;
}
function portStartRow()
{
   var packed = Key.getAscii(0,0,20563);
   var x = (packed << 16) >> 16;
   var y = packed >> 16;
   if(_root.isDropOpen || _root.master_mc.dropDown_context_mc._visible) { return undefined; }
   var popup = _root.master_mc.videoSettings_mc._visible;
   if(!popup && !portContains(_root.master_mc.options_mc.mc_scrollView,x,y)) { return undefined; }
   var rows = popup ? popupMenu.m_attributes : optionMenu.m_attributes;
   for(var i = 0; i < rows.length; i++)
   {
      var row = rows[i];
      if(row.portSwipeRow && row.m_hitMC.enabled && code.HUD.Common.PromptFormat.portShown(row.getBaseMC()) &&
         portContains(row.m_hitMC,x,y)) { return row; }
   }
   return undefined;
}
function portSuppressRelease()
{
   if(Key.getAscii(0,0,20562) != 0 && _root.portTabContact === Key.getAscii(0,0,20564)) { return true; }
   return Key.getAscii(0,0,20562) >= 2 &&
          (_root.portStepped == Key.getAscii(0,0,20564) || portStartRow() != undefined);
}
function portRowPress(row, arrow)
{
   var widget = row.getWidget();
   if(Key.getAscii(0,0,20562) == 0)
   {
      if(arrow < 0) { widget.onPressLeft(); }
      if(arrow > 0) { widget.onPressRight(); }
      return;
   }
   if(_root.isDropOpen || _root.master_mc.dropDown_context_mc._visible) { return; }
   var serial = Key.getAscii(0,0,20564);
   if(_root.portCapture.serial == serial) { return; }
   if(Key.getAscii(0,0,20562) >= 2)
   {
      var start = portStartRow();
      if(start == undefined) { return; }
      row = start; widget = start.getWidget(); arrow = 0;
   }
   var capture = {row:row,widget:widget,arrow:arrow,used:false,serial:serial};
   _root.portCapture = capture;
   capture.step = function()
   {
      var kind = Key.getAscii(0,0,20562);
      if(!this.used && this.serial == Key.getAscii(0,0,20564) && (kind == 2 || kind == 3) && !_root.isDropOpen &&
         this.row.getWidget() == this.widget && this.row.m_hitMC.enabled &&
         code.HUD.Common.PromptFormat.portShown(this.row.getBaseMC()))
      {
         this.used = true;
         _root.portStepped = this.serial;
         fscommand("portTouchLog","OPTION_SWIPE row=" + this.row.getIndex() + " direction=" + (kind == 2 ? "left" : "right"));
         if(kind == 2) { this.widget.onPressLeft(); } else { this.widget.onPressRight(); }
      }
   };
   capture.step();
}
var portRowListener = new Object();
portRowListener.onMouseDown = function(button)
{
   if((button == undefined || button == 1) && !_root.isDropOpen && Key.getAscii(0,0,20562) >= 2)
   {
      var row = portStartRow();
      if(row != undefined) { portRowPress(row,0); }
   }
};
portRowListener.onMouseMove = function() { _root.portCapture.step(); };
portRowListener.onMouseUp = function(button)
{
   var capture = _root.portCapture;
   if(capture == undefined || (button != undefined && button != 1)) { return; }
   capture.step();
   if(!capture.used && capture.serial == Key.getAscii(0,0,20564) && !_root.isDropOpen && capture.row.m_hitMC.enabled && code.HUD.Common.PromptFormat.portShown(capture.row.getBaseMC()))
   {
      if(capture.arrow < 0) { capture.widget.onPressLeft(); }
      if(capture.arrow > 0) { capture.widget.onPressRight(); }
   }
   delete _root.portCapture;
};
Mouse.addListener(portRowListener);""")
RULES['danielle_options.gfx'] += [_swipe, after(
    'Shell/MenuOption', 'this.m_widget = this.createWidget(widgetType,this.m_widgetHookMC,this.m_index);',
    """         this.portSwipeRow = widgetType == LIST_WIDGET || widgetType == SWITCH_WIDGET;
         if(this.portSwipeRow)
         {
            var row = this;
            this.m_hitMC.onPress = function() { _root.portRowPress(row,0); };
         }
         else { delete this.m_hitMC.onPress; }"""), after(
    'Shell/MenuOption', 'function onClick()\n   {',
    '      if(_root.portSuppressRelease()) { return; }'),
    after('Shell/MenuOption', '   var m_widget;', '   var portSwipeRow;')]
# If a coalesced press lands on a different control, only consume it when
# its original touch landed on an enabled swipe row.
for widget, method in [('SliderOptionWidget', 'onPress'), ('SliderOptionWidget', 'onPressTrack'),
                       ('DropDownOptionWidget', 'onPress'), ('CommandOptionWidget', 'onPress')]:
    RULES['danielle_options.gfx'].append(after(
        'Shell/' + widget, 'function ' + method + '()\n   {',
        '      if(_root.portSuppressRelease()) { return; }'))

for widget, left, right in [('ListOptionWidget', 'm_leftMC', 'm_rightMC'),
                            ('SwitchOptionWidget', 'm_OnMC', 'm_OffMC')]:
    RULES['danielle_options.gfx'].append(after(
        'Shell/' + widget, 'this.' + right + '.onRollOut = mx.utils.Delegate.create(this,this.onRollOutRight);',
        '      var row = this.m_owner;\n'
        '      this.' + left + '.onPress = function() { _root.portRowPress(row,-1); };\n'
        '      this.' + right + '.onPress = function() { _root.portRowPress(row,1); };'))

for movie in ('brightness', 'character_select', 'controllermap', 'death_screen',
              'endgame', 'note', 'tutoriallist', 'inventory_external',
              'tutorial_card', 'dialog_ingame'):
    RULES.setdefault('danielle_' + movie + '.gfx', []).append(TILT)


CLOSE_HINT = frame_after('_global.gfxExtensions = true;', """
function portCloseHint(mc)
{
   var key = String(mc.portKey).toLowerCase();
   var label = String(mc.portLabel).toLowerCase();
   return key == "rmb" || key == "mouse2" || key == "mouse 2" || key == "mouse_right" ||
          key == "right mouse" || key == "пкм" || mc.portKey == "ПКМ" || key == "backspace" ||
          key == "esc" || key == "escape" || key == "xi_b" || key == "ps4_circle" ||
          key == "pad_b" || label == "@ui_closecap" || label == "@ui_back" ||
          label == "close" || label == "back" || label == "назад" || label == "закрыть";
}""")


def close_prompt(movie, receiver):
    # Both popup classes use the string "close" in their header's timeline release.
    return frame_after('_global.gfxExtensions = true;', """
function portPromptAction(mc)
{
   if(!portCloseHint(mc)) { return false; }
   fscommand("portTouchLog","POPUP_CLOSE MOVIE close");
   RECEIVER.onButtonPress("close");
   return true;
}""".replace('MOVIE', movie).replace('RECEIVER', receiver))


for movie, receiver in [('tutorial_card', 'tut'), ('note', 'note')]:
    RULES['danielle_' + movie + '.gfx'] += [PROMPT, local_prompts(), CLOSE_HINT, close_prompt(movie, receiver)]

# Dialog prompt clips correspond one-to-one to retail addButton indices.
# The keyboard/mouse header in the in-game version has a separate -1 exit.
for movie, suffix in [('danielle_dialog.GFX', ''), ('danielle_dialog_ingame.gfx', '_InGame')]:
    if suffix:
        RULES[movie] += [PROMPT, PAD_HELPER, after(
            'Component/TextButton_InGame', 'this.m_hitMC._width = _loc2_;',
            '      eval("_root").portPad(this.m_hitMC,0,96);')]
    RULES[movie].append(CLOSE_HINT)
    RULES[movie].append(after('Component/Dialog' + suffix, 'function onButtonPress(id)\n   {',
                              '      if(Key.getAscii(0,0,20562) != 0) { fscommand("portTouchLog","POPUP_CALLBACK ' + movie + ' " + id); }'))
    RULES[movie] += [local_prompts(),
        after('Component/Dialog' + suffix,
              '_loc5_.update(label,input);',
              '         _loc2_.portDialogButton = String(_loc3_);'),
        frame_after('_global.gfxExtensions = true;', """
function portPromptAction(mc)
{
   if(mc.portDialogButton == undefined)
   {
      if(ALLOW_HEADER_CLOSE && portCloseHint(mc))
      {
         fscommand("portTouchLog","POPUP_CLOSE dialog_ingame -1");
         dialog.onButtonPress(-1);
         return true;
      }
      return false;
   }
   fscommand("portTouchLog","POPUP_BUTTON MOVIE " + mc.portDialogButton);
   dialog.onButtonPress(mc.portDialogButton);
   return true;
}""".replace('MOVIE', movie).replace('ALLOW_HEADER_CLOSE', 'true' if suffix else 'false'))]
RULES['danielle_dialog_ingame.gfx'] += [after(
    'Component/Dialog_InGame', 'this.m_baseMC.header._x = _loc2_ / 2 - 20;',
    """      var header = this.m_baseMC.header;
      var owner = this;
      if(header.portClose == undefined)
      {
         var hit = header.createEmptyMovieClip("portClose",header.getNextHighestDepth());
         var b = header.exit_mc.getBounds(header);
         var labelWidth = Math.max(72,header.header_txt.textWidth + 16);
         hit.beginFill(0,0);
         hit.moveTo(b.xMin - labelWidth,b.yMin - 10);
         hit.lineTo(b.xMax + 10,b.yMin - 10);
         hit.lineTo(b.xMax + 10,b.yMax + 10);
         hit.lineTo(b.xMin - labelWidth,b.yMax + 10);
         hit.endFill();
         hit.onRelease = function() {
            if(this._parent.exit_mc._visible) {
               fscommand("portTouchLog","POPUP_CLOSE dialog_ingame -1");
               owner.onButtonPress(-1);
            }
         };
      }
      header.portClose._visible = header.exit_mc._visible;"""),
    after('Component/Dialog_InGame','this.m_baseMC.header.exit_mc._visible = false;',
          '            this.m_baseMC.header.portClose._visible = false;'),
    after('Component/Dialog_InGame','this.m_baseMC.header.exit_mc._visible = true;',
          '            this.m_baseMC.header.portClose._visible = true;')]

_context = '__Packages/code/PDA/Common/ContextMenu.as'
_inventory = '__Packages/code/PDA/Inventory.as'
_mouse = '__Packages/code/Component/Inventory/MouseController.as'
RULES['danielle_PDA.gfx'] += [
    (_inventory, 'if(button == 1 && dblClick)',
     'if(button == 1 && dblClick && Key.getAscii(0,0,20562) == 0)'),
    (_inventory, 'this.mouseController.startDrag(_loc4_);',
     'this.mouseController.startDrag(_loc4_,Key.getAscii(0,0,20562) != 0);'),
    (_mouse, 'function startDrag(itemId)\n   {', '''var portTapSerial;
   static var TOUCH_SLOP_SQ = 18 * 18;
   function startDrag(itemId, touch)
   {
      this.portTapSerial = touch ? Key.getAscii(0,0,20564) : undefined;'''),
    after('Component/Inventory/MouseController', 'function releaseDrag()\n   {',
          '      if(this.m_bDragging) { _root.portDropUntil = getTimer() + 1000; }\n'
          '      this.portTapSerial = undefined;'),
    (_mouse, '            fscommand("inventoryPlaceItem",this.m_itemId);',
     '            _root.portDropUntil = getTimer() + 1000;\n'
     '            fscommand("inventoryPlaceItem",this.m_itemId);'),
    (_mouse, '\n      fscommand("inventoryPlaceItem",this.m_itemId);',
     '\n      _root.portDropUntil = getTimer() + 1000;\n'
     '      fscommand("inventoryPlaceItem",this.m_itemId);'),
    (_mouse, 'if(_loc5_ > DRAG_START_DISTANCE_SQ)\n         {',
     '''if(_loc5_ > (this.portTapSerial == undefined ? DRAG_START_DISTANCE_SQ : TOUCH_SLOP_SQ))
         {
            this.portTapSerial = undefined;'''),
    after('Component/Inventory/MouseController', 'function onMouseUp()\n   {', '''
      if(this.portTapSerial != undefined && !this.m_bDragging)
      {
         var id = this.m_itemId;
         var dx = _root._xmouse - this.m_startPos.x;
         var dy = _root._ymouse - this.m_startPos.y;
         var tap = this.portTapSerial == Key.getAscii(0,0,20564) &&
                   Key.getAscii(0,0,20562) == 1 && dx * dx + dy * dy <= TOUCH_SLOP_SQ;
         this.releaseDrag();
         if(tap)
         {
            fscommand("portTouchLog","INVENTORY_TAP item=" + id);
            _root.portRequestInventoryMenu(id);
         }
         return;
      }'''),
    after('Component/Inventory/MouseController', 'function onMouseDown()\n   {',
          '      if(this.portTapSerial != undefined) { return; }'),
    after('PDA/Common/ContextMenu', '_loc2_._visible = true;',
          '            _loc2_._y = 10 + 64 * _loc3_;\n            _loc2_._yscale = 160;'),
    (_context, '10 + this.btnNum * 40 + 5', '10 + this.btnNum * 64 + 5'),
    (_context, '''      var _loc8_ = _loc5_._y + _loc7_;
      var _loc9_ = 360;
      if(_loc8_ > _loc9_)
      {
         _loc5_._y = 360 - _loc7_;
      }''', '''      _loc5_._y = Math.min(_loc5_._y,360 - _loc7_);
      // The opening tween starts at -5000. Clamp at its interactive depth.
      var previousZ = _loc5_._z;
      _loc5_._z = -1000;
      var frame = _loc5_.frame_mc.getBounds(_loc5_);
      var corners = [{x:frame.xMin,y:frame.yMin},{x:frame.xMax,y:frame.yMin},
                     {x:frame.xMin,y:frame.yMax},{x:frame.xMax,y:frame.yMax}];
      var left = Stage.width;
      var right = 0;
      var top = Stage.height;
      var bottom = 0;
      for(var i = 0; i < 4; i++)
      {
         var corner = corners[i];
         _loc5_.localToGlobal(corner);
         left = Math.min(left,corner.x);
         right = Math.max(right,corner.x);
         top = Math.min(top,corner.y);
         bottom = Math.max(bottom,corner.y);
      }
      var origin = {x:0,y:0};
      _loc5_.localToGlobal(origin);
      origin.x += Math.max(0,24 - left) - Math.max(0,right - Stage.width + 24);
      origin.y += Math.max(0,24 - top) - Math.max(0,bottom - Stage.height + 24);
      _loc5_.globalToLocal(origin);
      _loc5_._x += origin.x * _loc5_._xscale / 100;
      _loc5_._y += origin.y * _loc5_._yscale / 100;
      _loc5_._z = previousZ;'''),
    (_context, 'this.formatButtons();\n      if(_root.controlScheme',
     'this.formatButtons();\n      fscommand("portTouchLog","CONTEXT rows=" + this.btnNum + " pitch=64 x=" + _loc3_._x + " y=" + _loc3_._y);\n      if(_root.controlScheme')]

# Right-click builds secondary actions such as Split. The primary actions for
# the selected item live on the separate localized inventory prompt strip.
RULES['danielle_PDA.gfx'] += [
    frame_after('var invPrompt = new code.PDA.Common.InventoryPrompts();', '''
function portRequestInventoryMenu(id)
{
   _com.greensock.TweenMax.killDelayedCallsTo(_root.portOpenInventoryMenu);
   _root.portPendingItem = undefined;
   _root.portInventoryActions = undefined;
   if(context.contextIsOpen)
   {
      fscommand("inventoryRightClick",-1);
      if(_root.portMenuItem == id) { return; }
   }
   _root.portPendingItem = id;
   portTryInventoryMenu();
}
function portTryInventoryMenu()
{
   var id = _root.portPendingItem;
   if(id == undefined || !_root.portItemReady) { return; }
   _root.portPendingItem = undefined;
   // Let the native invPromptsOpen call return before opening another layer.
   _com.greensock.TweenMax.delayedCall(0.01,_root.portOpenInventoryMenu,[id]);
}
function portOpenInventoryMenu(id)
{
   if(_root.context.contextIsOpen) { return; }
   var rows = [];
   var strip = _root.master_mc.page2_mc.inventory_mc.Grid_mc.prompts_mc.inner_mc;
   for(var i = 1; i <= 4; i++)
   {
      var p = strip["prompt" + i];
      var label = String(p.portLabel).toLowerCase();
      if(!p._visible || !p.portKey || p.portLabel == "Меню" || label == "menu" || label == "меню" ||
         label == "@ui_menu") { continue; }
      rows.push([p.portLabel,true,false,p.portKey,id]);
   }
   _root.portInventoryActions = {item:id,rows:rows,at:getTimer()};
   fscommand("portTouchLog","INVENTORY_ACTIONS item=" + id + " count=" + rows.length);
   fscommand("inventoryRightClick",id);
}
function portMergeInventoryActions(menu, id)
{
   var actions = _root.portInventoryActions;
   _root.portInventoryActions = undefined;
   _root.portMenuItem = id;
   if(actions == undefined || actions.item != id || getTimer() - actions.at > 1000) { return; }
   for(var i = 0; i < actions.rows.length && menu.contextBtnArray.length < menu.btnMax; i++)
   {
      menu.contextBtnArray.push(actions.rows[i]);
   }
}
function portInventoryAction(row)
{
   if(row[3] == undefined) { return false; }
   // Leave the native context layer before routing the selected item's key.
   fscommand("inventoryRightClick",row[4]);
   fscommand("portKey",row[3]);
   return true;
}'''),
    after('PDA/Inventory', 'function itemNav(Row, Col, W, H, Conflict)\n   {',
          '      if(Row != this.oldRow || Col != this.oldCol) { _root.portItemReady = false; }'),
    after('PDA/Common/InventoryPrompts', 'this.openTween.restart();',
          '      _root.portDropUntil = getTimer() + 1000;\n'
          '      _root.portItemReady = true;\n      _root.portTryInventoryMenu();'),
    after('PDA/Common/ContextMenu', 'function contextMenuOpen(ID)\n   {',
          '      this.portOpenedAt = getTimer();\n      _root.portMergeInventoryActions(this,ID);'),
    after('PDA/Inventory', 'function exitPage()\n   {',
          '      _root.portPendingItem = undefined;\n      _root.portItemReady = false;\n'
          '      _com.greensock.TweenMax.killDelayedCallsTo(_root.portOpenInventoryMenu);'),
    after('PDA/Common/ContextMenu', 'function contextSelect()\n   {',
          '      if(getTimer() - this.portOpenedAt < 400) { fscommand("portTouchLog","CONTEXT_GUARD"); return; }\n      if(_root.portInventoryAction(this.contextBtnArray[this.contextNav - 1])) { return; }')]

# The split quantity screen has its own global footer (W/S, Enter, Backspace).
# Retail removes the unavailable direction at each quantity bound.
RULES['danielle_PDA.gfx'] += [
    after('PDA/Common/Global', 'this.promptVisArray.push(isVis);',
          '      promptLoc["prompt" + Place].portBinding = isVis ? String(Prompt).toLowerCase() : "";'),
    after('PDA/Common/Global', 'prompt.formatPromptsHorizontal("right",promptLoc,this.promptVisArray);', '''
      var up = false;
      var down = false;
      var confirm = false;
      var cancel = false;
      for(var i = 1; i <= 8; i++) {
         var p = promptLoc["prompt" + i];
         if(!p._visible) { continue; }
         up = up || p.portBinding == "w";
         down = down || p.portBinding == "s";
         var label = String(p.portLabel).toLowerCase();
         confirm = confirm || label == "@ui_confirm" || label == "confirm" ||
                   label == "подтвердить" || label == "bestätigen" || label == "potwierdź";
         cancel = cancel || label == "@ui_cancel" || label == "cancel" ||
                  label == "отмена" || label == "abbrechen" || label == "anuluj";
      }
      _root.portSplitUp = up;
      _root.portSplitDown = down;
      var split = _root.btn.currentPage == "INVENTORY" &&
                  (up || down || (confirm && cancel && !_root.context.contextIsOpen));
      if(split) {
         for(i = 1; i <= 8; i++) { promptLoc["prompt" + i]._visible = false; }
      }
      _root.portSetSplit(split);'''),
    frame_after('var invPrompt = new code.PDA.Common.InventoryPrompts();', '''
function portSetSplit(open)
{
   if(open) {
      _root.portSplitCount();
      if(_root.portSplitPulse == undefined) {
         if(_global.portSplitSerial == undefined) { _global.portSplitSerial = 0; }
         _global.portSplitSerial = _global.portSplitSerial % 999999 + 1;
         _root.portSplitInstance = _global.portSplitSerial;
         _root.portSplitSynthetic = {};
         _root.portSplitSyntheticUntil = {};
         fscommand("portInventorySplit","open|" + _root.portSplitInstance);
         _root.portSplitPulse = setInterval(_root.portReportSplit,150);
      }
   } else if(!open && _root.portSplitPulse != undefined) {
      clearInterval(_root.portSplitPulse);
      _root.portSplitPulse = undefined;
      _root.portSplitLast = undefined;
      fscommand("portInventorySplit","close|" + _root.portSplitInstance);
      _root.portSplitCount();
   }
}
function portReportSplit()
{
   _root.portSplitCount();
   if(code.HUD.Common.PromptFormat.portShown(_root.master_mc.page2_mc.inventory_mc) &&
      code.HUD.Common.PromptFormat.portShown(_root.master_mc.footer_mc.prompts_mc)) {
      fscommand("portInventorySplit","visible|" + _root.portSplitInstance);
   }
}'''),
    after('PDA/Inventory', 'function onMouseDown(button, targetPath, mouseIdx, x, y, dblClick)\n   {', '''
      // Enter confirms the quantity in keyboard mode, leaving the stack in hand.
      // An empty grid cell has no item clip to start the retail mouse drag.
      if(button == 1 && Key.getAscii(0,0,20562) != 0 && this.moveBool &&
         !this.mouseController.isDragging() && _root.portSplitPulse == undefined &&
         Loc.Grid_mc.null_mc.sizeBorder.hitTest(_root._xmouse,_root._ymouse,false)) {
         var pos = new flash.geom.Point();
         this.getMouseGridPos(pos);
         fscommand("inventoryDragPos",[pos.x,pos.y]);
         _root.portDropUntil = getTimer() + 1000;
         fscommand("inventoryPlaceItem",this.currentID);
         return;
      }'''),
    after('PDA/Inventory', 'function exitPage()\n   {', '      _root.portSetSplit(false);')]

# Drop amount row: the retail arrows step the amount by one per click (C++ answers each
# popupMenuArrowPress with contextMenuDropAmount). Holding an arrow (a touch held 350 ms is a
# held left button) repeats it after 0.4 s and accelerates: steps of 1, then 10 after 1.6 s,
# then 100 after 3 s, until release or the C++ side hides the arrow at the bound.
RULES['danielle_PDA.gfx'] += [
    frame_after('var invPrompt = new code.PDA.Common.InventoryPrompts();', '''
function portSplitArrows(q)
{
   _root.portSplitQ = q;
   if(_root.portSplitListener != undefined) { return; }
   var l = {};
   l.onMouseDown = function()
   {
      var r = _root.portSplitQ;
      if(r == undefined || !r._visible || !_root.context.contextIsOpen) { return; }
      var x = _root._xmouse;
      var y = _root._ymouse;
      var a = undefined;
      if(r.arrow_L._visible && r.arrow_L.hitTest(x,y,true)) { a = r.arrow_L; }
      else if(r.arrow_R._visible && r.arrow_R.hitTest(x,y,true)) { a = r.arrow_R; }
      if(a == undefined) { return; }
      _root.portSplitStop();
      _root.portSplitArrow = a;
      _root.portSplitAt = getTimer();
      _root.portSplitTimer = setInterval(_root.portSplitTick,60);
   };
   l.onMouseUp = function() { _root.portSplitStop(); };
   _root.portSplitListener = l;
   Mouse.addListener(l);
}
function portSplitStop()
{
   if(_root.portSplitTimer != undefined) { clearInterval(_root.portSplitTimer); }
   _root.portSplitTimer = undefined;
   _root.portSplitArrow = undefined;
}
function portSplitTick()
{
   var a = _root.portSplitArrow;
   if(a == undefined || !a._visible || !_root.context.contextIsOpen) { _root.portSplitStop(); return; }
   var held = getTimer() - _root.portSplitAt;
   if(held < 400) { return; }
   var n = held < 1600 ? 1 : (held < 3000 ? 10 : 100);
   var parts = String(a).split("_");
   var dir = parts[parts.length - 1];
   for(var i = 0; i < n && a._visible; i++) { fscommand("popupMenuArrowPress",dir); }
}'''),
    after('PDA/Common/ContextMenu', '_loc2_.inner_mc.text_mc.quantityArrows_mc._visible = true;',
          '               _root.portSplitArrows(_loc2_.inner_mc.text_mc.quantityArrows_mc);')]

# Shared by the base and Whiplash builders. The keyboard split routine transfers
# one item between two stacks, calls inv.updateCount for both, then formats the
# footer. It never allows either stack to become empty (base 0x181630160).
SPLIT_FEEDBACK = '''
function portSplitSound(event)
{
   // GFx can process many native callbacks in one Advance. Gate in the host.
   fscommand("portSplitSound",event);
}
function portSplitActions()
{
   if(_root.portSplitPulse == undefined) { return; }
   _root.portReportSplit();
   for(var batch = 0; batch < 16; batch++) {
      var value = Key.getAscii(0,0,6000000 + _root.portSplitInstance);
      if(!value) { return; }
      var action = value & 7;
      var syntheticKey = action == 1 ? 87 : (action == 2 ? 83 : (action == 3 ? 13 : 27));
      if(!_root.portSplitSynthetic[syntheticKey]) { _root.portSplitSynthetic[syntheticKey] = 0; }
      _root.portSplitSynthetic[syntheticKey]++;
      _root.portSplitSyntheticUntil[syntheticKey] = getTimer() + 250;
      var repeat = (value & 8) != 0;
      var steps = value >> 4;
      if(action == 1 || action == 2) {
         var allowed = action == 1 ? _root.portSplitUp : _root.portSplitDown;
         _root.portSplitSound(allowed ? (action == 1 ? "NavUp" : "NavDown") : (repeat ? "Error" : "ErrorPress"));
      } else {
         _root.portSplitSound(action == 3 ? "Select" : "Cancel");
         return;
      }
   }
}
function portSplitCount()
{
   var field = _root.portSplitCount_txt;
   if(_root.portSplitPulse == undefined) {
      if(field != undefined) { field._visible = false; }
      return;
   }
   var inv = _root.inv;
   var index = inv.getItemIndex(inv.currentID);
   var quantity = Number(inv.invArray[index][7]);
   var maximum = Number(_root.portSplitTotal) - 1;
   if(isNaN(quantity) || isNaN(maximum) || maximum < 1 || quantity < 1 || quantity > maximum) {
      if(field != undefined) { field._visible = false; }
      return;
   }
   if(_root.portSplitLast != undefined && quantity != _root.portSplitLast) {
      _root.portSplitSound(quantity > _root.portSplitLast ? "NavUp" : "NavDown");
   }
   _root.portSplitLast = quantity;
   if(field == undefined) {
      // Root space avoids the PDA's tilted/scaled inventory and its masks.
      _root.createTextField("portSplitCount_txt",_root.getNextHighestDepth(),1540,190,340,64);
      field = _root.portSplitCount_txt;
      var source = inv.activeMC.label_mc.text_txt;
      var format = source.getTextFormat();
      format.size = 38;
      format.align = "center";
      field.setNewTextFormat(format);
      field.embedFonts = source.embedFonts;
      field.selectable = false;
      field.textColor = 14151158; // 0xd7edf6, shared Android panel/game-font light text.
      field.background = true;
      field.backgroundColor = 1321773;
      field.textAutoSize = "shrink";
   }
   field.text = quantity + " / " + maximum;
   field._visible = code.HUD.Common.PromptFormat.portShown(_root.master_mc.page2_mc.inventory_mc);
}
var portSplitKeys = {};
portSplitKeys.held = {};
portSplitKeys.onKeyUp = function() { delete this.held[Key.getCode()]; };
portSplitKeys.onKeyDown = function()
{
   if(_root.portSplitPulse == undefined ||
      !code.HUD.Common.PromptFormat.portShown(_root.master_mc.page2_mc.inventory_mc)) { return; }
   // Panel keys already posted feedback before entering the retail input queue.
   var key = Key.getCode();
   if(_root.portSplitSynthetic[key] > 0 && getTimer() < _root.portSplitSyntheticUntil[key]) {
      _root.portSplitSynthetic[key]--; return;
   }
   _root.portSplitSynthetic[key] = 0;
   var repeat = this.held[key];
   this.held[key] = true;
   if(key == 87 || key == 83) {
      // The retail footer omits W/S exactly when that direction is denied.
      var allowed = key == 87 ? _root.portSplitUp : _root.portSplitDown;
      _root.portSplitSound(allowed ? (key == 87 ? "NavUp" : "NavDown") : (repeat ? "Error" : "ErrorPress"));
   }
   else if(key == 13) { _root.portSplitSound("Select"); }
   else if(key == 27 || key == 8) { _root.portSplitSound("Cancel"); }
};
Key.addListener(portSplitKeys);
var portSplitActionTick = _root.createEmptyMovieClip("portSplitActionTick",_root.getNextHighestDepth());
portSplitActionTick.onEnterFrame = function() { _root.portSplitActions(); };
'''
RULES['danielle_PDA.gfx'] += [
    frame_after('var invPrompt = new code.PDA.Common.InventoryPrompts();', SPLIT_FEEDBACK),
    after('PDA/Common/ContextMenu', 'var _loc4_ = this.getItemIndex(ID);', '''
      _root.portSplitTotal = Number(_root.inv.invArray[_loc4_][7]);'''),
    # Also supports keyboard users who split without first opening the context menu.
    after('PDA/Inventory', 'function setCurrentItemArray(ID)\n   {', '''
      if(!this.moveBool && _root.portSplitPulse == undefined) {
         _root.portSplitTotal = Number(this.invArray[this.getItemIndex(ID)][7]);
      }'''),
    after('PDA/Inventory', 'this.invArray[_loc2_][aQuant] = Quantity;', '''
         if(_root.portSplitPulse != undefined && ID == this.currentID) {
            _root.portSplitCount();
         }'''),
]
# Sprite 185 is a second Back visual (Options panel / controller diagram).
# Enlarge its existing release target to include the label and trace both
# routes in the common retail callback.
RULES['danielle_options.gfx'] += [
    frame_after('popupMenu.init(_root.master_mc.videoSettings_mc);', """
function portBackButton(mc)
{
   var h = mc.hitbox_mc;
   if(h == undefined) { return; }
   var b = mc.inner_mc.getBounds(h);
   var area = h.createEmptyMovieClip("portLabelHit",h.getNextHighestDepth());
   area.beginFill(0,0);
   area.moveTo(b.xMin - 6,b.yMin - 10);
   area.lineTo(b.xMax + 6,b.yMin - 10);
   area.lineTo(b.xMax + 6,b.yMax + 10);
   area.lineTo(b.xMin - 6,b.yMax + 10);
   area.endFill();
}
portBackButton(_root.master_mc.options_mc.back_mc);
portBackButton(_root.master_mc.controllers_mc.back_mc);"""),
    after('Shell/Common/Global', 'function backPressed(MC)\n   {',
          """      if(Key.getAscii(0,0,20562) != 0)
      {
         var serial = Key.getAscii(0,0,20564);
         if(_root.portLastBack == serial) { return; }
         _root.portLastBack = serial;
         fscommand("portTouchLog","OPTIONS_BACK_CALLBACK " + MC._name);
      }""")]

# Identify the active popup from its content when several movies were preloaded.
for movie, cls, signature, field in [
    ('danielle_dialog.GFX', 'Component/Dialog', 'setContents(label, content)', 'label'),
    ('danielle_dialog_ingame.gfx', 'Component/Dialog_InGame',
     'setContents(label, content, isRepair, durability)', 'label'),
    ('danielle_tutorial_card.gfx', 'Menus/TutorialCard', 'tutorialCardOpen(Subject, Image, Body)', 'Subject'),
    ('danielle_note.gfx', 'Menus/TranscribeNote', 'transcribeNoteOpen(Subject, Text, Image)', 'Subject')]:
    RULES[movie].append(after(cls, 'function ' + signature + '\n   {',
                              '      fscommand("portTouchLog","POPUP_OPEN ' + movie + ' " + ' + field + ');'))


RULES['danielle_PDA.gfx'] += [CLOSE_HINT,
    after('PDA/Tutorial', 'this.promptVisArray.push(isVis);',
          '      promptLoc["prompt" + Place].portLocal = true;'),
    after('PDA/Tutorial', 'function tutorialUpdate(Subject, Image, Body)\n   {',
          '      if(Subject != undefined) { fscommand("portTouchLog","POPUP_OPEN danielle_PDA.gfx " + Subject); }'),
    frame_after('var tut = new code.PDA.Tutorial();', """
function portPromptAction(mc)
{
   if(!tut.tutIsOpen || mc._parent != _root.master_mc.tutorial_mc.prompts_mc ||
      !portCloseHint(mc)) { return false; }
   fscommand("portTouchLog","POPUP_CLOSE PDA tutorialClose");
   tut.closeTutorial();
   return true;
}""")]

# Menu sensors never move the pointer. Only update the camera while the phone owns
# it, and keep retail Mouse.onMouseMove for hardware mouse/pad input.
for movie, movie_rules in RULES.items():
    if TILT in movie_rules:
        sensor_tick = 'portApplyTilt(false);'
        if movie in ('danielle_shell.gfx', 'danielle_pausemenu.gfx', 'danielle_options.gfx',
                     'danielle_savegame.gfx', 'danielle_dialog.GFX'):
            # Keep the physical pointer in stage coordinates. Scaleform inverts the
            # display-list transform for button dispatch, _xmouse and globalToLocal
            # (including the saved original stage point used by options swipes).
            movie_rules.append(frame_after('Mouse.addListener(mouseListener);', """
function portScaleMenu()
{
   var requested = Key.getAscii(0,0,20566);
   var base = _root.portMenuBase;
   if(requested < 50 || requested > 150) { return; }
   if(base == undefined)
   {
      base = {x:_root._x,y:_root._y,sx:_root._xscale,sy:_root._yscale};
      _root.portMenuBase = base;
   }
   // getBounds(_root) removes our current root transform. Include active
   // panels, skipping scroll rows masked by the visible scroll viewport.
   var view = Stage.visibleRect;
   var content = _root.master_mc;
   if(content == undefined) { content = _root; }
   var left = 100000000; var top = 100000000;
   var right = -100000000; var bottom = -100000000;
   for(var name in content)
   {
      var panel = content[name];
      if(typeof(panel) != "movieclip" || panel._parent != content || panel._name != name || !panel._visible || panel._alpha <= 0) { continue; }
      var children = 0;
      for(var key in panel)
      {
         var child = panel[key];
         if(typeof(child) != "movieclip" || child._parent != panel || child._name != key) { continue; }
         children++;
         if(!child._visible || child._alpha <= 0 || (key == "mc_contentHook" && panel.mc_scrollView != undefined)) { continue; }
         var b = child.getBounds(_root);
         if(b.xMax <= b.xMin || b.yMax <= b.yMin) { continue; }
         left = Math.min(left,b.xMin); right = Math.max(right,b.xMax);
         top = Math.min(top,b.yMin); bottom = Math.max(bottom,b.yMax);
      }
      if(!children)
      {
         var b = panel.getBounds(_root);
         if(b.xMax <= b.xMin || b.yMax <= b.yMin) { continue; }
         left = Math.min(left,b.xMin); right = Math.max(right,b.xMax);
         top = Math.min(top,b.yMin); bottom = Math.max(bottom,b.yMax);
      }
   }
   var fit = 100;
   if(right > left && view.width > 0 && view.height > 0)
   {
      left = base.x + left * base.sx / 100;
      right = base.x + right * base.sx / 100;
      top = base.y + top * base.sy / 100;
      bottom = base.y + bottom * base.sy / 100;
      fit = 150;
      if(left < 960) { fit = Math.min(fit,100 * (960 - view.x) / (960 - left)); }
      if(right > 960) { fit = Math.min(fit,100 * (view.right - 960) / (right - 960)); }
      if(top < 540) { fit = Math.min(fit,100 * (540 - view.y) / (540 - top)); }
      if(bottom > 540) { fit = Math.min(fit,100 * (view.bottom - 540) / (bottom - 540)); }
      fit = Math.max(100,Math.floor(fit));
   }
   var percent = Math.min(requested,fit);
   if(base.requested != requested || base.fit != fit)
   {
      fscommand("portUIScale",[requested,fit,percent,Stage.scaleMode,view.x,view.y,view.width,view.height,
                                Math.round(left),Math.round(top),Math.round(right),Math.round(bottom),_root._url]);
      base.requested = requested;
      base.fit = fit;
   }
   if(base.percent == percent) { return; }
   base.percent = percent;
   var ratio = percent / 100;
   _root._xscale = base.sx * ratio;
   _root._yscale = base.sy * ratio;
   _root._x = base.x * ratio + 960 * (1 - ratio);
   _root._y = base.y * ratio + 540 * (1 - ratio);
}
portScaleMenu();
"""))
            sensor_tick = 'portScaleMenu(); ' + sensor_tick
        movie_rules.append(frame_after('Mouse.addListener(mouseListener);', """
function portApplyTilt(force)
{
   var phone = Key.getAscii(0,0,20571);
   var xy = phone ? Key.getAscii(0,0,20565) : 0;
   if(!force && mouseListener.portXY === xy) { return; }
   mouseListener.portXY = xy;
   if(xy != 0)
   {
      camera.rotateOffset(((xy & 2047) - 1024) / 1000,((xy >> 11) - 1024) / 1000);
   }
   else if(force || phone) { camera.rotateOffset(0,0); }
   else { camera.rotateOffset((_root._xmouse - 960) / 960,(_root._ymouse - 540) / 540); }
}
var portSensorTick = _root.createEmptyMovieClip("portSensorTick",_root.getNextHighestDepth());
portSensorTick.onEnterFrame = function() { %s };
""" % sensor_tick))

RULES.setdefault('danielle_loading.gfx', []).append(after(
    'Misc/Loading', 'function loadingStart()\n   {', '      fscommand("portLoad","");'))
RULES['danielle_loading.gfx'].append(after(
    'Misc/Loading', 'function loadingStop()\n   {', '      fscommand("portLoadEnd","");'))

hud = RULES.setdefault('danielle_hud.gfx', [])
hud.append(frame_after('_global.gfxExtensions = true;', """
var portSeen = [];
var portEpoch = -1;
var portSnapshotAt = -1;
function portCaps(source, bits)
{
   var epoch = Key.getAscii(0,0,20567);
   if(portEpoch != epoch) { portSeen = []; portEpoch = epoch; }
   if(portSeen[source] === bits) { return; }
   var packed = 1024 * source + bits;
   if(Key.getAscii(0,0,32768 + packed) == 1) { portSeen[source] = bits; }
   else { fscommand("portCaps",String(packed)); }
}
function portEquipment(source, items)
{
   var mask = 0;
   for(var i = 0; i < items.length; i++)
   {
      var item = items[i];
      if(source == 0 && item != undefined) { mask |= 8; if(item[3]) { mask |= 1; } }
      if(source == 9 && item[1] == 1 && item[6]) { mask |= 2; }
      if(source == 9 && item[1] == 2) { mask |= 8; if(item[5]) { mask |= 1; } }
      if(source == 3 && item[0] && item[1]) { mask |= 2; }
      if(source == 5 && item[0] == 1 && item[3]) { mask |= 2; }
      if(source == 5 && item[0] == 2 && item[6]) { mask |= 8; if(item[4]) { mask |= 1; } }
   }
   portCaps(source,mask);
}
function portReticle(which)
{
   var armed = {wrench:1,pistol:1,shotgun:1,laser:1,goo:1,disc:1,stungun:1,toygun:1,grenade:1,grenadecharge:1};
   portCaps(2,armed[which] ? 9 : (portFirePrompt ? 1 : 0));
}
function portPrimaryPrompt(text)
{
   var key = String(text).toLowerCase();
   return key.indexOf("[mouse1]") >= 0 || key.indexOf("[lmb]") >= 0 || key.indexOf("[лкм]") >= 0;
}
function portConsumableBit(clip,bit)
{
   var quantity = clip.quantity_txt.text;
   return clip._visible && quantity.charAt(0) == "x" && Number(quantity.substr(1)) > 0 ? bit : 0;
}
// Report changes immediately. The heartbeat expires if a modal suspends the HUD.
function portTouchContext()
{
   var active = safe._visible && safe._alpha > 0 && !util.isPaused && !pdaIsOpen;
   var tutorial = active && (tut.isTutOpen || tut.isHintOpen || tut.isPromptOpen);
   var firePrompt = tutorial && ((tut.isTutOpen && portControlsFire) || (tut.isHintOpen && portHintFire) ||
                                 (tut.isPromptOpen && portTutorialFire));
   if(firePrompt != portFirePrompt) { portFirePrompt = firePrompt; portReticle(ret.currentReticle); }
   var hand = ret.currentInteract;
   var examine = hand == "examine";
   var repair = false;
   if(active && tut.isTutOpen)
   {
      var help = safe.quadrant_W.tutorial.inner_mc.help_txt.text;
      if(help !== portHelp)
      {
         portHelp = help;
         var hint = String(help).toLowerCase();
         var keys = hint.split(" ").join("");
         portExamineHint = hint.indexOf("examine") >= 0 || hint.indexOf("осмотреть") >= 0;
         portTerminalHint = (keys.indexOf("[mouse2]") >= 0 || keys.indexOf("[mouse3]") >= 0) &&
                            (keys.indexOf("[mouse]") >= 0 || hint.indexOf("look") >= 0 || hint.indexOf("обзор") >= 0);
      }
      examine = examine || portExamineHint;
   }
   var terminal = active && tut.isTutOpen && portTerminalHint;
   if(active && action.isOpen && safe.quadrant_C.interact._visible)
   {
      for(var i = 0; i < action.promptArray.length; i += action.ParamLength)
      {
         var key = String(action.promptArray[i + action.iPrompt]).toLowerCase();
         while(key.charAt(0) == " ") { key = key.substr(1); }
         while(key.charAt(key.length - 1) == " ") { key = key.substr(0,key.length - 1); }
         if(key.charAt(0) == "[" && key.charAt(key.length - 1) == "]")
         {
            key = key.substr(1,key.length - 2);
            while(key.charAt(0) == " ") { key = key.substr(1); }
            while(key.charAt(key.length - 1) == " ") { key = key.substr(0,key.length - 1); }
         }
         if(action.promptArray[i + action.iEnabled])
         {
            if(key == "z") { examine = true; }
            if(key == "g") { repair = true; }
         }
      }
   }
   var use = hand == "interact" || hand == "carry" || hand == "pickup" ||
             (action.isOpen && safe.quadrant_C.interact._visible);
   var state = (active ? (examine ? 2 : use ? 1 : 0) : 0) | (tutorial ? 4 : 0) | (zg.isOpen ? 8 : 0) | (terminal ? 16 : 0) |
               (active && action.isOpen && safe.quadrant_C.interact._visible && repair ? 32 : 0);
   var now = getTimer();
   if(state != portLastContext || now < portContextAt || (state && now - portContextAt > 200))
   {
      portContextAt = now;
      portLastContext = state;
      fscommand("portTouchContext",String(state));
   }
}
function portScaleHUD()
{
   var now = getTimer();
   if(weap != undefined && (portSnapshotAt < 0 || now < portSnapshotAt || now - portSnapshotAt >= 500))
   {
      portSnapshotAt = now;
      portEquipment(0,weap.weaponArray);
      portEquipment(3,psi.abilityArray);
      portEquipment(5,spiral.itemArray);
      portEquipment(9,favPC.itemArray);
      var reserve = safe.quadrant_SE.ammo_mc.inner_mc.inv_txt.text;
      var reload = reserve == undefined ? portAmmoReload : reserve.charAt(0) == "/";
      portCaps(1,ammo.isOpen ? (reload ? 13 : 9) : 0);
      portReticle(ret.currentReticle);
      portCaps(6,light.isOpen ? 32 : 0);
      var prompts = safe.wheel_mc.prompts_mc;
      if(prompts != undefined)
      {
         portCaps(8,portConsumableBit(prompts.medkit_mc,64) | portConsumableBit(prompts.hypo_mc,128) |
                    portConsumableBit(prompts.food_mc,256) | portConsumableBit(prompts.suit_mc,512));
      }
   }
   var percent = Key.getAscii(0,0,20566);
   if(portBaseScale == undefined || portAppliedScale == percent) { return; }
   portAppliedScale = percent;
   var scale = Math.max(1,portBaseScale * percent / 100);
   scalePercent = scale;
   inverseScale = 100 / scale;
   sf.resizeWidgets(scale);
   fscommand("portTouchLog","HUD_SCALE percent=" + percent);
}
function portFinishWeaponCycle()
{
   if(!portCycleCheck || (!spiral.isOpen && !favPC.isOpen)) { return; }
   portCycleCheck = false;
   var request = Key.getAscii(0,0,20573);
   if(!request) { return; }
   var dir = request == 1 ? 1 : -1;
   var radial = spiral.isOpen;
   var items = radial ? spiral.itemArray : favPC.itemArray;
   var count = radial ? items.length : 10;
   var first = radial ? 0 : 1;
   var base = dir > 0 ? -1 : 0;
   for(var i = 0; i < count; i++)
   {
      var entry = items[first + i];
      if((radial ? entry[0] : entry[1]) == 2 && (radial ? entry[4] : entry[5])) { base = i; break; }
   }
   for(var step = 1; step <= count; step++)
   {
      var slot = first + (base + count + dir * step) % count;
      var item = items[slot];
      if((radial ? item[0] : item[1]) == 2 && (!radial || item[6]))
      {
         fscommand("portTouchLog","WEAPON_CYCLE dir=" + dir + " slot=" + slot + " icon=" + (radial ? item[2] : item[3]));
         if(radial) { spiral.updateWheel(slot,dir); }
         else { favPC.portHighlight = slot; }
         fscommand("portFinishCycle",radial ? String(dir * (slot + 1)) : "select");
         return;
      }
   }
   fscommand("portFinishCycle","cancel");
}
function portItemBounds(i, mc, available)
{
   var rect = "";
   if(available && mc._visible && p_gameWidth > 0 && p_gameHeight > 0)
   {
      var b = mc.getBounds(_root);
      rect = Math.round(1000000 * (0.5 + (b.xMin - 960) / p_gameWidth)) + "," +
             Math.round(1000000 * (0.5 + (b.yMin - 540) / p_gameHeight)) + "," +
             Math.round(1000000 * (0.5 + (b.xMax - 960) / p_gameWidth)) + "," +
             Math.round(1000000 * (0.5 + (b.yMax - 540) / p_gameHeight));
   }
   if(portItemRects[i] != rect)
   {
      portItemRects[i] = rect;
      fscommand("portWheelItem",i + "," + (rect == "" ? "0,0,0,0" : rect));
   }
}
function portQuickItems()
{
   if(spiral.isOpen || favPC.isOpen)
   {
      var point = Key.getAscii(0,0,20580);
      if(point > 0)
      {
         var best = -1;
         if(point >= 16777217 && spiral.isOpen)
         {
            var direction = point - 16777217;
            var degrees = direction & 511;
            if(degrees < 360) { spiral.analogWheel(degrees); }
            if(direction < 512) { return; }
            best = spiral.selectedIndex;
         }
         else
         {
            point--;
            var x = 960 + ((point & 4095) / 4095 - 0.5) * p_gameWidth;
            var y = 540 + ((point >> 12) / 4095 - 0.5) * p_gameHeight;
            var nearest = 1e20;
            for(var i = 0; spiral.isOpen && i < spiral.visibleSegments; i++)
            {
               var slot = spiral.buttonArray[i];
               var item = spiral.itemArray[slot];
               var mc = safe.wheel_mc.inner_mc.buttons["wheel" + i];
               if(!mc._visible || !item || !(item[0] == 2 ? item[6] : item[3])) { continue; }
               var b = mc.inner_mc.hl_mc.getBounds(_root);
               if(x < b.xMin || x > b.xMax || y < b.yMin || y > b.yMax) { continue; }
               var icon = mc.inner_mc.imageHolder_mc.getBounds(_root);
               var dx = x - (icon.xMin + icon.xMax) / 2;
               var dy = y - (icon.yMin + icon.yMax) / 2;
               var distance = dx * dx + dy * dy;
               if(distance < nearest) { nearest = distance; best = slot; }
            }
         }
         if(best >= 0)
         {
            if(best != spiral.selectedIndex) { spiral.updateWheel(best,best > spiral.selectedIndex ? 1 : -1); }
            fscommand("portTouchLog","WHEEL_SELECT slot=" + best);
         }
         fscommand("portFinishCycle",best >= 0 ? "slot=" + best : "cancel");
         return;
      }
      var confirm = Key.getAscii(0,0,20574);
      if(confirm == 3 && spiral.isOpen) { return; }
      if(confirm == 4 && favPC.isOpen) { favPC.quickSelectClose(); return; }
      if(confirm == 2 && spiral.isOpen) { fscommand("spiralWheelSelect",spiral.selectedIndex); return; }
      if(confirm == 1 && favPC.isOpen)
      {
         var slot = favPC.portHighlight;
         if(slot >= 1 && slot <= 10 && favPC.itemArray[slot][1] > 0)
         {
            favPC.btnNum = slot;
            favPC.itemSelect();
         }
         else { fscommand("portKey","escape"); }
         return;
      }
   }
   if(spiral.isOpen)
   {
      var prompts = safe.wheel_mc.prompts_mc;
      portItemBounds(11,prompts.medkit_mc,spiralPrompts.isOpen);
      portItemBounds(12,prompts.hypo_mc,spiralPrompts.isOpen);
      portItemBounds(13,prompts.food_mc,spiralPrompts.isOpen);
      portItemBounds(14,prompts.suit_mc,spiralPrompts.isOpen);
   }
   if(!favPC.isOpen) { return; }
   var tap = Key.getAscii(0,0,20572);
   if(tap > 0 && favPC.itemArray[tap][1] == 3 && favPC.itemArray[tap][5] > 0)
   {
      favPC.btnNum = tap;
      favPC.itemSelect();
      return;
   }
   for(var i = 1; i <= 10; i++)
   {
      portItemBounds(i,favPC.returnMC(i),favPC.itemArray[i][1] == 3 && favPC.itemArray[i][5] > 0);
   }
}
var portHudTick = _root.createEmptyMovieClip("portHudTick",_root.getNextHighestDepth());
portHudTick.onEnterFrame = function() { portTouchContext(); portScaleHUD(); portFinishWeaponCycle(); portQuickItems(); };
"""))
hud.append(after('HUD/Common/SafeFrame', 'this.resizeWidgets(_loc8_);', """
      _root.portBaseScale = _loc8_;
      _root.portAppliedScale = undefined;
      _root.portScaleHUD();"""))
for cls, source, array, anchors in [
    ('Weapons', 0, 'weaponArray', ['this.weaponArray = [];',
     'this.weaponArray.push(new Array(ID,Icon,Name,isEquipped,Ammo,Durability,Width,Height));',
     'this.weaponArray[this.returnIndex(ID)] = new Array(ID,Icon,Name,isEquipped,Ammo,Durability,Width,Height);']),
    ('QuickSelectPC', 9, 'itemArray', ['this.itemArray = [];',
     'this.itemArray[Index] = new Array(Index,0);',
     'this.itemArray[Index] = new Array(Index,1,ID,Icon,Name,Cost,Enabled,Active,Cooldown);',
     'this.itemArray[Index] = new Array(Index,2,ID,Icon,Name,isEquipped,Ammo,Durability,Width,Height);',
     'this.itemArray[Index] = new Array(Index,3,ID,Icon,Name,Quantity,Width,Height);']),
    ('Abilities', 3, 'abilityArray', ['this.abilityArray = new Array();',
     'this.abilityArray.push([Icon,Enabled,Active,Cooldown]);','this.abilityArray[Index] = [Icon,Enabled,Active,Cooldown];']),
    ('SpiralWheel', 5, 'itemArray', ['this.itemArray = new Array();',
     'this.itemArray.push([1,Index,Icon,Enabled,Active,Cooldown]);', 'this.itemArray[Index] = [1,Index,Icon,Enabled,Active,Cooldown];',
     'this.itemArray.push([2,Index,Icon,true,Equipped,100,Enabled]);', 'this.itemArray[Index] = [2,Index,Icon,true,Equipped,100,Enabled];'])]:
    for anchor in anchors:
        hud.append(after('HUD/' + cls, anchor, f'      _root.portEquipment({source},this.{array});'))

hud.append(after('HUD/QuickSelectPC', '   var btnNum = 0;', '   var portHighlight = 0;'))
for cls, method, body in [
    ('Ammo', 'ammoClose()', '_root.portAmmoReload = false; _root.portCaps(1,0);'),
    ('Ammo', 'ammoOpen()', '_root.portCaps(1,_root.portAmmoReload ? 13 : 9);'),
    ('Ammo', 'ammoUpdate(Clip, Total, isGrenade)',
     '_root.portAmmoReload = !isGrenade; if(this.isOpen) { _root.portCaps(1,isGrenade ? 9 : 13); }'),
    ('Reticles','reticleDisplay(Which)', '_root.portReticle(Which);'),
    ('EquippedPower','setEquippedPower(Icon)', '_root.portCaps(4,Icon ? 2 : 0);'),
    ('Tutorials/_TutorialNotifications','tutorialUpdate(Text)', '_root.portControlsFire = _root.portPrimaryPrompt(Text);'),
    ('Tutorials/_TutorialNotifications','tutorialHint(Text)', '_root.portHintFire = _root.portPrimaryPrompt(Text);'),
    ('Tutorials/_TutorialNotifications','tutorialPrompt(TitleString, BodyString, Icon, promptString)',
     '_root.portTutorialFire = _root.portPrimaryPrompt(BodyString) || _root.portPrimaryPrompt(promptString);'),
    ('Flashlight','flashlightOpen()', '_root.portCaps(6,32);'),
    ('PickUp/_PickUpNotifications', 'pickupPrompt(Text1, Text2, Image)',
     'if(String(Image).toLowerCase() == "psychoscope") { _root.portCaps(7,16); }'),
    ('SpiralWheelPrompts','updatePrompts(MedkitVis, MedkitNum, MedkitString, HypoVis, HypoNum, HypoString, FoodVis, FoodNum, FoodString, FoodIcon, SuitVis, SuitNum, SuitString)', """
      _root.portCaps(8,(MedkitVis && MedkitNum > 0 ? 64 : 0) | (HypoVis && HypoNum > 0 ? 128 : 0) |
                       (FoodVis && FoodNum > 0 ? 256 : 0) | (SuitVis && SuitNum > 0 ? 512 : 0));"""),
    ('QuickSelectPC','quickSelectOpen(Action)', '_root.portCycleCheck = true; _root.portItemRects = []; fscommand("portWheel","1");'),
    ('QuickSelectPC','itemHL(Index, Value, isEnabled)', 'this.portHighlight = isEnabled == false ? 0 : Index;'),
    ('QuickSelectPC','quickSelectClose()', 'this.portHighlight = 0; fscommand("portWheel","0");'),
    ('SpiralWheel','wheelOpen(Index)', '_root.portCycleCheck = true; _root.portItemRects = []; fscommand("portWheel","3");'),
    ('SpiralWheel','wheelClose()', 'fscommand("portWheel","2");')]:
    hud.append(after('HUD/' + cls, 'function ' + method + '\n   {', '      ' + body))

# Keep retail indices stable. The Android row has its own clip and callbacks.
options = RULES['danielle_options.gfx']
options += [
    after('Shell/OptionMenu', '   var m_attributes;', '   var portRow;\n   var portGameplay;'),
    after('Shell/OptionMenu', 'function clearOptions()\n   {', """
      if(this.portRow) { this.portRow.remove(); this.portRow = null; }
      this.portGameplay = false;
      fscommand("portDisplayRow","-1");
      fscommand("portResolutionRow","-1");"""),
    after('Shell/OptionMenu', 'function addOption(index, label, widgetType, pressToChange)\n   {', """
      var key = String(label).toLowerCase();
      var display = 0;
      var ru = Key.getAscii(0,0,20570);
      if(key.indexOf("difficulty") >= 0 || key == "сложность") { this.portGameplay = true; }
      if(key == "@ui_displaymode" || key == "display mode" || key == "режим экрана" || key == "режим отображения")
      {
         fscommand("portDisplayRow",String(index));
         display = 1;
         label = ru ? "Масштаб рендера (перезапуск)" : "Render scale (restart)";
      }
      if(key == "@ui_resolution" || key == "@ui_screenresolution" || key == "@ui_displayresolution" ||
         key == "resolution" || key == "screen resolution" || key == "разрешение" || key == "разрешение экрана")
      {
         fscommand("portResolutionRow",String(index));
         display = 2;
         label = ru ? "Разрешение (перезапуск)" : "Resolution (restart)";
      }"""),
    ("__Packages/code/Shell/OptionMenu.as",
     "_loc2_.update(label,this.m_optionCallback,this.m_optionClick,widgetType,pressToChange);",
     """_loc2_.portDisplay = display;
         if(display)
         {
            _loc2_.update(label,null,function(row) { row.onPressRight(); },"list",false);
         }
         else { _loc2_.update(label,this.m_optionCallback,this.m_optionClick,widgetType,pressToChange); }"""),
    after('Shell/MenuOption', '   var m_index;', '   var portDisplay;'),
    after('Shell/MenuOption', 'function setValue(value, isInit)\n   {',
          '      if(this.portDisplay) { return; }'),
    after('Shell/MenuOption', 'function setDropDown(p_values, p_selectedIndex)\n   {',
          '      if(this.portDisplay) { return; }'),
    after('Shell/ListOptionWidget', '   var m_rightMC;', """
   function portDisplayStep(step)
   {
      var option = this.m_owner.portDisplay;
      if(!option) { return false; }
      if(option == 1)
      {
         var scale = Key.getAscii(0,0,step == 0 ? 20568 : (step < 0 ? 20575 : 20576));
         this.setValue(scale + "%");
      }
      else
      {
         var height = Key.getAscii(0,0,step == 0 ? 20569 : (step < 0 ? 20577 : 20578));
         var surface = Key.getAscii(0,0,20579);
         var panelW = surface >>> 16;
         var panelH = surface & 65535;
         var outputH = height > 0 ? height : panelH;
         var outputW = height > 0 ? (Math.round(panelW * height / panelH) & ~1) : panelW;
         this.setValue(panelH ? (outputW + " x " + outputH) : (height ? height + "p" : "Auto"));
      }
      if(step != 0) { code.Shell.Common.SoundManager.playSound(step < 0 ? code.Shell.Common.SoundManager.NavLeft : code.Shell.Common.SoundManager.NavRight); }
      return true;
   }"""),
    after('Shell/ListOptionWidget', 'function onPressLeft()\n   {',
          '      if(this.portDisplayStep(-1)) { return; }'),
    after('Shell/ListOptionWidget', 'function onPressRight()\n   {',
          '      if(this.portDisplayStep(1)) { return; }'),
    after('Shell/OptionMenu', 'function formatOptions()\n   {', """
      if(this.portRow) { this.portRow.remove(); this.portRow = null; }
      if(this.portGameplay || (this.m_selectedTab != null && this.m_selectedTab == this.m_tabList[0] &&
         this.m_selectedSubTab != null && this.m_selectedSubTab == this.m_subtabList[0]))
      {
         var clip = this.m_contentHookMC.attachMovie("DebugOption","portSettingsRow",this.m_contentHookMC.getNextHighestDepth());
         this.portRow = new code.Shell.MenuOption(-1);
         this.portRow.init(clip);
         var title = Key.getAscii(0,0,20570) ? "Настройки порта" : "Port settings";
         this.portRow.update(title,null,function() { fscommand("portSettings",""); },"command",false);
         this.portRow.setPosition(0,0);
         this.portRow.setVisible(true);

      }"""),
    ("__Packages/code/Shell/OptionMenu.as", "_loc2_.setPosition(0,_loc4_);",
     "if(_loc2_.portDisplay) { _loc2_.getWidget().portDisplayStep(0); }\n"
     "            _loc2_.setPosition(0,_loc4_ + (this.portRow ? 67.5 : 0));"),
    after('Shell/OptionMenu','function enableBtns(Value)\n   {',
          '      if(this.portRow) { this.portRow.enabled(Value); }'),
]

# A real pointer movie takes priority over a still-visible HUD tutorial.
RULES['danielle_pausemenu.gfx'] += [
    after('Shell/PauseMenu', 'function openPage()\n   {',
          '      fscommand("portPauseMenu","1|0");'),
    after('Shell/PauseMenu', 'function exitPage()\n   {',
          '      fscommand("portPauseMenu","0|0");')]
# Separate leases prevent a hidden preloaded menu from clearing another movie.
# Save/load and options replace the pause page without displaying a pad cursor.
RULES['danielle_options.gfx'] += [
    after('Shell/OptionMenu', 'function openPage()\n   {',
          '      _root.portOptionsOpen = true; fscommand("portPauseMenu","1|2");'),
    after('Shell/OptionMenu', 'function exitPage()\n   {',
          '      _root.portOptionsOpen = false; fscommand("portPauseMenu","0|2");')]
RULES['danielle_savegame.gfx'] += [
    frame_after('function openPage()\n{', '   fscommand("portPauseMenu","1|1");'),
    frame_after('function exitPage()\n{', '   fscommand("portPauseMenu","0|1");')]
RULES['danielle_tutoriallist.gfx'] += [
    after('Shell/TutorialList', 'function openPage()\n   {',
          '      fscommand("portPauseMenu","1|5");'),
    after('Shell/TutorialList', 'function exitPage()\n   {',
          '      fscommand("portPauseMenu","0|5");')]
for source, movie, active in (
        (0, 'danielle_pausemenu.gfx', '_root.pause.isOpenBool'),
        (1, 'danielle_savegame.gfx', '_root.currentPage.isOpenBool'),
        (2, 'danielle_options.gfx', '_root.portOptionsOpen'),
        (5, 'danielle_tutoriallist.gfx', '_root.list.isOpenBool')):
    visibility = 'var visible = ACTIVE && code.HUD.Common.PromptFormat.portShown(_root.master_mc);'
    if source == 5:
        visibility = """var visible = false;
   var clip = _root.master_mc;
   while(ACTIVE && !visible && clip != undefined && clip != null)
   {
      if(!clip._visible || clip._alpha <= 0) { break; }
      if(clip == _root) { visible = true; break; }
      clip = clip._parent;
   }"""
    RULES[movie].append(frame_after('_global.gfxExtensions = true;', '''
var portPauseTick = _root.createEmptyMovieClip("portPauseTick",_root.getNextHighestDepth());
portPauseTick.onUnload = function() { fscommand("portPauseMenu","0|SOURCE"); };
portPauseTick.onEnterFrame = function()
{
   VISIBILITY
   fscommand("portPauseMenu",(visible ? "1|" : "0|") + SOURCE);
};'''.replace('VISIBILITY', visibility).replace('SOURCE', str(source)).replace('ACTIVE', active)))

# A card advances independently of its hidden/suspended parent list. Keep ownership
# until its one-second close tween finishes, using a card-specific completion hook.
RULES.setdefault('danielle_tutorial_card.gfx', []).extend([
    after('Menus/TutorialCard', 'fscommand("TutorialOpen",true);',
          '      _root.portTutorialCardActive = true; fscommand("portTutorialCardLease","1");'),
    ('__Packages/code/Menus/TutorialCard.as', 'fscommand("closeCompleted");',
     '_root.portTutorialCardActive = false; fscommand("portTutorialCardClosed","");\n'
     '      fscommand("closeCompleted");'),
    frame_after('_global.gfxExtensions = true;', '''
var portTutorialCardTick = _root.createEmptyMovieClip("portTutorialCardTick",_root.getNextHighestDepth());
portTutorialCardTick.onUnload = function()
{
   _root.portTutorialCardActive = false;
   fscommand("portTutorialCardUnload","");
};
portTutorialCardTick.onEnterFrame = function()
{
   var visible = _root.portTutorialCardActive == true;
   var clip = _root.master_mc.card_mc;
   while(visible && clip != undefined && clip != null)
   {
      if(!clip._visible || (clip != _root.master_mc.card_mc && clip._alpha <= 0)) { visible = false; break; }
      if(clip == _root) { break; }
      clip = clip._parent;
   }
   if(clip != _root) { visible = false; }
   fscommand("portTutorialCardLease",visible ? "1" : "0");
};''')])
for movie in ('danielle_pausemenu.gfx', 'danielle_options.gfx', 'danielle_dialog.GFX',
              'danielle_keypad.gfx', 'danielle_workstation_v2.gfx', 'danielle_workstation_simlabs.gfx'):
    RULES.setdefault(movie, []).append(frame_after('_global.gfxExtensions = true;',
                                                   'fscommand("portPointerMenu","");'))

for movie, cls, method, condition in [
    ('danielle_dialog.GFX','Component/Dialog','setContents(label, content)','true'),
    ('danielle_dialog_ingame.gfx','Component/Dialog_InGame','setContents(label, content, isRepair, durability)','true'),
    ('danielle_keypad.gfx','WorldUI/KeyPad','keypadInteractState(Value)','Value')]:
    RULES[movie].append(after(cls, 'function ' + method + '\n   {',
                              '      if(' + condition + ') { fscommand("portPointerMenu",""); }'))

RULES['danielle_PDA.gfx'] += [
    after('PDA/Common/ContextMenu', 'function onMouseDown(button, targetPath, mouseIdx, x, y, dblClick)\n   {',
          '      if(getTimer() - this.portOpenedAt < 400) { fscommand("portTouchLog","CONTEXT_GUARD"); return; }')]


# Ending choice: leased touch overlay and direct commands through Key.getAscii.
CHOICE_INIT = """
      var owner = this;
      owner.portId = Key.getAscii(0,0,20586);
      owner.portLoc = typeof code == "undefined" ? Loc : code.Menus.EndGameChoice.Loc;
      owner.portLeftTXT = typeof code == "undefined" ? leftTXT : code.Menus.EndGameChoice.leftTXT;
      owner.portRightTXT = typeof code == "undefined" ? rightTXT : code.Menus.EndGameChoice.rightTXT;
      leftMC.onPress = function() { if(owner.pageEnabled) { owner.HLLeft(); owner.btnSelect(); } };
      rightMC.onPress = function() { if(owner.pageEnabled) { owner.HLRight(); owner.btnSelect(); } };
      var tick = _root.createEmptyMovieClip("portChoiceTick",_root.getNextHighestDepth());
      tick.onEnterFrame = function()
      {
         var location = owner.portLoc;
         if(!owner.pageEnabled || !location._visible || location._alpha <= 0) { return; }
         var ancestor = location;
         while(ancestor != undefined) {
            if(ancestor._visible == false || ancestor._alpha <= 0) { return; }
            ancestor = ancestor._parent;
         }
         var command = Key.getAscii(0,0,owner.portId ? 1048576 + owner.portId * 4 + 1 : 20585);
         if(command == 1 || command == 3) { owner.HLLeft(); }
         if(command == 2 || command == 4) { owner.HLRight(); }
         if(command == 3 || command == 4) { owner.btnSelect(); }
         if(owner.pageEnabled && (owner.portChoiceAt == undefined || getTimer() - owner.portChoiceAt >= 200))
         {
            owner.portChoiceAt = getTimer();
            var leftLabel = owner.portLeftTXT.text;
            var rightLabel = owner.portRightTXT.text;
            fscommand("portChoice","1|endgame|2|" + escape(leftLabel) + "|" + escape(rightLabel) + (owner.portId ? "|0|src=0|id=" + owner.portId : ""));
         }
      };
"""
RULES['danielle_endgame.gfx'] += [
    after('Menus/EndGameChoice', 'function EndGameChoice()\n   {', CHOICE_INIT),
    after('Menus/EndGameChoice', 'this.pageEnabled = true;',
          '      if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586); this.portChoiceAt = undefined;'),
    after('Menus/EndGameChoice', 'function exitPage()\n   {', '      fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : ""));'),
    after('Menus/EndGameChoice', 'fscommand("choiceOutput",_loc3_);', '         fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : ""));'),
    after('Menus/EndGameChoice', 'function onMouseDown(button, targetPath, mouseIdx, x, y, dblClick)\n   {',
          '      if(Key.getAscii(0,0,20562) != 0) { return; }'),
]

DIALOG_CHOICE_METHODS = """
   var portSource;
   var portId;
   var portLabels;
   var portShown;
   var portChoiceAt;
   var portReported;
   function portChoiceReport()
   {
      var visible = this.portShown && this.m_baseMC != undefined;
      var ancestor = this.m_baseMC;
      while(ancestor != undefined) {
         if(ancestor._visible == false || ancestor._alpha <= 0) { visible = false; }
         ancestor = ancestor._parent;
      }
      // Retail buttons must receive pointer taps even when a pad hides the cursor.
      fscommand("portPauseMenu",(visible && this.m_layoutHookMC._visible != false ? "1|" : "0|") + (this.portSource + 2));
      var ready = visible && this.portLabels.length > 0 && this.m_layoutHookMC._visible == false;
      for(var i = 0; i < this.portLabels.length; i++) {
         var label = this.portLabels[i];
         if(typeof label != "string" || label.split(" ").join("") == "" || label.charAt(0) == "@") { ready = false; }
      }
      if(!ready)
      {
         if(this.portReported) {
            fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : ""));
            if(this.portId) { this.portId = Key.getAscii(0,0,20586); }
         }
         this.portReported = false; this.portChoiceAt = undefined;
         return false;
      }
      if(this.portReported && getTimer() - this.portChoiceAt < 200) { return true; }
      var report = "1|dialog|" + this.portLabels.length;
      for(var i = 0; i < this.portLabels.length; i++) { report += "|" + escape(this.portLabels[i]); }
      report += "|1";
      if(this.portId) { report += "|src=" + this.portSource + "|id=" + this.portId; }
      fscommand("portChoice",report);
      this.portChoiceAt = getTimer(); this.portReported = true;
      return true;
   }
   function portChoiceTick()
   {
      if(!this.portChoiceReport()) { return; }
      var command = Key.getAscii(0,0,this.portId ? 1048576 + this.portId * 4 + 2 : 20585);
      var n = this.portLabels.length;
      if(command == n * 2 + 1) { this.pressEnter(); }
      if(command > 0 && command <= n * 2)
      {
         var index = (command - 1) % n;
         this.RollOutLast(); this.currentIndex = index; this.RollOverNew();
         if(command > n) { this.onButtonPress(String(index)); }
      }
   }
"""
for movie, suffix in [('danielle_dialog.GFX', ''), ('danielle_dialog_ingame.gfx', '_InGame')]:
    cls = 'Component/Dialog' + suffix
    RULES[movie] += [
        after(cls, '   var m_baseMC;', DIALOG_CHOICE_METHODS),
        after(cls, 'function Dialog' + suffix + '()\n   {', '      this.portSource = ' + ('2' if suffix else '1') + '; this.portLabels = new Array(); this.portShown = false;'),
        after(cls, 'function init(mc)\n   {', """      var owner = this;
      var tick = _root.createEmptyMovieClip("portChoiceTick",_root.getNextHighestDepth());
      tick.onEnterFrame = function() { owner.portChoiceTick(); };
      tick.onUnload = function() {
         owner.portShown = false;
         fscommand("portPauseMenu","0|" + (owner.portSource + 2));
         fscommand("portChoice","0|" + (owner.portId ? "id=" + owner.portId : ""));
      };"""),
        after(cls, '_loc4_.setLabel(label);', '         this.portLabels.push(_loc4_.m_label.text_txt.text); if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586); this.portReported = false; this.portShown = true; this.portChoiceReport();'),
        after(cls, 'function clearButtons()\n   {', '      fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : "")); this.portLabels = new Array(); if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586);'),
        after(cls, 'function onShow()\n   {', '      this.portShown = true; if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586); this.portReported = false; this.portChoiceReport();'),
        after(cls, 'function format(animate)\n   {', '      this.portShown = true; if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586); this.portReported = false; this.portChoiceReport();'),
        after(cls, 'function animateOff()\n   {', '      this.portShown = false; fscommand("portPauseMenu","0|" + (this.portSource + 2)); fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : ""));'),
        after(cls, 'function onHide()\n   {', '      this.portShown = false; fscommand("portPauseMenu","0|" + (this.portSource + 2)); fscommand("portChoice","0|" + (this.portId ? "id=" + this.portId : ""));'),
    ]

for movie, suffix in [('danielle_dialog.GFX', ''), ('danielle_dialog_ingame.gfx', '_InGame')]:
    RULES[movie].append(('__Packages/code/Component/Dialog' + suffix + '.as',
        'this.m_layoutHookMC._visible = false;', 'this.m_layoutHookMC._visible = true;'))
    RULES[movie].append(('__Packages/code/Component/Dialog' + suffix + '.as',
        'this.m_inputHookMC._visible = true;', 'this.m_inputHookMC._visible = false;'))

RULES['danielle_endgame.gfx'].append(after('Menus/EndGameChoice',
    'function setOptions(leftText, rightText)\n   {',
    '      if(this.portId) { fscommand("portChoice","0|id=" + this.portId); } this.portId = Key.getAscii(0,0,20586); this.portChoiceAt = undefined;'))

# Both retail HUD editions share Interact.mashPromptOpen/Close. There is no
# progress argument on this prompt (holdMeterUpdate belongs to hold interactions).
# The retail escape prompt requests attack1: base 0x18157BDC0/actions+0x128,
# Whiplash 0x1816A6840/actions+0x120. Report semantics, not an ambiguous key glyph.
QTE_HUD = '''function portQteTick()
{
   var shown = safe._visible && safe._alpha > 0 && !util.isPaused && !pdaIsOpen &&
               action.mashIsOpen && safe.quadrant_C.mash_mc._visible && portQtePlatform != undefined;
   var now = getTimer();
   if(shown)
   {
      safe.quadrant_C.mash_mc._alpha = Key.getAscii(0,0,20590) ? 0 : 100;
   }
   else { safe.quadrant_C.mash_mc._alpha = 100; }
   if(shown != portQteShown || now < portQteAt || now - portQteAt >= 200)
   {
      portQteShown = shown; portQteAt = now;
      fscommand("portQte",shown ? "1|" + portQteAction + "|" + portQteToken + "|-1" : "0");
   }
}
function portSpecialPrompt(key)
{
   var code = Key.getAscii(0,0,20593);
   var compact = key.split(" ").join("");
   if(compact == "leftshift") { compact = "lshift"; }
   if(compact == "rightshift") { compact = "rshift"; }
   if(compact == "leftctrl") { compact = "lctrl"; }
   if(compact == "rightctrl") { compact = "rctrl"; }
   if(compact == "leftalt") { compact = "lalt"; }
   if(compact == "rightalt") { compact = "ralt"; }
   if(code > 0 && code < 256 && compact == String.fromCharCode(code).toLowerCase()) { return true; }
   var names = {k315:"lshift",k316:"rshift",k369:"lctrl",k370:"rctrl",k313:"lalt",k314:"ralt",
                k387:"f1",k388:"f2",k389:"f3",k390:"f4",k391:"f5",k392:"f6",
                k393:"f7",k394:"f8",k395:"f9",k396:"f10",k397:"f11",k398:"f12"};
   if(code >= 256 && compact == names["k" + code]) { return true; }
   if(code > 1024 && compact == (code == 1029 ? "mwheel_up" : code == 1030 ? "mwheel_down" : code == 1028 ? "mouse3" : "mouse" + (code - 1024))) { return true; }
   var pad = Key.getAscii(0,0,20594);
   var xbox = {k96:"xi_a",k97:"xi_b",k99:"xi_x",k100:"xi_y",k107:"xi_thumbr"};
   var ps = {k96:"pad_cross",k97:"pad_circle",k99:"pad_square",k100:"pad_triangle",k107:"pad_r3"};
   return compact == xbox["k" + pad] || compact == ps["k" + pad];
}
'''
RULES['danielle_hud.gfx'] += [
    after('HUD/Interact', 'function mashPromptOpen(platform, KeyString)\n   {\n      this.mashIsOpen = true;',
          '      eval("_root").portQtePlatform = platform; eval("_root").portQteAction = "attack1"; eval("_root").portQteToken = KeyString == undefined ? "" : KeyString; eval("_root").portQteAt = -1000;'),
    after('HUD/Interact', 'function mashPromptClose()\n   {',
          '      eval("_root").portQtePlatform = undefined; eval("_root").portQteShown = false; fscommand("portQte","0");'),
    ('frame_1/DoAction.as', 'portHudTick.onEnterFrame = function() { portTouchContext();',
     QTE_HUD + '\nportHudTick.onEnterFrame = function() { portQteTick(); portTouchContext();'),
    ('frame_1/DoAction.as', 'if(key == "g") { repair = true; }',
     'if(portSpecialPrompt(key)) { repair = true; }'),
]
