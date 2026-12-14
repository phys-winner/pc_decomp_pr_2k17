"""Conservative, offline Prey edition matcher (never modifies either image/source).

Run: python -X utf8 -B tools/edition_match.py
Outputs default to build/edition. Cached analysis is keyed by full image SHA256.
Only .pdata ranges are counted as functions; leaf/orphan sites are explicitly
reported separately. An anchored match is a review candidate, not an ABI proof.
"""
import argparse
import bisect
import collections
import difflib
import hashlib
import json
import pickle
import random
import re
import time
from pathlib import Path

import capstone as cs
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP
import pefile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MC = r'C:\Program Files (x86)\Steam\steamapps\common\Prey\Whiplash\Binaries\Danielle\x64\Release\PreyDll.dll'
VERSION = 1


def hx(n):
    return None if n is None else f'0x{n:X}'


def dump(path, obj):
    path.write_text(json.dumps(obj, indent=2) + '\n', encoding='utf-8')


class Image:
    def __init__(self, path):
        self.path = Path(path)
        self.raw = self.path.read_bytes()
        self.sha = hashlib.sha256(self.raw).hexdigest()
        self.pe = pefile.PE(data=self.raw)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.size = self.pe.OPTIONAL_HEADER.SizeOfImage
        self.mem = self.pe.get_memory_mapped_image()
        self.ranges = sorted({(self.base + e.struct.BeginAddress,
                               self.base + e.struct.EndAddress)
                              for e in self.pe.DIRECTORY_ENTRY_EXCEPTION})
        self.starts = [s for s, _ in self.ranges]
        self.ends = dict(self.ranges)
        self.md = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_64)
        self.md.detail = True

    def section(self, va):
        return next((s for s in self.pe.sections if self.base + s.VirtualAddress <= va <
                     self.base + s.VirtualAddress + max(s.Misc_VirtualSize, s.SizeOfRawData)), None)

    def owner(self, va):
        i = bisect.bisect_right(self.starts, va) - 1
        return self.starts[i] if i >= 0 and va < self.ranges[i][1] else None

    def bytes(self, va, count):
        return self.mem[va - self.base:va - self.base + count]

    def string(self, va):
        s = self.section(va)
        if s is None or s.Characteristics & 0x20000000:
            return None
        b = self.bytes(va, 1024)
        a = b.split(b'\0', 1)[0]
        if len(a) >= 5 and len(a) < 1024 and all(32 <= x < 127 or x in (9, 10, 13) for x in a):
            return 'a:' + a.decode('ascii')
        end = next((i for i in range(0, len(b) - 1, 2) if b[i:i+2] == b'\0\0'), 0)
        if end >= 10:
            try:
                t = b[:end].decode('utf-16-le')
                # Engine strings used as anchors are ASCII text, also when
                # stored as UTF16. Random float/vector tables often decode as
                # printable CJK; accepting them invents string anchors.
                if all(32 <= ord(c) < 127 or c in '\n\r\t' for c in t):
                    return 'w:' + t
            except UnicodeError:
                pass
        return None

    def instructions(self, start, end=None):
        end = self.ends.get(start, start + 128) if end is None else end
        result = []
        for i in self.md.disasm(self.bytes(start, end-start), start):
            b = bytearray(i.bytes)
            refs, calls = [], []
            for o in i.operands:
                if o.type == X86_OP_MEM and o.mem.base == X86_REG_RIP:
                    target = i.address + i.size + o.mem.disp
                    refs.append(target)
                    b[i.disp_offset:i.disp_offset+i.disp_size] = bytes(i.disp_size)
                if o.type == X86_OP_IMM:
                    branch = i.group(cs.CS_GRP_CALL) or i.group(cs.CS_GRP_JUMP)
                    address = self.base <= o.imm < self.base + self.size
                    if branch or address:
                        b[i.imm_offset:i.imm_offset+i.imm_size] = bytes(i.imm_size)
                    if address:
                        refs.append(o.imm)
                    if branch and self.base <= o.imm < self.base + self.size:
                        calls.append(o.imm)
            result.append((i.address, bytes(b), tuple(refs), tuple(calls),
                           f'{i.mnemonic} {i.op_str}'.strip(), bytes(i.bytes)))
        return result

    def analyze(self, out):
        cache = out / f'analysis-v{VERSION}-{self.sha}.pickle'
        if cache.exists():
            self.functions = pickle.loads(cache.read_bytes())
            for f in self.functions.values():
                f['strings'] = tuple(s for s in f['strings'] if not s.startswith('w:')
                                     or all(32 <= ord(c) < 127 or c in '\n\r\t' for c in s[2:]))
            print(f'CACHE {self.path.name} {len(self.functions)}', flush=True)
            return
        functions = {}
        for k, (start, end) in enumerate(self.ranges):
            ins = self.instructions(start, end)
            complete = bool(ins) and ins[-1][0] + len(ins[-1][5]) == end
            masked = b''.join(i[1] for i in ins)
            strings = set()
            refs, calls = [], []
            for i in ins:
                refs.extend((i[0] - start, j, t) for j, t in enumerate(i[2]))
                calls.extend(i[3])
                for t in i[2]:
                    s = self.string(t)
                    if s:
                        strings.add(s)
            functions[start] = dict(end=end, exact=hashlib.sha256(self.bytes(start, end-start)).digest(),
                                    masked=hashlib.sha256(masked).digest() if complete else None,
                                    strings=tuple(sorted(strings)), refs=refs, calls=tuple(calls),
                                    count=len(ins), complete=complete)
            if k % 20000 == 0:
                print(f'ANALYZE {self.sha[:8]} {k}/{len(self.ranges)}', flush=True)
        self.functions = functions
        cache.write_bytes(pickle.dumps(functions, protocol=5))


