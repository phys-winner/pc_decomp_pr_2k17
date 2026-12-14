"""Fail-closed replay checks, independent of proprietary game inputs."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys

import pytest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import whiplash_patches as patches


def test_clamps_are_address_checked_and_idempotent():
    body=''
    for base,address in patches.MAP.items():
        register,old,new=patches.SITES[base]
        body+=f'    SET32(c->{register}, {old}); /* {address}: mov register, immediate */\n'
    updated=patches.patch(body)
    assert patches.patch(updated)==updated
    for base,address in patches.MAP.items():
        register,old,new=patches.SITES[base]
        assert f'SET32(c->{register}, {new}); /* {address}:' in updated
    with pytest.raises(RuntimeError,match='resolution site'):
        patches.patch(body.replace('SET32(c->r10, 0x1E0u)','SET32(c->r11, 0x1E0u)'))


def test_audio_null_guard_preserves_epilogue():
    source='    lifted_call(c); /* 0001815E6BCC: call 0x1815df1d0 */\nL_0001815E6C5C:\n    restore_rdi();\n'
    result=patches.patch(source)
    assert result.index('lifted_call(c)') < result.index('if (!c->rax)')
    assert 'goto L_0001815E6C5C;' in result
    assert result.endswith('    restore_rdi();\n')
    assert patches.patch(result)==result
    with pytest.raises(RuntimeError,match='epilogue absent'):
        patches.patch(source.replace('L_0001815E6C5C:', 'wrong:'))


def test_fence_and_wakes_reject_unexpected_guest_instructions():
    for address,(where,code,instruction) in patches.PATCHES.items():
        source=f'    store(); /* {address}: {instruction} */\n'
        if '5E6BCC' in address: source+='L_0001815E6C5C:\n'
        result=patches.patch(source)
        if where=='before': assert result.index(code)<result.index('store();')
        else: assert result.index(code)>result.index('store();')
        assert patches.patch(result)==result
        with pytest.raises(RuntimeError,match='correctness site'):
            patches.patch(source.replace(instruction,'nop'))


def test_compile_edition_selects_canonical_headers_and_rejects_base_profile():
    env=os.environ.copy()
    for key in ('PREY_LIFTED_EXTRA_FLAGS','PREY_LIFTED_SOURCES','PREY_LIFTED_OBJECTS','PREY_LIFTED_OPT_SKIP'): env.pop(key,None)
    env['PREY_EDITION']='whiplash'
    code='import sys; sys.path.insert(0,"tools"); import compile_lifted as c; assert c.GENERATED.name=="whiplash"; assert c.OUT.name=="objects-whiplash"; assert c.UNITS.parts[-3]=="build"; assert "recomp_funcs_0663" in c.OPT_SKIP; assert "recomp_funcs_0630" not in c.OPT_SKIP'
    result=subprocess.run([sys.executable,'-B','-c',code],env=env,cwd=ROOT,capture_output=True,text=True)
    assert result.returncode==0,result.stderr
    env['PREY_LIFTED_EXTRA_FLAGS']='-fprofile-instr-use=base.profdata'
    result=subprocess.run([sys.executable,'-B','-c',code],env=env,cwd=ROOT,capture_output=True,text=True)
    assert result.returncode!=0 and 'with its own PGO profile' in result.stderr
