"""Whiplash deltas over the shared touch rules; retail AS2 stays in build/."""
import re
from gfx_rules import RULES, PROMPT_OLD, PROMPT_NEW

PROMPT8= PROMPT_OLD.replace('isEnabled)', 'isEnabled, ID)')
NATIVE_PROMPT=('MC.portKey = isVis && isEnabled ? Icon : "";',
               'MC.portKey = isVis && isEnabled && ID == undefined ? Icon : "";')


def rules(exports):
    result={}
    omitted=[]
    for movie,base_rules in RULES.items():
        adapted=[]
        for index,(path,old,new) in enumerate(base_rules):
            source=exports/movie[:-4]/'scripts'/path
            text=source.read_text(encoding='utf-8') if source.exists() else ''
            if movie=='danielle_shell.gfx' and path.endswith('/MainMenu.as'):
                if 'this.columnNum = 1;' in new and 'function mouseBtnPress(' in old:
                    # The Mooncrash shell has no advertisement column.
                    omitted.append((movie,index,'retail advertisement column absent'))
                    continue
                if 'function portEditionRow(' in new:
                    new=new.replace(' || row[0] == "PurchaseWhiplash"','')
                    new=new.replace('RelaunchWhiplash','RelaunchPrey')
                    new=new.replace('ui_relaunchwhiplash','ui_relaunchprey')
                    new=new.replace('PREY: MOONCRASH','RETURN TO PREY')
                if 'this.portEditionLabel(' in new:
                    old,new=old.replace('_loc5_','_loc4_'),new.replace('_loc5_','_loc4_')
            # Mooncrash removed these two widgets. Equipment still arrives via
            # QuickSelectPC/SpiralWheel, with their original report indices.
            if movie=='danielle_hud.gfx' and path.endswith(('/Weapons.as','/Abilities.as')):
                assert not source.exists()
                omitted.append((movie,index,'retail widget absent'))
                continue
            if old==PROMPT_OLD and PROMPT8 in text:
                old,new=PROMPT8,new.replace(PROMPT_OLD,PROMPT8)
            if movie=='danielle_hud.gfx':
                for before,after in (
                    ('Cost,Enabled,Active,Cooldown);','Cost,Enabled,Active,Cooldown,Rarity);'),
                    ('isEquipped,Ammo,Durability,Width,Height);','isEquipped,Ammo,Durability,Rarity);'),
                    ('Name,Quantity,Width,Height);','Name,Quantity,Rarity);'),
                    ('Equipped,100,Enabled]','Equipped,100,Enabled,Rarity]')):
                    old,new=old.replace(before,after),new.replace(before,after)
                new=new.replace('portEquipment(0,weap.weaponArray);','portEquipment(0,[]);')
                new=new.replace('portEquipment(3,psi.abilityArray);','portEquipment(3,[]);')
            if movie=='danielle_inventory_external.gfx' and index==1:
                old='_loc10_._y = _loc14_;'
                first,tail=new.split('\n',1)
                names={'_loc3_':'_loc4_','_loc15_':'_loc21_','_loc16_':'_loc22_'}
                tail=re.sub(r'_loc\d+_',lambda m:names.get(m[0],m[0]),tail)
                new=old+'\n'+tail
            if movie=='danielle_tutorial_card.gfx' and index==5:
                old,new=old.replace('Image, Body)','Image, Body, pauseHelpVis)'),new.replace('Image, Body)','Image, Body, pauseHelpVis)')
            adapted.append((path,old,new))
        prompt='__Packages/code/HUD/Common/PromptFormat.as'
        file=exports/movie[:-4]/'scripts'/prompt
        if file.exists() and PROMPT8 in file.read_text(encoding='utf-8') and any(p==prompt and o==PROMPT8 for p,o,n in adapted):
            # Preserve Mooncrash's native promptSelect listener. A second key
            # event from the port listener would activate the same button twice.
            adapted.append((prompt,*NATIVE_PROMPT))
        result[movie]=adapted
    for movie in ('danielle_readyroom.gfx','danielle_mtx_store.gfx','danielle_leaderboards.gfx'):
        result[movie]=[
            ('frame_1/DoAction.as','_global.gfxExtensions = true;',
             '_global.gfxExtensions = true;\nfscommand("portPointerMenu","'+movie+'");'),
            ('__Packages/code/HUD/Common/PromptFormat.as',PROMPT8,PROMPT_NEW.replace(PROMPT_OLD,PROMPT8)),
            ('__Packages/code/HUD/Common/PromptFormat.as',*NATIVE_PROMPT)]
    result['danielle_mtx_store.gfx'] += [
        ('__Packages/code/Shell/MTXStore.as','if(button == 1 && dblClick)',
         'if(button == 1 && (dblClick || Key.getAscii(0,0,20562) != 0))'),
        ('__Packages/code/Shell/MTXStore.as','if(this.hoverBtn == this.lastClickBtn)',
         'if(this.hoverBtn == this.lastClickBtn || (Key.getAscii(0,0,20562) != 0 && this.hoverBtn != undefined && this.hoverBtn != null))')]
    return result,omitted