def extract_sites(image):
    files = ['android/host/' + n + '.c' for n in ('bootstrap', 'prey_native', 'prey_aaudio_sink',
             'prey_port_settings', 'prey_menu_flat', 'prey_qa_cheats', 'win64', 'prey_sched')]
    files += ['android/steam/bridge.c', 'tools/localflags.py', 'native/runtime64/cpu64.h',
              'tools/build_android.py', 'tools/prey_resolution_patch.py', 'tools/texcache_hook.py',
              'tools/lift_prey.py']
    sites, excluded, snapshots = {}, [], {}
    # Literal VAs, generated symbols, native wrapper names, and bare 12-digit lift addresses.
    pattern = re.compile(r'(?i)(?:0x(18[0-9a-f]{7})(?![0-9a-f])|(?<![0-9a-f])(00018[0-9a-f]{7}|18[0-9a-f]{7})(?![0-9a-f]))')

    def add(va, file, line, text, why=None):
        sec = image.section(va)
        ref = dict(file=file, line=line, purpose=why or text.strip()[:400])
        if sec is None and va != image.base:
            excluded.append(dict(va=hx(va), **ref, reason='outside PE sections; synthetic guard bound/test constant'))
            return
        owner = image.owner(va)
        kind = ('code' if va == owner else 'mid-function instruction') if sec is not None and sec.Characteristics & 0x20000000 else 'data'
        if sec is not None and sec.Characteristics & 0x20000000 and owner is None:
            kind = 'mid-function instruction' if va in (0x18183456B, 0x181B52429) else 'code'
        if va == image.base:
            kind = 'image-base'
        item = sites.setdefault(va, dict(base_va=hx(va), kind=kind, containing_function=hx(owner), references=[]))
        if ref not in item['references']:
            item['references'].append(ref)

    for file in files:
        text = (ROOT/file).read_text(encoding='utf-8')
        snapshots[file] = hashlib.sha256(text.encode('utf-8')).hexdigest()
        lines = text.splitlines()
        offsets = [0]
        for line in lines:
            offsets.append(offsets[-1] + len(line) + 1)
        for n, line in enumerate(lines, 1):
            # Scope only requested portions of broad transformation/build/runtime tools.
            if file.endswith('win64.c') and not ('allowlist' in line.lower() or 'allowlisted' in line.lower()):
                continue
            if file.endswith('localflags.py') and not (text.index('NO_RESTRICT_MARKERS') <= offsets[n] and offsets[n-1] < text.index('def helper_sources')):
                continue
            if file.endswith('cpu64.h') and not (text.index('The occlusion paint loops') <= offsets[n] and offsets[n-1] < text.index('static inline XMM prey_zbuf_far')):
                continue
            if file.endswith('build_android.py') and '--wrap=' not in line:
                continue
            if file.endswith('lift_prey.py') and not (text.index('va == 0x1814C7480') <= offsets[n] and offsets[n-1] < text.index('if body.startswith("/* ERROR")')):
                continue
            for m in pattern.finditer(line):
                add(int(m.group(1) or m.group(2), 16), file, n, line)
            if file.endswith('bootstrap.c') and 'DLL_ENTRY_RVA' in line and '#define' in line:
                add(image.base + int(re.search(r'0x([\da-fA-F]+)', line)[1], 16), file, n, line, 'PE DllMain entry RVA')
            if file.endswith('bootstrap.c') and re.search(r'0xa8ce0\b', line, re.I):
                add(image.base + 0xa8ce0, file, n, line, 'EntryMain byte-validation RVA')
    # Locate actual hand-patched instructions; include enclosing lifted entry and pdata owner.
    for unit in ('0250', '0291', '0292'):
        file = f'generated/preydll/recomp_funcs_{unit}.c'
        text = (ROOT/file).read_text(encoding='utf-8')
        snapshots[file] = hashlib.sha256(text.encode('utf-8')).hexdigest()
        lines = text.splitlines()
        function = None
        for n, line in enumerate(lines, 1):
            m = re.match(r'void L_(00018[0-9A-Fa-f]{7})\(CPU', line)
            if m:
                function = (int(m[1], 16), n)
            patch = '__atomic_thread_fence(__ATOMIC_ACQUIRE)' in line or re.match(r'\s+prey_flush(?:_done)?_wake\(', line)
            if not patch:
                continue
            nearby = lines[n:n+3] if 'ACQUIRE' in line else [lines[n-2]]
            m = next((re.search(r'/\* (00018[0-9A-Fa-f]{7}):', l) for l in nearby
                      if re.search(r'/\* (00018[0-9A-Fa-f]{7}):', l)), None)
            assert m and function, (file, n)
            va = int(m[1], 16)
            add(va, file, n, line, 'hand patch: ' + line.strip())
            add(function[0], file, function[1], '', f'lifted entry containing hand patch at {hx(va)}')
            owner = image.owner(va)
            if owner:
                add(owner, file, n, '', f'.pdata function containing hand patch at {hx(va)}')
    return [sites[k] for k in sorted(sites)], excluded, snapshots


