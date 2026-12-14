"""Scoped replay of instruction repairs, preserving all other lifted text.

Supports canonical/restricted base and Whiplash trees; no function is relifted.
--check returns 1 for pending changes, 0 for an already repaired tree.
"""
import argparse,re,sys,os
from pathlib import Path
from prey_editions import edition
from lift_prey import PreyLifter,generate64,digest

ROOT=Path(__file__).resolve().parents[1]
INCLUDE='#include "instructions/cpu64_instructions.h"\n'
COMMENT=re.compile(r'/\* ([0-9A-F]{12}): (.*?) \*/')
MNEMONICS={'div','idiv','pmuludq','pmulld','pmovzxwd','pmovsxdq','pmovzxdq',
           'movsldup','movshdup','addsubps','pmaddubsw','psllw','psrlw','psraw',
           'cvttpd2dq','roundpd'}
MNEMONICS.update(('popcnt','vzeroupper','vmovdqu','vpbroadcastw','vpcmpeqw','vpmovmskb'))
MNEMONICS.update(('xgetbv','int'))

def transform(text,lifter,read_va):
    lines=text.splitlines(keepends=True);changed=0
    for i in range(len(lines)-1,-1,-1):
        match=COMMENT.search(lines[i])
        if not match or match[2].split()[0] not in MNEMONICS:continue
        mn=match[2].split()[0]
        # Existing complete SSE lowerings remain byte-identical.
        if mn not in ('div','idiv','addsubps') and 'RECOMP_TODO' not in lines[i]:continue
        if mn=='addsubps' and 'guest_addsubps(' in lines[i]:continue
        if mn in ('div','idiv') and 'guest_divide(' in lines[i]:continue
        pc=int(match[1],16);insn=next(lifter.md.disasm(read_va(pc,16),pc))
        if mn=='int' and insn.operands[0].imm!=0x29:continue
        if insn.mnemonic+' '+insn.op_str!=match[2]:raise ValueError('disassembly drift '+match[1])
        try:
            code=lifter.translate(insn,set())
        except NotImplementedError:
            # Unsupported segment/riz operands in decoded trailing data are
            # outside this repair. The independent CFG inventory retains them.
            if 'RECOMP_TODO' in lines[i]:continue
            raise
        if not code or any('RECOMP_TODO' in s for s in code):raise ValueError('unsupported repair '+match[2])
        start=i
        if mn in ('div','idiv'):
            while not re.match(r'^\s*\{',lines[start]):
                start-=1
                if start<0 or i-start>8:raise ValueError('division block absent '+match[1])
        indent=re.match(r'\s*',lines[start])[0]
        lines[start:i+1]=[indent+' '.join(code)+' '+match[0]+'\n'];changed+=1
    out=''.join(lines)
    # Header-only repairs count too. Dependency units can retain CRLF while the
    # canonical game trees use LF; never silently miss their include boundary.
    needs={
        'cpu64_instructions.h':any(s in out for s in ('guest_divide(', 'guest_pmul', 'guest_pmov', 'guest_cvttpd2dq(', 'guest_roundpd(')),
        'cpu64_avx.h':any(s in out for s in ('guest_ymm_','guest_vzero','guest_vpm')),
        'cpu64_sse_arith.h':'guest_addsubps(' in out,
        'cpu64_control.h':any(s in out for s in ('guest_xgetbv(', 'guest_int29(')),
    }
    for header,needed in needs.items():
        include='#include "instructions/'+header+'"'
        if not needed or include in out:continue
        boundary=re.search(r'^#include "cpu64.h"\r?\n',out,re.M)
        if not boundary:raise ValueError('missing cpu64 include for '+header)
        newline='\r\n' if boundary[0].endswith('\r\n') else '\n'
        out=out[:boundary.end()]+include+newline+out[boundary.end():]
    return out,changed

