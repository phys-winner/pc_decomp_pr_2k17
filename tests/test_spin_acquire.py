"""Selective repair regressions: preheaders, aliases, overlapping fragments, flags."""
import importlib.util
from pathlib import Path
import pytest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('fix_spin_acquire', ROOT/'tools/fix_spin_acquire.py')
fix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix)


def line(va, code, asm):
    return '    %s /* %s: %s */\n' % (code, va, asm)


def test_entry_and_loop_loads_both_change_and_preserve_cfg():
    entry, poll = '000180000010', '000180000020'
    a = 'movzx eax, byte ptr [r14 + 2]'
    sites = {va:dict(asm=a, helper='rd8') for va in (entry,poll)}
    text = '#include "cpu64.h"\nvoid f(CPU *c) {\n'
    text += line(entry, 'SET32(c->rax, rd8((c->r14 + 2)));', a)
    text += 'if (zf) goto done;\nloop:\n'
    text += line(poll, 'SET32(c->rax, rd8((c->r14 + 2)));', a)
    text += 'if (!zf) goto loop;\ndone: return;\n}\n'
    out,n = fix.transform(text, sites)
    assert n == 2 and out.count('rd8_acq(') == 2
    assert out.replace(fix.INCLUDE, '').replace('rd8_acq(', 'rd8(') == text
    assert fix.transform(out, sites) == (out, 0)


@pytest.mark.parametrize('bits',[8,16,32,64])
def test_alias_and_localflags_forms(bits):
    va='000180000030';asm='cmp byte ptr [rax], 0'
    code='flags_sub_l(&cf, &zf, &sf, &of, &pf, &af, rd%d((c->rax)), 0, 1);' % bits
    text='#include "cpu64.h"\n'+line(va,code,asm)
    out,n=fix.transform(text,{va:dict(asm=asm,helper='rd%d'%bits)})
    assert n==1 and ('rd%d_acq('%bits) in out


def test_release_only_changes_addressed_store_and_keeps_flags():
    va='000180000040';asm='mov dword ptr [rcx], 0'
    text='#include "cpu64.h"\n'+line(va,'wr32((c->rcx), (uint32_t)(0));',asm)
    text+=line('000180000041','wr32((c->rdx), (uint32_t)(0));','mov dword ptr [rdx], 0')
    out,n=fix.transform(text,{va:dict(asm=asm,helper='wr32')})
    assert n==1 and 'wr32_rel((c->rcx)' in out and 'wr32((c->rdx)' in out


def test_overlapping_fragments_all_patched():
    va='000180000020';asm='mov eax, dword ptr [rax]'
    text='#include "cpu64.h"\n'+line(va,'SET32(c->rax, rd32(c->rax));',asm)*2
    out,n=fix.transform(text,{va:dict(asm=asm,helper='rd32')})
    assert n==2 and out.count('rd32_acq(')==2


def test_crlf_source_preserved():
    va='000180000020';asm='mov eax, dword ptr [rax]'
    text=('#include "cpu64.h"\n'+line(va,'SET32(c->rax, rd32(c->rax));',asm)).replace('\n','\r\n')
    out,n=fix.transform(text,{va:dict(asm=asm,helper='rd32')})
    assert n==1 and '#include "spin/cpu64_spin.h"\r\n' in out
    assert out.replace(fix.INCLUDE.rstrip('\n')+'\r\n','').replace('rd32_acq(','rd32(')==text


def test_unexpected_disassembly_or_lowering_fails_closed():
    va='000180000020';asm='mov eax, dword ptr [rax]'
    sites={va:dict(asm=asm,helper='rd32')}
    with pytest.raises(ValueError,match='instruction mismatch'):
        fix.transform(line(va,'SET32(c->rax, rd32(c->rax));','mov eax, dword ptr [rbx]'),sites)
    with pytest.raises(ValueError,match='unexpected lowering'):
        fix.transform(line(va,'SET32(c->rax, 0);',asm),sites)


def test_check_never_writes(tmp_path,monkeypatch):
    va='000180000020';asm='mov eax, dword ptr [rax]'
    monkeypatch.setattr(fix,'catalog',lambda ed:{va:dict(asm=asm,helper='rd32')})
    path=tmp_path/'recomp_funcs_0000.c'
    text='#include "cpu64.h"\n'+line(va,'SET32(c->rax, rd32(c->rax));',asm)
    path.write_text(text)
    assert fix.repair_tree(tmp_path,'base',check=True)==(1,1)
    assert path.read_text()==text
    assert fix.repair_tree(tmp_path,'base')==(1,1)
    assert fix.repair_tree(tmp_path,'base',check=True)==(0,0)


# Pointers that other threads read without the lock, and "limit, then pointer" reads of the lock-free lists.
# Plain, they let a cull job take the old bytes of a node's data for a render object (freeze after a level change).
ORDERED_POINTERS = {
    'base': {'000180207253':'wr64', '0001801F9306':'wr64', '000180ED7FA1':'wr64', '000180EE4EE3':'wr64',
             '000180EE31A0':'rd32', '000180EE36D2':'rd32', '000180EE91AC':'rd32', '000180DBD448':'rd32'},
    'whiplash': {'0001802206A3':'wr64', '000180212706':'wr64', '000180EFB721':'wr64', '000180F08993':'wr64',
                 '000180F06C50':'rd32', '000180F07182':'rd32', '000180F0CB6C':'rd32', '000180DDC168':'rd32'}}


@pytest.mark.parametrize('edition', sorted(ORDERED_POINTERS))
def test_shared_pointers_are_cataloged_and_ordered(edition):
    sites = fix.catalog(edition)
    for va, helper in ORDERED_POINTERS[edition].items():
        assert sites[va]['helper'] == helper
        code = 'wr64((c->r14), (uint64_t)(c->rbx));' if helper == 'wr64' else 'SET32(c->rax, rd32((c->rcx + 4)));'
        out, n = fix.transform('#include "cpu64.h"\n' + line(va, code, sites[va]['asm']), {va: sites[va]})
        assert n == 1 and helper + ('_rel(' if helper == 'wr64' else '_acq(') in out