class Matcher:
    def __init__(self, base, other):
        self.a, self.b = base, other
        self.matches, self.used = {}, set()
        self.review_candidates = {}

    def add(self, a, b, confidence, method):
        if a in self.matches or b in self.used:
            return False
        self.matches[a] = (b, confidence, method)
        self.used.add(b)
        return True

    def unique(self, key, confidence):
        indices = []
        for image in (self.a, self.b):
            ix = collections.defaultdict(list)
            for va, f in image.functions.items():
                value = f[key]
                if value is not None:
                    ix[value].append(va)
            indices.append(ix)
        for value, aa in indices[0].items():
            bb = indices[1].get(value, [])
            if len(aa) == len(bb) == 1:
                self.add(aa[0], bb[0], confidence, f'globally unique {key} SHA256 over whole .pdata range')

    def similarity(self, a, b):
        fa, fb = self.a.functions[a], self.b.functions[b]
        if not fa['complete'] or not fb['complete'] or min(fa['count'], fb['count']) < 2:
            return 0
        if min(fa['count'], fb['count']) / max(fa['count'], fb['count']) < .65:
            return 0
        sa = [i[1] for i in self.a.instructions(a)]
        sb = [i[1] for i in self.b.instructions(b)]
        return difflib.SequenceMatcher(None, sa, sb, autojunk=False).ratio()

    def run(self):
        self.unique('exact', 'exact-bytes')
        self.unique('masked', 'masked-equal')
        print(f'FINGERPRINT matches={len(self.matches)}',flush=True)
        indices = []
        for image in (self.a, self.b):
            ix = collections.defaultdict(set)
            for va, f in image.functions.items():
                for s in f['strings']:
                    ix[s].add(va)
            indices.append(ix)
        votes = collections.defaultdict(set)
        for s, aa in indices[0].items():
            bb = indices[1].get(s, set())
            if len(aa) == len(bb) == 1:
                votes[(next(iter(aa)), next(iter(bb)))].add(s)
        by_a, by_b = collections.defaultdict(set), collections.defaultdict(set)
        for a, b in votes:
            by_a[a].add(b)
            by_b[b].add(a)
        print(f'STRING_ANCHORS proposals={len(votes)}',flush=True)
        for index, ((a, b), strings) in enumerate(sorted(votes.items(), key=lambda x: -len(x[1]))):
            if index % 2000 == 0:
                print(f'STRING_ANCHORS checked={index} matches={len(self.matches)}',flush=True)
            if a in self.matches or b in self.used:
                continue
            # A large routine can split/merge across unwind ranges between
            # editions. Permit dominant string evidence despite a few strings
            # moving into adjacent ranges; retain the structural check.
            competitors_a = [len(votes[(a,t)]) for t in by_a[a] if t != b]
            competitors_b = [len(votes[(t,b)]) for t in by_b[b] if t != a]
            dominant = len(strings) >= 2 * max([1] + competitors_a + competitors_b)
            if len(by_a[a]) == len(by_b[b]) == 1 or dominant:
                ratio = self.similarity(a, b)
                if ratio >= .65:
                    self.add(a, b, 'anchored', f'unique shared string xref(s) {sorted(strings)!r}; instruction similarity={ratio:.4f}')
        # Propagate only through unique consistent proposals with matching whole
        # fingerprints, or high structural agreement plus >=2 call-site witnesses.
        transfer_cache = {}
        for iteration in range(8):
            proposals = collections.defaultdict(set)
            for a, (b, parent_conf, _) in list(self.matches.items()):
                ca = self.a.functions[a]['calls']
                cb = self.b.functions[b]['calls']
                if parent_conf == 'anchored':
                    if a not in transfer_cache:
                        ia,ib,pairs = self.alignment(a,b)
                        transfer_cache[a] = [(ta,tb) for x,y,n in pairs if n >= 3
                                             for ta,tb in zip(ia[x][3],ib[y][3])]
                    transfers = transfer_cache[a]
                elif len(ca) == len(cb):
                    transfers = list(zip(ca,cb))
                else:
                    continue
                for pos, (ta, tb) in enumerate(transfers):
                    if ta not in self.a.functions or tb not in self.b.functions:
                        continue
                    if ta in self.matches or tb in self.used:
                        continue
                    fa, fb = self.a.functions[ta], self.b.functions[tb]
                    if fa['masked'] is not None and fa['masked'] == fb['masked']:
                        proposals[(ta, tb)].add((a, pos))
            aa, bb = collections.defaultdict(set), collections.defaultdict(set)
            for a, b in proposals:
                aa[a].add(b)
                bb[b].add(a)
            added = 0
            for (a, b), witnesses in proposals.items():
                if len(aa[a]) == len(bb[b]) == 1:
                    fa, fb = self.a.functions[a], self.b.functions[b]
                    conf = 'exact-bytes' if fa['exact'] == fb['exact'] else 'masked-equal'
                    added += self.add(a, b, conf, f'callgraph propagation round {iteration+1}, {len(witnesses)} positional witnesses; whole masked range equal')
            # Resolve remaining duplicate fingerprints using known outgoing
            # callees, checking all already-matched transfers for consistency.
            by_mask = collections.defaultdict(list)
            for b,fb in self.b.functions.items():
                if b not in self.used and fb['masked'] is not None:
                    by_mask[fb['masked']].append(b)
            reverse = []
            for a,fa in self.a.functions.items():
                if a in self.matches or fa['masked'] is None:
                    continue
                known = [(k,self.matches[t][0]) for k,t in enumerate(fa['calls']) if t in self.matches]
                if not known:
                    continue
                candidates = [b for b in by_mask[fa['masked']]
                              if len(self.b.functions[b]['calls']) == len(fa['calls'])
                              and all(self.b.functions[b]['calls'][k] == t for k,t in known)]
                if len(candidates) == 1:
                    reverse.append((a,candidates[0],len(known)))
            unique_b = collections.Counter(b for a,b,n in reverse)
            for a,b,n in reverse:
                if unique_b[b] == 1:
                    conf = 'exact-bytes' if self.a.functions[a]['exact'] == self.b.functions[b]['exact'] else 'masked-equal'
                    added += self.add(a,b,conf,f'callgraph outgoing-callee constraints round {iteration+1}; {n} known transfers, whole masked range equal')
            print(f'PROPAGATE {iteration+1} added={added} total={len(self.matches)}', flush=True)
            if not added:
                break

    def alignment(self, a, b):
        ia, ib = self.a.instructions(a), self.b.instructions(b)
        if [i[1] for i in ia] == [i[1] for i in ib]:
            return ia,ib,[(k,k,len(ia)) for k in range(len(ia))]
        sm = difflib.SequenceMatcher(None, [i[1] for i in ia], [i[1] for i in ib], autojunk=False)
        pairs = []
        for block in sm.get_matching_blocks():
            for off in range(block.size):
                pairs.append((block.a+off, block.b+off, block.size))
        return ia, ib, pairs

    def targeted(self, sites):
        """Find changed host routines using bounded location/string candidates.

        These remain anchored for human review, regardless of high similarity.
        No constant address delta is ever emitted as a final site mapping.
        """
        strings = collections.defaultdict(set)
        for b,f in self.b.functions.items():
            for s in f['strings']:
                strings[s].add(b)
        targets = {self.a.owner(int(s['base_va'],16)) for s in sites}
        targets.discard(None)
        for iteration in range(3):
            proposals = []
            anchors = sorted(self.matches)
            for a in sorted(targets - self.matches.keys()):
                fa = self.a.functions[a]
                candidates = set()
                for s in fa['strings']:
                    candidates.update(strings[s])
                index = bisect.bisect_left(anchors,a)
                lo = anchors[index-1] if index else None
                hi = anchors[index] if index < len(anchors) else None
                bounds = None
                if lo and hi and a-lo < 0x20000 and hi-a < 0x20000:
                    blo,bhi = self.matches[lo][0],self.matches[hi][0]
                    if 0 < bhi-blo < 0x20000:
                        candidates.update(self.b.starts[bisect.bisect_right(self.b.starts,blo):bisect.bisect_left(self.b.starts,bhi)])
                        bounds = [hx(lo),hx(hi),hx(blo),hx(bhi)]
                scored = []
                for b in sorted(candidates-self.used):
                    ratio = self.similarity(a,b)
                    if ratio >= .40:
                        scored.append((ratio,b))
                scored.sort(reverse=True)
                self.review_candidates[a] = [dict(whiplash_function=hx(b),similarity=round(score,4)) for score,b in scored[:3]]
                if not scored:
                    continue
                score,b = scored[0]
                runner = scored[1][0] if len(scored)>1 else 0
                shared = sorted(set(fa['strings']) & set(self.b.functions[b]['strings']))
                known = {self.matches[t][0] for t in fa['calls'] if t in self.matches}
                overlap = len(known & set(self.b.functions[b]['calls']))
                threshold = .75 if shared or overlap >= 2 else .90
                if score >= threshold and score-runner >= .07:
                    proposals.append((a,b,score,runner,shared,overlap,bounds,len(candidates)))
            counts = collections.Counter(p[1] for p in proposals)
            added = 0
            for a,b,score,runner,shared,overlap,bounds,n in proposals:
                if counts[b] == 1:
                    added += self.add(a,b,'anchored',f'targeted changed-function alignment; similarity={score:.4f}, runner_up={runner:.4f}, candidates={n}, shared_strings={shared!r}, known_callees={overlap}, neighbor_bounds={bounds!r}; manual review required')
            print(f'TARGETED {iteration+1} added={added}',flush=True)
            if not added:
                break

    def site_map(self, sites):
        # Reference mappings must agree across all aligned matched-function pairs.
        needed = {int(s['base_va'], 16) for s in sites
                  if s['kind'] == 'data' or self.a.owner(int(s['base_va'],16)) is None}
        candidates = collections.defaultdict(lambda: collections.defaultdict(list))
        for a, (b, conf, method) in self.matches.items():
            refs = self.a.functions[a]['refs']
            if not any(t in needed for _, _, t in refs):
                continue
            ia, ib, pairs = self.alignment(a, b)
            for x, y, block in pairs:
                if len(ia[x][2]) != len(ib[y][2]):
                    continue
                for ta, tb in zip(ia[x][2], ib[y][2]):
                    if ta in needed and block >= 3:
                        candidates[ta][tb].append(dict(base_function=hx(a), whiplash_function=hx(b),
                                                      base_instruction=hx(ia[x][0]), whiplash_instruction=hx(ib[y][0]),
                                                      function_confidence=conf, equal_block_instructions=block))
        result = []
        for site in sites:
            va = int(site['base_va'], 16)
            row = dict(site, whiplash_va=None, confidence='unmatched', method='no unique verified correspondence')
            if site['kind'] == 'image-base':
                row.update(whiplash_va=hx(self.b.base), confidence='exact-bytes', method='PE OptionalHeader.ImageBase equality')
            elif site['kind'] == 'data':
                cc = candidates[va]
                if va == 0x18247AF00 and not cc and len(candidates[0x18245AF00]) == 1:
                    origin,evidence = next(iter(candidates[0x18245AF00].items()))
                    row.update(whiplash_va=hx(origin+0x20000),confidence='anchored',
                               method='derived guard end: code-referenced static grid base + 128 KiB; guard upper bound must likewise be rederived as mapped grid + 0x10000000',
                               evidence=evidence,derived_from=dict(base_va='0x18245AF00',offset='0x20000'))
                if len(cc) == 1:
                    target, evidence = next(iter(cc.items()))
                    row.update(whiplash_va=hx(target), confidence='anchored', method='aligned code reference targets; all observed mapped xrefs agree', evidence=evidence)
                elif cc:
                    row.update(method='conflicting aligned xref targets; manual review required', candidates={hx(k): v for k,v in cc.items()})
            elif site['kind'] == 'code' and self.a.owner(va) is None:
                cc = candidates[va]
                if len(cc) == 1:
                    target, evidence = next(iter(cc.items()))
                    # Supplemental leaf entry: direct target correspondence must
                    # also preserve all masked instructions through its first exit.
                    def leaf(image, entry):
                        ins = image.instructions(entry, entry+4096)
                        for k,i in enumerate(ins):
                            if i[4].startswith(('ret', 'jmp ')):
                                return ins[:k+1]
                        return []
                    ia, ib = leaf(self.a,va), leaf(self.b,target)
                    if ia and ib and [i[1] for i in ia] == [i[1] for i in ib]:
                        row.update(whiplash_va=hx(target), confidence='anchored',
                                   method='leaf outside .pdata: unique aligned direct-reference target plus equal masked sequence through first exit',
                                   evidence=evidence, leaf_proof=dict(instructions=len(ia),base_end=hx(ia[-1][0]+len(ia[-1][5])),
                                                                  whiplash_end=hx(ib[-1][0]+len(ib[-1][5]))))
                if not row['whiplash_va']:
                    row['method'] = 'leaf outside .pdata: no unique aligned target with equal masked sequence'
                    if cc:
                        row['candidates'] = {hx(k):v for k,v in cc.items()}
            else:
                owner = self.a.owner(va)
                if owner in self.matches:
                    target, conf, method = self.matches[owner]
                    if va == owner:
                        row.update(whiplash_va=hx(target), confidence=conf, method=method)
                    else:
                        ia, ib, pairs = self.alignment(owner, target)
                        hit = next(((x,y,n) for x,y,n in pairs if ia[x][0] == va), None)
                        if hit:
                            x, y, n = hit
                            # A singleton instruction is insufficient offset proof.
                            if n >= 3:
                                aligned = {(p,q) for p,q,_ in pairs}
                                before = 0
                                while before < 3 and (x-before-1,y-before-1) in aligned:
                                    before += 1
                                after = 1
                                while after < 4 and (x+after,y+after) in aligned:
                                    after += 1
                                sa, sb = ia[x-before:x+after], ib[y-before:y+after]
                                equal = [i[1] for i in sa] == [i[1] for i in sb]
                                row.update(whiplash_va=hx(ib[y][0]), confidence=conf if equal else 'anchored',
                                           method='instruction alignment in matched .pdata function; ' + method,
                                           offset_proof=dict(base_function=hx(owner), whiplash_function=hx(target),
                                                             base_offset=hx(va-owner), whiplash_offset=hx(ib[y][0]-target),
                                                             equal_block_instructions=n, surrounding_masked_equal=equal,
                                                             base=[dict(va=hx(i[0]), masked=i[1].hex(), asm=i[4]) for i in sa],
                                                             whiplash=[dict(va=hx(i[0]), masked=i[1].hex(), asm=i[4]) for i in sb]))
                        else:
                            row['method'] = 'containing function matched, but instruction has no masked-equal alignment'
                if owner is None:
                    row['method'] = 'executable address outside .pdata ranges (leaf/orphan); not guessed'
            if row['confidence'] == 'unmatched':
                owner = self.a.owner(va)
                if owner in self.review_candidates:
                    row['review_candidates'] = self.review_candidates[owner]
            result.append(row)
        return result


