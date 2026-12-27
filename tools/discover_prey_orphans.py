"""Discover address-taken leaf callbacks without IDA; compare against the base IDA set.

Candidates come from aligned data pointers, DIR64 relocations, and decoded text
LEA/MOV operands. Match the historical orphan definition: outside unwind ranges,
after INT3 padding, and a decodable nonprivileged entry. Metrics use the IDA list
as reference, not as proof that additional candidates are false positives.
The result goes to build/whiplash-lift. The lists in config/ are never written: they hold reviewed entries that this
search does not find.
"""
import argparse
import bisect
import json
import struct
from pathlib import Path

import capstone
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP
import pefile

from prey_editions import ROOT, edition


def discover(dll):
    pe = pefile.PE(str(dll))
    base = pe.OPTIONAL_HEADER.ImageBase
    text = next(s for s in pe.sections if s.Name.rstrip(b'\0') == b'.text')
    lo = base + text.VirtualAddress
    hi = lo + text.Misc_VirtualSize
    ranges = sorted((base + x.struct.BeginAddress, base + x.struct.EndAddress)
                    for x in pe.DIRECTORY_ENTRY_EXCEPTION)
    starts = [a for a, _ in ranges]
    code = text.get_data()[:text.Misc_VirtualSize]
    refs = {}

    def candidate(target, source):
        if not lo < target < hi:
            return
        index = bisect.bisect_right(starts, target) - 1
        if index >= 0 and target < ranges[index][1]:
            return
        off = target - lo
        if code[off - 1] != 0xCC or code[off] in (0xCC, 0):
            return
        refs.setdefault(target, set()).add(source)

    for section in pe.sections:
        if section.Characteristics & 0x20000000:
            continue
        data = section.get_data()
        for off in range(0, len(data) - 7, 8):
            target = struct.unpack_from('<Q', data, off)[0]
            if lo <= target < hi:
                candidate(target, base + section.VirtualAddress + off)
    for block in getattr(pe, 'DIRECTORY_ENTRY_BASERELOC', []):
        for reloc in block.entries:
            if reloc.type == 10:
                target = struct.unpack('<Q', pe.get_data(reloc.rva, 8))[0]
                candidate(target, base + reloc.rva)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.skipdata = True
    detail = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    detail.detail = True
    # Bounded batches avoid Capstone allocating millions of detailed instructions.
    offset = 0
    while offset < len(code):
        batch = list(md.disasm_lite(code[offset:offset+65536], lo+offset))
        if not batch:
            offset += 1
            continue
        for address, size, mnemonic, operands in batch:
            if mnemonic not in ('lea', 'mov', 'movabs'):
                continue
            ins = next(detail.disasm(code[address-lo:address-lo+size], address), None)
            if ins is None:
                continue
            for op in ins.operands:
                if op.type == X86_OP_IMM:
                    candidate(op.imm, ins.address)
                elif ins.mnemonic == 'lea' and op.type == X86_OP_MEM and op.mem.base == X86_REG_RIP:
                    candidate(ins.address + ins.size + op.mem.disp, ins.address)
        last = batch[-1]
        offset = last[0] + last[1] - lo
    md.detail = False
    md.skipdata = False
    valid = {}
    forbidden = {'int3', 'in', 'out', 'hlt', 'iret', 'iretd', 'iretq', 'cli', 'sti', 'ud2'}
    for target, sites in sorted(refs.items()):
        instructions = list(md.disasm(code[target-lo:target-lo+32], target))
        # Tiny return stubs and tail thunks are legitimate leaf callbacks.
        if not instructions or instructions[0].mnemonic in forbidden:
            continue
        consumed = 0
        for ins in instructions:
            if ins.mnemonic in forbidden:
                break
            consumed += 1
            if ins.mnemonic in ('ret', 'jmp') or consumed >= 3:
                valid[target] = sorted(sites)
                break
    return valid


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--edition', choices=('base', 'whiplash'), default='whiplash')
    parser.add_argument('--compare-base', action='store_true')
    args = parser.parse_args()
    out = ROOT / 'build' / 'whiplash-lift'
    out.mkdir(parents=True, exist_ok=True)
    selected = edition(args.edition)
    found = discover(selected['dll'])
    # Never overwrite a list in config/: the base one is from IDA, the Mooncrash one has audit additions.
    catalog = out / f'{args.edition}-heuristic.orphan_entries.txt'
    catalog.write_text('# Non-IDA address-taken callbacks outside pdata after INT3 padding.\n' +
                       ''.join(f'0x{va:X} ' + ','.join(f'0x{s:X}' for s in sites) + '\n'
                               for va, sites in found.items()), encoding='utf-8')
    listed = {int(line.split()[0], 16) for line in selected['orphans'].read_text(encoding='utf-8').splitlines()
              if line.strip() and not line.startswith('#')}
    report = {'edition': args.edition, 'candidates': len(found), 'catalog': str(catalog),
              'not_in_config_list': len(set(found) - listed), 'config_list_only': len(listed - set(found))}
    if args.compare_base:
        base_found = set(found) if args.edition == 'base' else set(discover(edition('base')['dll']))
        reference = {int(line.split()[0], 16) for line in edition('base')['orphans'].read_text().splitlines()
                     if line and not line.startswith('#')}
        tp = len(base_found & reference)
        import re
        dispatch_text = (edition('base')['generated'] / 'recomp_dispatch.c').read_text(encoding='utf-8')
        lifted = {int(x, 16) for x in re.findall(r'\{ 0x([0-9A-Fa-f]+)ull, L_', dispatch_text)}
        novel = base_found - lifted
        report['base_comparison'] = dict(predicted=len(base_found), reference=len(reference),
                                         true_positive=tp, precision=tp/len(base_found), recall=tp/len(reference),
                                         missed=[hex(x) for x in sorted(reference-base_found)],
                                         additional=[hex(x) for x in sorted(base_found-reference)],
                                         after_existing_base_dispatch_exclusion=dict(
                                             predicted=len(novel), already_lifted=len(base_found & lifted),
                                             true_positive=len(novel & reference),
                                             precision=len(novel & reference)/len(novel) if novel else 0,
                                             recall=len(novel & reference)/len(reference)))
    (out / 'orphan-discovery.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({k: v for k, v in report.items() if k != 'base_comparison'}), flush=True)
    if 'base_comparison' in report:
        print({k: v for k, v in report['base_comparison'].items() if k not in ('missed', 'additional')}, flush=True)


if __name__ == '__main__':
    main()
