"""Regressions for edition descriptors and offline archive discovery."""
import sys
import os
import subprocess
import struct
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import direct_calls
from prey_pak import RSA_DER, rsa_key
import prey_pak
import pak_key_recipes
import edition_offsets
from whiplash_gfx_rules import rules as whiplash_rules, PROMPT8, NATIVE_PROMPT
from gfx_rules import RULES, PROMPT_OLD


def test_rsa_key_ignores_instruction_prefix_and_requires_complete_der(tmp_path):
    modulus = bytes([0xBB]) + bytes(range(1, 128))
    complete = RSA_DER + modulus + bytes.fromhex('0203010001')
    dll = tmp_path / 'PreyDll.dll'
    dll.write_bytes(RSA_DER + b'\x90' * 180 + complete)
    assert rsa_key(dll) == (int.from_bytes(modulus, 'big'), 65537)
    dll.write_bytes(complete + complete)
    with pytest.raises(AssertionError, match='one complete RSA'):
        rsa_key(dll)
    dll.write_bytes(RSA_DER + b'\x90' * 180)
    with pytest.raises(AssertionError, match='one complete RSA'):
        rsa_key(dll)


def test_descriptor_hooks_remain_hosted_after_direct_call_optimization(monkeypatch, tmp_path):
    editions = tmp_path / 'android/editions'
    editions.mkdir(parents=True)
    (editions / 'whiplash.c').write_text('.bank_wait=UINT64_C(0x181B504D0),')
    (editions / 'base.c').write_text('/* separate base library */')
    (editions / 'base_addresses.inc').write_text('.bank_wait=UINT64_C(0x181A21410),')
    monkeypatch.setattr(direct_calls, 'ROOT', tmp_path)
    monkeypatch.setattr(direct_calls, 'HOST_DIRS', [])
    monkeypatch.setattr(direct_calls, 'EDITION', 'whiplash')
    assert direct_calls.host_addresses() == {0x181B504D0}
    monkeypatch.setattr(direct_calls, 'EDITION', 'base')
    assert direct_calls.host_addresses() == {0x181A21410}


def test_lua_recovery_for_both_editions(tmp_path):
    root = Path(__file__).resolve().parents[1]
    runner, work = [], str(tmp_path)
    if os.name == 'nt':
        runner = ['wsl', '--cd', str(root), '--exec']
        work = subprocess.check_output([*runner, 'wslpath', '-u', work], text=True).strip()
    exe = work + '/lua-edition-recovery'
    subprocess.run([*runner, 'cc', '-std=c11', '-O2', '-Iandroid/host',
                    '-Inative/runtime64', 'tests/test_lua_edition.c', '-o', exe],
                   cwd=root, check=True)
    result = subprocess.run([*runner, exe], cwd=root, capture_output=True, text=True, check=True)
    assert 'LUA_EDITION_RECOVERY_OK editions=2' in result.stdout
    assert result.stderr.count('PREY_LUA_RECOVERY status=7') == 2


def test_native_key_recipes_are_current():
    root=Path(__file__).resolve().parents[1]
    assert (root/'android/texcache/prey_pak_key_recipes.inc').read_text() == pak_key_recipes.emit()
    for path,text in edition_offsets.outputs().items():
        assert path.read_text()==text


def test_pak_selects_one_key_for_all_seventeen_blocks(tmp_path, monkeypatch):
    blocks=b''.join(bytes([i])*128 for i in range(17))
    comment=struct.pack('<IHHI',8,3,1,132)+bytes(128)+struct.pack('<I',2180)+blocks
    path=tmp_path/'edition.pak'
    path.write_bytes(struct.pack('<IHHHHIIH',0x06054b50,0,0,0,0,0,0,len(comment))+comment)
    key=prey_pak.PakKey((1,65537),[(2,65537),(3,65537)])
    monkeypatch.setattr(prey_pak,'Twofish128',lambda _:None)
    monkeypatch.setattr(prey_pak,'ctr_xor',lambda cipher,iv,data:data)
    def decode(block,candidate):
        if candidate[0]!=2: raise ValueError('wrong candidate')
        return bytes([block[0]])*16
    monkeypatch.setattr(prey_pak,'rsa_open',decode)
    pak=prey_pak.Pak(path,key)
    assert pak.rsa_key_index==1 and pak.keys[15]==bytes([16])*16
    pak.f.close()
    def mixed(block,candidate):
        if (block[0]==8) != (candidate[0]==3): raise ValueError('mixed candidate')
        return bytes(16)
    monkeypatch.setattr(prey_pak,'rsa_open',mixed)
    with pytest.raises(ValueError,match='all 17'):
        prey_pak.Pak(path,key)