def excerpt(image, va):
    if va is None:
        return ['(no candidate)']
    sec = image.section(va)
    if sec is None:
        return ['(outside sections)']
    if not sec.Characteristics & 0x20000000:
        return [f'{hx(va)} data: {image.bytes(va, 32).hex(" ")}']
    owner = image.owner(va)
    ins = image.instructions(owner) if owner else image.instructions(va, va+64)
    k = next((n for n,i in enumerate(ins) if i[0] >= va), 0)
    return [f'{hx(i[0])} {i[5].hex():24} {i[4]}' for i in ins[max(0,k-2):k+5]]


def report(out, matcher, rows, stats):
    lines = ['# Edition mapping review', '', '## Statistics', '', '```json', json.dumps(stats, indent=2), '```', '',
             'Confidence describes binary correspondence only; no ABI/layout or runtime validation is implied.',
             'Data targets remain anchored even when their referring code is masked-equal.',
             'Unmatched addresses are intentionally not populated from address deltas.', '',
             '## All sites', '', '| Base VA | Whiplash VA | Kind | Confidence | First source |', '| --- | --- | --- | --- | --- |']
    for r in rows:
        ref = r['references'][0]
        lines.append(f'| {r["base_va"]} | {r["whiplash_va"] or "unmatched"} | {r["kind"]} | {r["confidence"]} | {ref["file"]}:{ref["line"]} |')
    lines += ['', '## Deterministic random sample: 30 exact whole-function matches', '', 'Seed: 20261212. Full raw range equality asserted independently; complete disassembly below.', '']
    exact = [(a,b) for a,(b,c,m) in matcher.matches.items() if c == 'exact-bytes']
    sample = random.Random(20261212).sample(sorted(exact), min(30,len(exact)))
    for a,b in sample:
        assert matcher.a.bytes(a,matcher.a.ends[a]-a) == matcher.b.bytes(b,matcher.b.ends[b]-b)
        lines += [f'### {hx(a)} -> {hx(b)}', '', '| Base | Whiplash |', '| --- | --- |']
        left = [f'{hx(i[0])} {i[5].hex():24} {i[4]}' for i in matcher.a.instructions(a)]
        right = [f'{hx(i[0])} {i[5].hex():24} {i[4]}' for i in matcher.b.instructions(b)]
        for x,y in __import__('itertools').zip_longest(left,right,fillvalue=''):
            lines.append(f'| `{x}` | `{y}` |')
        lines.append('')
    lines += ['## Every site below masked-equal', '', 'Unmatched sites have no proposed counterpart; the right excerpt is absent intentionally.', '']
    for r in rows:
        if r['confidence'] in ('exact-bytes','masked-equal'):
            continue
        va = int(r['base_va'],16)
        target = int(r['whiplash_va'],16) if r['whiplash_va'] else None
        lines += [f'### {r["base_va"]} -> {r["whiplash_va"] or "unmatched"} ({r["confidence"]})', '', r['method'], '', 'Base:', '```', *excerpt(matcher.a,va), '```', 'Whiplash:', '```', *excerpt(matcher.b,target), '```', '']
        if r.get('candidates'):
            for candidate,evidence in r['candidates'].items():
                lines += [f'Unresolved candidate {candidate}, {len(evidence)} referring instruction pair(s):',
                          '```',*excerpt(matcher.b,int(candidate,16)),'```','']
        elif target is None and r.get('containing_function'):
            owner = int(r['containing_function'],16)
            if owner in matcher.matches:
                counterpart = matcher.matches[owner][0]
                lines += [f'Matched containing function {hx(counterpart)} (entry excerpt, not a site mapping):',
                          '```',*excerpt(matcher.b,counterpart),'```','']
        for candidate in r.get('review_candidates',[]):
            counterpart = int(candidate['whiplash_function'],16)
            lines += [f'Rejected function candidate {hx(counterpart)}, similarity {candidate["similarity"]} (entry excerpt; not a site mapping):',
                      '```',*excerpt(matcher.b,counterpart),'```','']
        if r['kind'] == 'data' and r.get('evidence'):
            e = r['evidence'][0]
            lines += ['Referring instruction pair:', '```', *excerpt(matcher.a,int(e['base_instruction'],16)), '---',
                      *excerpt(matcher.b,int(e['whiplash_instruction'],16)), '```', '']
    (out/'review.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, default=ROOT/'build/ida/PreyDll.dll')
    p.add_argument('--whiplash', type=Path, default=Path(DEFAULT_MC))
    p.add_argument('--out', type=Path, default=ROOT/'build/edition')
    p.add_argument('--reuse-function-map', action='store_true',
                   help='reuse saved function correspondences after checking image hashes; re-extract sites and render reports')
    args = p.parse_args()
    start = time.perf_counter()
    args.out.mkdir(parents=True,exist_ok=True)
    a,b = Image(args.base),Image(args.whiplash)
    sites, excluded, snapshots = extract_sites(a)
    dump(args.out/'base_sites.json',dict(schema_version=VERSION, base_sha256=a.sha, sites=sites,
                                       excluded=excluded, source_sha256_normalized_newlines=snapshots,
                                       extraction='Conservative lexical inventory including comments, diagnostics and copied code; grouped by VA. Requested tool portions scoped by semantic markers; hand patches located structurally.'))
    for im in (a,b):
        im.analyze(args.out)
    m = Matcher(a,b)
    reused_runtime = None
    if args.reuse_function_map:
        prior = json.loads((args.out/'whiplash_map.json').read_text())
        assert prior['base_sha256'] == a.sha and prior['whiplash_sha256'] == b.sha, 'saved map image hash mismatch'
        prior_functions = json.loads((args.out/'function_map.json').read_text())
        assert prior_functions['stats'] == prior['stats'], 'inconsistent saved maps'
        for r in prior_functions['functions']:
            assert m.add(int(r['base_va'],16),int(r['whiplash_va'],16),r['confidence'],r['method']), 'non-bijective saved map'
        reused_runtime = prior['stats'].get('function_matching_runtime_seconds',prior['stats']['runtime_seconds'])
        m.targeted(sites)
    else:
        m.run()
        m.targeted(sites)
    rows = m.site_map(sites)
    stats = dict(base_pdata_ranges=len(a.ranges),whiplash_pdata_ranges=len(b.ranges),
                 uniquely_matched_base_functions=len(m.matches),
                 uniquely_matched_base_percent=100*len(m.matches)/len(a.ranges),
                 function_confidence=dict(collections.Counter(v[1] for v in m.matches.values())),
                 sites=len(rows), source_references=sum(len(r['references']) for r in rows),
                 site_confidence=dict(collections.Counter(r['confidence'] for r in rows)),
                 runtime_seconds=round(time.perf_counter()-start,3))
    if reused_runtime is not None:
        stats['function_matching_runtime_seconds'] = reused_runtime
    dump(args.out/'whiplash_map.json',dict(schema_version=VERSION,base_sha256=a.sha,whiplash_sha256=b.sha,
                                        stats=stats,sites=rows,unmatched=[r['base_va'] for r in rows if r['confidence']=='unmatched']))
    dump(args.out/'function_map.json',dict(stats=stats,functions=[dict(base_va=hx(a),whiplash_va=hx(b),confidence=c,method=d) for a,(b,c,d) in sorted(m.matches.items())]))
    report(args.out,m,rows,stats)
    history = args.out/'runtime_history.json'
    runs = json.loads(history.read_text()) if history.exists() else []
    runs.append(dict(stats=stats,base_sha256=a.sha,whiplash_sha256=b.sha,
                     script_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()))
    dump(history,runs)
    print(json.dumps(stats,indent=2),flush=True)


if __name__ == '__main__':
    main()