def repair_dependencies(check=False):
    import pefile,hashlib
    from lift_bink import rebase_dir64,SOURCE,SHA256,BASE
    msvcp=ROOT/'generated/dependencies/msvcp140'
    header=(msvcp/'dependency_image.h').read_text()
    block=re.search(r'static const unsigned char dependency_file\[\] = \{(.*?)\};',header,re.S)[1]
    original=bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})',block))
    expected=re.search(r'DEPENDENCY_FILE_SHA256 "([0-9a-f]+)"',header)[1]
    if hashlib.sha256(original).hexdigest()!=expected:raise ValueError('unpinned MSVCP image')
    bink=SOURCE.read_bytes()
    if hashlib.sha256(bink).hexdigest()!=SHA256:raise ValueError('unpinned Bink image')
    count=0
    for folder,blob,target in ((msvcp,original,0x1a0000000),(ROOT/'generated/dependencies/bink2w64',bink,BASE)):
        relocated,_=rebase_dir64(blob,target);pe=pefile.PE(data=relocated)
        sections=[(s.Name.rstrip(b'\0').decode(),s.VirtualAddress,s.Misc_VirtualSize,s.PointerToRawData,s.SizeOfRawData) for s in pe.sections]
        reader=generate64.make_reader(relocated,target,sections)
        lifter=PreyLifter(image_size=pe.OPTIONAL_HEADER.SizeOfImage,read_va=reader,image_base=target)
        for path in sorted((folder/'recomp').glob('recomp_funcs_*.c')):
            text=path.read_bytes().decode();out,n=transform(text,lifter,reader)
            if out!=text:
                if not check:path.write_bytes(out.encode())
                print('FIX_DEPENDENCY_INSTRUCTIONS',folder.name,path.name,n,flush=True);count+=max(n,1)
    return count

def repair_tree(tree,name,check=False,paths=None):
    selected=edition(name)
    if digest(selected['dll'])!=selected['sha256']:raise ValueError('unpinned DLL')
    data,base,size,_,sections,*_=generate64.read_pe(selected['dll'])
    read_va=generate64.make_reader(data,base,sections)
    lifter=PreyLifter(image_size=size,read_va=read_va,image_base=base)
    count=0;changed=[]
    for path in sorted(paths if paths is not None else Path(tree).glob('recomp_funcs_*.c')):
        text=path.read_bytes().decode('utf-8');out,n=transform(text,lifter,read_va)
        if out!=text:
            if not check:path.write_bytes(out.encode('utf-8'))
            count+=n;changed.append(path)
            print('FIX_INSTRUCTIONS',name,path.name,n,flush=True)
    return changed,count

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--edition',choices=('base','whiplash','both'),default='both')
    ap.add_argument('--check',action='store_true')
    ap.add_argument('--dependencies-only',action='store_true');args=ap.parse_args();total=0
    if args.dependencies_only:return int(args.check and repair_dependencies(args.check)>0) if args.check else (repair_dependencies(False) and 0)
    for name in ('base','whiplash') if args.edition=='both' else (args.edition,):
        e=edition(name)
        canonical_changed=[]
        for tree in (e['generated'],e['restricted']):
            paths,n=repair_tree(tree,name,args.check);total+=max(n,len(paths))
            if tree==e['generated']:canonical_changed=paths
            print('FIX_INSTRUCTIONS_DONE',name,tree,len(paths),n,flush=True)
        if not args.check:
            # A header-only canonical repair can leave an already-correct twin
            # byte-identical. Satisfy the compiler's canonical-mtime guard too.
            for path in canonical_changed:
                twin=e['restricted']/path.name
                if twin.exists():os.utime(twin,None)
        if name=='base':
            extra=ROOT/'generated/host/prey_extra_lifted.c'
            if extra.is_file():
                paths,n=repair_tree(extra.parent,name,args.check,paths=[extra]);total+=max(n,len(paths))
    if args.edition=='both':total+=repair_dependencies(args.check)
    return int(args.check and total>0)
if __name__=='__main__':sys.exit(main())