def test_whiplash_preserves_native_prompt_and_legacy_touch_fallback(tmp_path):
    prompt=tmp_path/'danielle_options/scripts/__Packages/code/HUD/Common/PromptFormat.as'
    prompt.parent.mkdir(parents=True)
    prompt.write_text(PROMPT8)
    selected,omitted=whiplash_rules(tmp_path)
    changed=[(o,n) for p,o,n in selected['danielle_options.gfx'] if p.endswith('PromptFormat.as')]
    assert any(o==PROMPT8 and 'isEnabled, ID)' in n for o,n in changed)
    assert NATIVE_PROMPT in changed
    assert any(o==PROMPT_OLD for p,o,n in RULES['danielle_options.gfx'])
    statement=NATIVE_PROMPT[1]
    js='''const assert=require('node:assert/strict');
for (const ID of [undefined,0,1,7]) {
  for (const isVis of [false,true]) for (const isEnabled of [false,true]) {
    const MC={}, Icon='Esc';
    STATEMENT
    assert.equal(MC.portKey,ID===undefined && isVis && isEnabled ? 'Esc' : '');
  }
}'''.replace('STATEMENT',statement)
    subprocess.run(['node','-e',js],check=True)
    assert sum(movie=='danielle_hud.gfx' for movie,_,_ in omitted)==6
    assert [(movie,reason) for movie,_,reason in omitted if movie!='danielle_hud.gfx']==[
        ('danielle_shell.gfx','retail advertisement column absent')]
    assert not any(p.endswith(('/Weapons.as','/Abilities.as')) for p,o,n in selected['danielle_hud.gfx'])


def test_live_edition_layouts_and_five_active_actors(tmp_path):
    root=Path(__file__).resolve().parents[1]
    (tmp_path/'jni.h').write_text(
        '#define JNIEXPORT\n#define JNICALL\ntypedef void *jclass; typedef void *jstring; '
        'typedef int jint; typedef unsigned char jboolean;\n'
        'struct JNINativeInterface { jstring (*NewStringUTF)(const void *, const char *); };\n'
        'typedef const struct JNINativeInterface *JNIEnv;\n')
    (tmp_path/'sys').mkdir(); (tmp_path/'android').mkdir()
    (tmp_path/'android/keycodes.h').write_text('#define AKEYCODE_F9 139\n')
    (tmp_path/'sys/system_properties.h').write_text(
        '#define PROP_VALUE_MAX 92\nstatic int __system_property_get(const char *k,char *v){v[0]=0;return 0;}\n')
    runner,work=[],str(tmp_path)
    if os.name=='nt':
        runner=['wsl','--cd',str(root),'--exec']
        work=subprocess.check_output([*runner,'wslpath','-u',work],text=True).strip()
    exe=work+'/live-layouts'
    subprocess.run([*runner,'cc','-std=c11','-D_GNU_SOURCE','-O2','-ffunction-sections',
                    '-fdata-sections','-Wl,--gc-sections','-I'+work,'-Iandroid/host','-Inative/runtime64',
                    'tests/test_live_edition.c','-lpthread','-lm','-o',exe],cwd=root,check=True)
    result=subprocess.run([*runner,exe],cwd=root,capture_output=True,text=True,check=True)
    assert 'LIVE_EDITION_LAYOUT_OK editions=2 actors=5' in result.stdout


def test_occlusion_guard_bounds_and_live_registers(tmp_path):
    root=Path(__file__).resolve().parents[1]
    runner,work=[],str(tmp_path)
    if os.name=='nt':
        runner=['wsl','--cd',str(root),'--exec']
        work=subprocess.check_output([*runner,'wslpath','-u',work],text=True).strip()
    exe=work+'/occlusion-editions'
    subprocess.run([*runner,'cc','-std=c11','-O2','-Iandroid/host','-Inative/runtime64',
                    'tests/test_occlusion_edition.c','-o',exe],cwd=root,check=True)
    result=subprocess.run([*runner,exe],cwd=root,capture_output=True,text=True,check=True)
    assert 'OCCLUSION_EDITION_OK editions=2 loops=6' in result.stdout


def test_texcache_recovers_only_exact_previous_non_guard_header(tmp_path,monkeypatch):
    import texcache_hook as hook
    root=Path(__file__).resolve().parents[1]
    header=tmp_path/'native/runtime64/cpu64.h';header.parent.mkdir(parents=True)
    header.write_bytes((root/'native/runtime64/cpu64.h').read_bytes())
    addresses=tmp_path/'android/editions/base_addresses.inc';addresses.parent.mkdir(parents=True)
    addresses.write_bytes((root/'android/editions/base_addresses.inc').read_bytes())
    monkeypatch.setattr(hook,'ROOT',tmp_path)
    monkeypatch.setattr(hook.cl,'RUNTIME_HEADERS',[header])
    monkeypatch.setattr(hook.cl,'FLAGS',['-O2'])
    source=b'void non_guard_unit(void) {}\n'
    previous=hook.previous_guard_header(source)
    assert previous and b'prey_zbuf_bounds' not in previous['cpu64.h']
    assert hook.previous_guard_header(b'L_00018023BF20:') is None
    unit='recomp_funcs_test'
    stamp=tmp_path/(unit+'.stamp')
    stamp.write_text(hook.digest(source,['-O2'],previous))
    assert hook.base_flags(tmp_path,source,unit)==['-O2']
    header.write_bytes(header.read_bytes()+b'\n/* another header change */\n')
    with pytest.raises(SystemExit,match='no known flag set'):
        hook.base_flags(tmp_path,source,unit)
