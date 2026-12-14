"""Instruction operand and scoped-replay regressions; native differential test is .c."""
import sys
from pathlib import Path
import pytest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from lift_prey import PreyLifter
from fix_instruction_todos import transform, INCLUDE

@pytest.mark.parametrize('encoding,width,source',[
    ('f6f4',1,'R8H(c->rax)'),  # div ah reads AH before replacing AX
    ('f67b03',1,'rd8('),      # idiv byte [rbx+3]
    ('66f739',2,'rd16('),
    ('f731',4,'rd32('),
    ('48f77108',8,'rd64('),
])
def test_division_all_widths_and_operand_aliases(encoding,width,source):
    lifter=PreyLifter(image_size=0x10000,image_base=0x180000000)
    insn=next(lifter.md.disasm(bytes.fromhex(encoding),0x180001000))
    code=' '.join(lifter.translate(insn,set()))
    assert 'guest_divide(' in code and source in code
    assert ', %d, '%width in code and 'RECOMP_TODO' not in code

@pytest.mark.parametrize('encoding',['660f383320','660f382520','660f383520'])
def test_widening_memory_operand_does_not_read_adjacent_eight_bytes(encoding):
    lifter=PreyLifter(image_size=0x10000,image_base=0x180000000)
    insn=next(lifter.md.disasm(bytes.fromhex(encoding),0x180001000))
    code=' '.join(lifter.translate(insn,set()))
    assert 'rd64(' in code and 'rdxm(' not in code

def test_division_replay_removes_the_entire_old_multiline_block_and_is_idempotent():
    pc=0x180001000;blob=bytes.fromhex('48f7f1')
    lifter=PreyLifter(image_size=0x10000,image_base=0x180000000)
    reader=lambda va,n:blob
    text='''#include "cpu64.h"
void f(CPU *c) {
L_keep:
    { uint64_t _n=c->rax, _d=c->rcx;
      if (c->rdx != 0) RECOMP_TODO(0x180001000, "div: true 128-bit numerator");
      c->rax=_n/_d; c->rdx=_n%_d; } /* 000180001000: div rcx */
    keep_next_instruction();
}
'''
    out,n=transform(text,lifter,reader)
    assert n==1 and '_n/_d' not in out and 'RECOMP_TODO' not in out
    assert 'L_keep:' in out and 'keep_next_instruction();' in out
    assert out.count(INCLUDE)==1 and transform(out,lifter,reader)==(out,0)

def test_relift_carries_selective_helper_include():
    lifter=PreyLifter(image_size=0x10000,image_base=0x180000000)
    body=lifter.lift_function(bytes.fromhex('660ff4c7c3'),0x180001000)
    assert INCLUDE.strip() in body and 'guest_pmuludq(' in body

def test_whiplash_entry_lifter_inherits_instruction_repairs():
    from lift_one_whiplash import EntryLifter
    lifter=EntryLifter(image_size=0x10000,image_base=0x180000000)
    body=lifter.lift_function(bytes.fromhex('660ff4c7c3'),0x180001000)
    assert INCLUDE.strip() in body and 'guest_pmuludq(' in body

def test_crlf_dependency_header_only_repair_is_not_silently_skipped():
    lifter=PreyLifter(image_size=0x10000,image_base=0x180000000)
    text='#include "cpu64.h"\r\nvoid f(CPU*c){\r\n    guest_divide(c,c->rcx,8,0,0x180001000); /* 000180001000: div rcx */\r\n}\r\n'
    out,n=transform(text,lifter,lambda va,size:b'')
    assert n==0 and INCLUDE.strip() in out
    assert out.replace(INCLUDE.strip()+'\r\n','')==text
    assert transform(out,lifter,lambda va,size:b'')==(out,0)
