"""localflags: re-emit the lifted Prey units with the guest flags in locals (wiki notes 02/12/19).

The canonical lift keeps CF/ZF/SF/OF/PF/AF in `CPU *c`: every `test`, `cmp`, `add rsp` computes all
six (parity included) and stores them, because a store to `c` can never be proven dead.  This pass
does not translate the x86 code again.  It takes the generated, field-proven statements and gives
each lifted function a local copy of the flags:

  * entry:    FL lf = {c->cf, ...}      (loads; the compiler drops the unused ones)
  * body:     c->cf -> lf.cf, flags_add(c, ...) -> lf_flags_add(&lf, ...)   (localflags64.h)
  * calls:    after a call (lifted function, dispatch_site, dispatch) the locals are reloaded from
              `c`, so a callee that leaves flags behind is seen exactly as before
  * exits:    before every transfer to other code (tail jump, fall-through into the next fragment,
              indirect jump, switch default) the locals are stored back into `c`
  * ret:      `c->rsp += N; return;` stores nothing: flags are not an output of a Win64 function

Select Whiplash with `--edition whiplash` before the subcommand. Its header and
units stay under build/whiplash-localflags-r/src; base native substitutions are disabled.

Exactness: the only difference to the original is that flags are not stored at a `ret` or across a
call into the callee.  Win64 code never passes flags into a call or out of a return (MSVC, the CRT
and every hand-written routine of this DLL define flags before reading them); everything else is the
same statements in the same order.  Functions with ES3_EH_ENTER (a setjmp in the body) are copied
unchanged.

    python -X utf8 -B tools/localflags.py header            # native/runtime64/localflags64.h
    python -X utf8 -B tools/localflags.py units [--jobs N]  # generated/preydll -> build/localflags/src
    python -X utf8 -B tools/localflags.py check UNIT        # transform one unit, print statistics

--restrict (output build/localflags-r/src): also `CPU *restrict c` in every lifted definition, every
declaration taking `CPU *c` marked noescape (recomp_funcs_ne.h, CPU_NOESCAPE of cpu64.h), guest
memory accesses rd8..rd64/wr8..wr64 volatile (the original re-reads shared memory on purpose: spin
waits, lock-free lists; without volatile a restrict body could hoist such a load out of its loop)
and RECOMP_TODO passing `c` (guest_unsupported_cpu).  The compiler then keeps guest registers in
host registers across guest loads and stores and drops register stores that a later one replaces.
Units that read the CPU through prey_cpu (the Z-buffer guard of the occlusion paint loops) keep the
plain pointer.
"""
import argparse
import concurrent.futures
import hashlib
import os
import re
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / 'native' / 'runtime64'
GENERATED = ROOT / 'generated' / 'preydll'
OUT = ROOT / 'build' / 'localflags' / 'src'
OUT_RESTRICT = ROOT / 'build' / 'localflags-r' / 'src'
RESTRICT = False   # set by main() before the workers start (inherited through the process pool args)
# Units whose code reads the CPU behind the back of `c`: the Z-buffer guard labels (cpu64.h
# prey_zbuf_oob reads prey_cpu->rip; prey_occl_note rewrites loop registers through prey_cpu).
NO_RESTRICT_MARKERS = ('L_00018023BF20:', 'L_00018023C9F0:', 'L_00018023CD90:', 'prey_cpu')
RESTRICT_PRELUDE = '''/* tools/localflags.py --restrict */
#define CPU_NOESCAPE __attribute__((noescape))
#define RECOMP_TODO(va, text) guest_unsupported_cpu(c, (va), (text))'''
RESTRICT_AFTER = '''void guest_unsupported_cpu(CPU *c CPU_NOESCAPE, uint64_t va, const char *text);
/* Guest memory: volatile, at the place of the instruction (see tools/localflags.py). */
static inline __attribute__((always_inline)) uint8_t  lfv_rd8 (uint64_t a) { return *(volatile uint8_t  *)(uintptr_t)a; }
static inline __attribute__((always_inline)) uint16_t lfv_rd16(uint64_t a) { return *(volatile uint16_t *)(uintptr_t)a; }
static inline __attribute__((always_inline)) uint32_t lfv_rd32(uint64_t a) { return *(volatile uint32_t *)(uintptr_t)a; }
static inline __attribute__((always_inline)) uint64_t lfv_rd64(uint64_t a) { return *(volatile uint64_t *)(uintptr_t)a; }
static inline __attribute__((always_inline)) void lfv_wr8 (uint64_t a, uint8_t  v) { *(volatile uint8_t  *)(uintptr_t)a = v; }
static inline __attribute__((always_inline)) void lfv_wr16(uint64_t a, uint16_t v) { *(volatile uint16_t *)(uintptr_t)a = v; }
static inline __attribute__((always_inline)) void lfv_wr32(uint64_t a, uint32_t v) { *(volatile uint32_t *)(uintptr_t)a = v; }
static inline __attribute__((always_inline)) void lfv_wr64(uint64_t a, uint64_t v) { *(volatile uint64_t *)(uintptr_t)a = v; }
#define rd8(a) lfv_rd8(a)
#define rd16(a) lfv_rd16(a)
#define rd32(a) lfv_rd32(a)
#define rd64(a) lfv_rd64(a)
#define wr8(a, v) lfv_wr8((a), (v))
#define wr16(a, v) lfv_wr16((a), (v))
#define wr32(a, v) lfv_wr32((a), (v))
#define wr64(a, v) lfv_wr64((a), (v))'''
FUNC_DEF_PLAIN = re.compile(r'^void (\w+)\(CPU \*c\)$')
DECL_CPU = re.compile(r'^(\s*(?:extern\s+)?(?:__attribute__\(\([^)]*\)\)\s*)*void \w+\()CPU \*c(\);.*)$')
HEADER = RUNTIME / 'localflags64.h'

FLAGS = ('cf', 'zf', 'sf', 'of', 'pf', 'af')
# Helpers of cpu64.h that read or write flags.  "mixed" ones also touch registers and keep `c`.
FLAG_ONLY = ('flags_logicz', 'flags_add', 'flags_sub', 'flags_adc', 'flags_sbb', 'flags_incs', 'flags_decs',
             'op_shl', 'op_shr', 'op_sar', 'op_rol', 'op_ror', 'op_shld', 'op_shrd',
             'op_bt', 'op_bts', 'op_btr', 'op_btc', 'bitscan_undef_flags', 'op_bsf', 'op_bsr',
             'sse_compare', 'eflags_pack', 'eflags_unpack')
MIXED = ('guest_cmpxchg16b',)
# Direct call sites and tail jumps (fall-through into a .pdata fragment) of lifted functions that a
# native kernel stands for (android/host/prey_native.c): the host entry runs the kernel or, when the
# kernels are off, the lifted body.
NATIVE_CALLS = {'L_0001810826D0': 'prey_native_call_1810826D0',   # cryMemcpy
                'L_000180A94700': 'prey_native_call_180A94700',   # AddJob profile-event name
                'L_0001802423CD': 'prey_native_call_1802423CD',   # coverage buffer reprojection loops
                'L_0001802426E5': 'prey_native_call_1802426E5',   # coverage buffer 3x3 dilation loops
                'L_000181AD10CC': 'prey_native_call_181AD10CC',   # Wwise look-ahead peak limiter loop
                'L_00018023CFC8': 'prey_native_call_18023CFC8'}   # coverage buffer triangle test scan
# Regions inside a lifted function that a native kernel stands for: (first instruction, exit label,
# host entry).  The region moves into its own lifted function R_<va> (same statements, `goto exit`
# becomes `return`), which is the fallback and the self-test reference; the function itself calls
# the host entry and continues at the exit label.  The region must be single-entry (no label in it
# is referenced from outside) and leave only through the exit label.
NATIVE_REGIONS = {'L_000180241360': ('0001802413A0', 'L_000180241460', 'prey_native_region_1802413A0')}  # coverage merge


# ------------------------------------------------------------------------------------------------
# localflags64.h: the helpers above, mechanically retargeted at an FL.
def helper_sources():
    src = (RUNTIME / 'cpu64.h').read_text(encoding='utf-8')
    found = {}
    for m in re.finditer(r'static inline ([^;{()]*?)\b(\w+)\s*\(([^)]*)\)\s*\{', src):
        name = m.group(2)
        if name not in FLAG_ONLY and name not in MIXED:
            continue
        depth, i = 1, m.end()
        while depth:
            if src[i] == '{':
                depth += 1
            elif src[i] == '}':
                depth -= 1
            i += 1
        found[name] = (m.group(1), m.group(3), src[m.end():i - 1])
    missing = set(FLAG_ONLY) | set(MIXED)
    missing -= set(found)
    if missing:
        raise SystemExit('localflags: helpers not found in cpu64.h: %s' % sorted(missing))
    # Every other static inline of cpu64.h must leave the flags alone (or this pass is incomplete).
    for m in re.finditer(r'static inline [^;{()]*?\b(\w+)\s*\(([^)]*)\)\s*\{', src):
        name = m.group(1)
        if name in found:
            continue
        depth, i = 1, m.end()
        while depth:
            if src[i] == '{':
                depth += 1
            elif src[i] == '}':
                depth -= 1
            i += 1
        if re.search(r'\bc->(cf|zf|sf|of|pf|af)\b', src[m.end():i - 1]):
            raise SystemExit('localflags: unlisted cpu64.h helper touches flags: ' + name)
    return found


EDITION = "base"
SHAPES = json.loads((ROOT / 'config/prey_native_shapes.json').read_text())[EDITION]
BASE_NATIVE_CALLS = dict(NATIVE_CALLS)
BASE_NATIVE_REGIONS = dict(NATIVE_REGIONS)
BASE_NO_RESTRICT_MARKERS = NO_RESTRICT_MARKERS


def configure(edition="base"):
    global GENERATED, OUT, OUT_RESTRICT, HEADER, EDITION, NATIVE_CALLS, NATIVE_REGIONS, NO_RESTRICT_MARKERS, SHAPES
    from prey_editions import edition as get_edition
    selected = get_edition(edition)
    EDITION = edition
    SHAPES = json.loads((ROOT / 'config/prey_native_shapes.json').read_text())[edition]
    GENERATED = selected["generated"]
    OUT_RESTRICT = selected["restricted"]
    OUT = ROOT / 'build' / ('whiplash-localflags' if edition == 'whiplash' else 'localflags') / 'src'
    NATIVE_CALLS = dict(BASE_NATIVE_CALLS)
    NATIVE_REGIONS = dict(BASE_NATIVE_REGIONS)
    NO_RESTRICT_MARKERS = BASE_NO_RESTRICT_MARKERS
    HEADER = RUNTIME / 'localflags64.h'
    if edition == "whiplash":
        OUT_RESTRICT.mkdir(parents=True, exist_ok=True)
        HEADER = OUT_RESTRICT / 'localflags64.h'
        # Complete masked ranges and dependencies checked by
        # tools/whiplash_feature_audit.py; host self-tests use this edition.
        NATIVE_CALLS = dict(zip(
            ('L_0001810A5E00', 'L_000180AB1DE0', 'L_00018025B8DD',
             'L_00018025BBF5', 'L_000181C0033C', 'L_0001802564D8'),
            BASE_NATIVE_CALLS.values()))
        NATIVE_REGIONS = {'L_00018025A870': ('00018025A8B0', 'L_00018025A970', 'prey_native_region_1802413A0')}
        NO_RESTRICT_MARKERS = ('prey_cpu',) + tuple('L_'+pc+':' for pc in SHAPES['guard_loops'])


def make_header():
    found = helper_sources()
    out = ['/* generated by tools/localflags.py from cpu64.h - do not edit */',
           '#pragma once', '#include "cpu64.h"', '',
           '/* The guest flags of one lifted function, kept in locals (tools/localflags.py). */',
           'typedef struct { uint64_t cf, zf, sf, of, pf, af; } FL;',
           '#define LF_DECL(c) FL lf = {(c)->cf, (c)->zf, (c)->sf, (c)->of, (c)->pf, (c)->af}',
           '#define LF_SPILL(c) ((c)->cf = lf.cf, (c)->zf = lf.zf, (c)->sf = lf.sf, (c)->of = lf.of, (c)->pf = lf.pf, (c)->af = lf.af)',
           '#define LF_RELOAD(c) (lf.cf = (c)->cf, lf.zf = (c)->zf, lf.sf = (c)->sf, lf.of = (c)->of, lf.pf = (c)->pf, lf.af = (c)->af)',
           '']
    names = list(FLAG_ONLY + MIXED)
    # Callees first: flags_incs/decs use flags_add/sub, op_bsf/bsr use bitscan_undef_flags.
    order = sorted(names, key=lambda n: (n in ('flags_incs', 'flags_decs', 'op_bsf', 'op_bsr'), names.index(n)))
    for name in order:
        ret, params, body = found[name]
        params = params.strip()
        if name in MIXED:
            if not params.startswith('CPU *c'):
                raise SystemExit('localflags: unexpected signature of ' + name)
            params = 'CPU *c, FL *f' + params[len('CPU *c'):]
        else:
            if not params.startswith('CPU *c'):
                raise SystemExit('localflags: unexpected signature of ' + name)
            rest = params[len('CPU *c'):]
            params = 'FL *f' + rest
            if re.search(r'\bc->(?!cf|zf|sf|of|pf|af)\w', body):
                raise SystemExit('localflags: %s touches registers; list it in MIXED' % name)
        body = re.sub(r'\bc->(cf|zf|sf|of|pf|af)\b', r'f->\1', body)
        for callee in FLAG_ONLY:
            body = re.sub(r'\b%s\(c\b' % callee, 'lf_%s(f' % callee, body)
        if re.search(r'\bc\b', body) and name not in MIXED:
            raise SystemExit('localflags: %s still refers to c' % name)
        out.append('static inline __attribute__((always_inline)) %s lf_%s(%s) {%s}' % (ret.strip() + ' ' if not ret.endswith(' ') else ret, name, params, body))
        out.append('')
    text = '\n'.join(out).replace('  lf_', ' lf_')
    HEADER.write_text(text, encoding='utf-8')
    print('LOCALFLAGS_HEADER %s helpers=%d sha256=%s' % (HEADER, len(order), hashlib.sha256(text.encode()).hexdigest()[:16]))


# ------------------------------------------------------------------------------------------------
# Units.
FUNC = re.compile(r'^void (L_[0-9A-F]{12}|\w+)\(CPU \*c\)$')
FLAG_TOKEN = re.compile(r'\bc->(cf|zf|sf|of|pf|af)\b')
HELPER = re.compile(r'\b(' + '|'.join(FLAG_ONLY) + r')\(c\b')
MIXED_CALL = re.compile(r'\b(' + '|'.join(MIXED) + r')\(c\b')
COMMENT = re.compile(r'(\s*/\* [0-9A-F]{12}: .*\*/\s*)$')
RESIDUAL = re.compile(r'\bc->(cf|zf|sf|of|pf|af)\b|\b(' + '|'.join(FLAG_ONLY + MIXED) + r')\(c\b')
RET = re.compile(r'^c->rsp \+= \d+; (ES3_EH_LEAVE\(\); )?return;$')
RETF = re.compile(r'^/\* retf: far frame unwound by the caller \*/ (ES3_EH_LEAVE\(\); )?return;$')
# Statements that call other code which may read or leave flags in `c`.
CALLS = re.compile(r'\b(L_[0-9A-F]{12}|dispatch|dispatch_site|dispatch_jmp|do_cpuid)\(c\b|\bprey_\w+\(c\b')


def transform_body(lines, stats):
    """lines: the statements between '{' and '}' of one function.  Returns the new lines or None."""
    text = '\n'.join(lines)
    if 'ES3_EH_ENTER' in text or '_setjmp' in text:
        stats['eh_skipped'] += 1
        return None
    if not (FLAG_TOKEN.search(text) or HELPER.search(text) or MIXED_CALL.search(text)):
        stats['no_flags'] += 1
        return None
    out = ['    LF_DECL(c);']
    for raw in lines:
        m = COMMENT.search(raw)
        code, tail = (raw[:m.start()], m.group(1)) if m else (raw, '')
        stripped = code.strip()
        indent = code[:len(code) - len(code.lstrip())]
        if not stripped or (stripped.startswith('/*') and stripped.endswith('*/') and '*/' not in stripped[2:-2]):
            out.append(raw)
            continue
        new = FLAG_TOKEN.sub(lambda t: 'lf.' + t.group(1), stripped)
        new = HELPER.sub(lambda t: 'lf_' + t.group(1) + '(&lf', new)
        new = MIXED_CALL.sub(lambda t: 'lf_' + t.group(1) + '(c, &lf', new)
        is_return = 'return;' in new
        if is_return and not (RET.match(new) or RETF.match(new)):
            # A transfer to other code: spill the flags right before control leaves.  The shapes:
            #   L_X(c); return;              if (cond) { L_X(c); return; }
            #   dispatch(c, N); return;      default: { ... dispatch_site(c, _ind, &_site); } return;
            #   c->rcx--; if (...) { L_X(c); return; }      { ... dispatch_jmp(c, ...); return; }
            m2 = re.search(r'(\{\s*)?(L_[0-9A-F]{12}\(c\)|dispatch\(c|dispatch_jmp\(c|\{ static uint64_t _site; dispatch_site\(c|\{ uint64_t target = pop64\(c\); dispatch_jmp\(c)', new)
            if m2:
                at = m2.start(2)
                new = new[:at] + 'LF_SPILL(c); ' + new[at:]
                stats['spills'] += 1
            else:
                # Any other return (patched text): spill in front of the whole statement.
                new = 'LF_SPILL(c); ' + new
                stats['spills_other'] += 1
        elif CALLS.search(new) and not is_return:
            # A call: the callee's flags become ours afterwards (a no-op when nothing reads them).
            if new.endswith('}') or new.endswith(';'):
                new = new + ' LF_RELOAD(c);'
                stats['reloads'] += 1
            else:
                raise ValueError('call statement without an end: ' + stripped[:80])
        elif 'goto _ljump' in new or new.startswith('_ljump:') or new.startswith('switch (_ind)') or new.startswith('case ') or new.startswith('default:'):
            pass
        if RESIDUAL.search(re.sub(r'LF_(DECL|SPILL|RELOAD)\(c\)', '', new)):
            raise ValueError('flag access left in c: ' + new[:120])
        out.append(indent + native_rename(new, stats) + tail)
    # A body that can fall off its end returns to the caller like a `ret` would; nothing to store.
    stats['transformed'] += 1
    return out


def native_rename(code, stats):
    """Calls and tail jumps to a lifted body that a native kernel stands for go to its host entry."""
    for lifted, native in NATIVE_CALLS.items():
        if lifted + '(c)' in code:
            code = code.replace(lifted + '(c)', native + '(c)')
            stats['native_calls'] += 1
    return code


LABEL_DEF = re.compile(r'^\s*(L_[0-9A-F]{12}):\s*$')
GOTO = re.compile(r'\bgoto (L_[0-9A-F]{12});')


def extract_regions(lines, stats):
    """NATIVE_REGIONS: move each region into R_<va>(CPU *c) next to its function (see above)."""
    out, i, n = [], 0, len(lines)
    while i < n:
        m = FUNC.match(lines[i])
        if not (m and m.group(1) in NATIVE_REGIONS and i + 1 < n and lines[i + 1] == '{'):
            out.append(lines[i])
            i += 1
            continue
        start_va, exit_label, host = NATIVE_REGIONS[m.group(1)]
        j = i + 2
        while j < n and lines[j] != '}':
            j += 1
        body = lines[i + 2:j]
        first = next((k for k, l in enumerate(body) if '/* %s:' % start_va in l), None)
        end = next((k for k, l in enumerate(body) if LABEL_DEF.match(l) and LABEL_DEF.match(l).group(1) == exit_label), None)
        if first is None or end is None or end <= first:
            raise ValueError('native region %s/%s not found in %s' % (start_va, exit_label, m.group(1)))
        region, rest = body[first:end], body[:first] + body[end:]
        inside = {LABEL_DEF.match(l).group(1) for l in region if LABEL_DEF.match(l)}
        for l in region:
            for target in GOTO.findall(l):
                if target not in inside and target != exit_label:
                    raise ValueError('native region %s leaves through %s' % (start_va, target))
            if 'return;' in l or 'dispatch' in l or re.search(r'\bL_[0-9A-F]{12}\(c\)', l):
                raise ValueError('native region %s transfers control: %s' % (start_va, l.strip()[:80]))
        for l in rest:
            for target in GOTO.findall(l):
                if target in inside:
                    raise ValueError('native region %s entered at %s' % (start_va, target))
        name = 'R_' + start_va
        indent = '    '
        out.append(lines[i])
        out.append('{')
        out.extend(body[:first])
        out.append(indent + '/* native region %s..%s: tools/localflags.py NATIVE_REGIONS, %s */' % (start_va, exit_label, name))
        out.append(indent + '%s(c);' % host)
        out.append(indent + 'goto %s;' % exit_label)
        out.extend(body[end:])
        out.append('}')
        out.append('')
        out.append('void %s(CPU *c)' % name)
        out.append('{')
        out.extend(GOTO.sub(lambda t: 'return;' if t.group(1) == exit_label else t.group(0), l) for l in region)
        out.append('}')
        stats['native_regions'] += 1
        i = j + 1
    return out


def primitive_fit_kernel(body):
    """Specialize the call-free mesh-fit leaf. Local XMM lanes can stay in ARM registers
    across indexed guest loads/stores. Preserve every guest stack write and the epilogue."""
    if sum('return;' in l for l in body) != 1 or any('LF_SPILL(' in l or 'dispatch(' in l for l in body):
        raise ValueError('primitive fit is no longer a single-exit leaf')
    out = ['#ifdef __ANDROID__', 'static void prey_arm_primitive_fit(CPU *c)', '{',
           '    XMM xmm[16];', '    memcpy(xmm, c->xmm, sizeof xmm);']
    for line in body:
        line = line.replace('c->xmm[', 'xmm[')
        for op in ('add', 'mul'):
            line = line.replace('guest_' + op + 'ss(', 'fit_' + op + 'ss(')
        if 'return;' in line:
            out.append('    memcpy(c->xmm, xmm, sizeof xmm);')
        out.append(line)
    return out + ['}', '#endif']


def voxel_kernel(body):
    """Keep vector lanes local between the two span updates and the shared epilogue."""
    calls = [l for l in body if 'push64(' in l]
    if (len(calls) != 2 or any(('L_' + SHAPES['voxel_callee'] + '(c); LF_RELOAD(c)') not in l for l in calls)
            or sum('return;' in l for l in body) != 1
            or ('LF_SPILL(c); L_' + SHAPES['voxel_epilogue'] + '(c); return;') not in body[-1]):
        raise ValueError('unexpected voxelizer control flow')
    out = ['#ifdef __ANDROID__', 'int prey_native_voxel_enabled(void);',
           'static void prey_arm_voxel(CPU *restrict c)', '{',
           '    XMM xmm[16];', '    memcpy(xmm, c->xmm, sizeof xmm);']
    for line in body:
        if line in calls or 'return;' in line:
            out.append('    memcpy(c->xmm, xmm, sizeof xmm);')
        line = line.replace('c->xmm[', 'xmm[')
        for op in ('add', 'mul'):
            line = line.replace('guest_' + op + 'ss(', 'fit_' + op + 'ss(')
        out.append(line)
        if 'LF_RELOAD(c)' in line:
            out.append('    memcpy(xmm, c->xmm, sizeof xmm);')
    return out + ['}', '#endif']


def transform_unit(text, stats):
    lines = text.replace('\r\n', '\n').split('\n')
    if any(('void %s(CPU *c)' % f) in text for f in NATIVE_REGIONS):
        lines = extract_regions(lines, stats)
    restrict = RESTRICT and not any(marker in text for marker in NO_RESTRICT_MARKERS)
    if RESTRICT and not restrict:
        stats['restrict_skipped_units'] += 1
    out = []
    i, n = 0, len(lines)
    included = False
    while i < n:
        line = lines[i]
        if not included and line.startswith('#include "cpu64.h"'):
            if restrict:
                out.append(RESTRICT_PRELUDE)
            out.append(line)
            out.append('#include "localflags64.h"')
            included = True
            i += 1
            continue
        if restrict and line.startswith('#include "recomp_funcs.h"'):
            out.append('#include "recomp_funcs_ne.h"')
            out.append(RESTRICT_AFTER)
            i += 1
            continue
        if restrict:
            d = DECL_CPU.match(line)
            if d:
                out.append(d.group(1) + 'CPU *c CPU_NOESCAPE' + d.group(2))
                i += 1
                continue
        m = FUNC.match(line)
        if m and i + 1 < n and lines[i + 1] == '{':
            j = i + 2
            while j < n and lines[j] != '}':
                j += 1
            if j >= n:
                raise ValueError('unterminated function ' + line)
            body = lines[i + 2:j]
            new = transform_body(body, stats)
            if line.startswith(tuple('void L_' + SHAPES[k] + '(' for k in ('fit', 'voxel'))):
                if new is None:
                    raise ValueError('missing transformed primitive fit')
                out.extend(['#ifdef __ANDROID__', 'int prey_native_fit_enabled(void);',
                            # A non-NaN result excludes NaNs in both operands. Only the uncommon
                            # path needs the SSE operand priority and invalid-result correction.
                            'static inline float fit_addss(float a, float b) {',
                            '    float r = a + b;',
                            '    return __builtin_expect(__builtin_isnan(r), 0) ? guest_sse_result(a,b,r) : r;',
                            '}', 'static inline float fit_mulss(float a, float b) {',
                            '    float r = a * b;',
                            '    return __builtin_expect(__builtin_isnan(r), 0) ? guest_sse_result(a,b,r) : r;',
                            '}', '#endif'])
                if SHAPES['voxel'] in line:
                    out.extend(voxel_kernel(new))
                    gate = 'if (prey_native_voxel_enabled()) { prey_arm_voxel(c); return; }'
                else:
                    out.extend(primitive_fit_kernel(new))
                    gate = 'if (prey_native_fit_enabled()) { prey_arm_primitive_fit(c); return; }'
                new = ['#ifdef __ANDROID__', '    ' + gate, '#endif'] + new
            if restrict and FUNC_DEF_PLAIN.match(line):
                out.append(line.replace('(CPU *c)', '(CPU *restrict c)'))
                stats['restrict_functions'] += 1
            else:
                out.append(line)
            out.append('{')
            out.extend(new if new is not None else [native_rename(l, stats) for l in body])
            out.append('}')
            i = j + 1
            continue
        out.append(line)
        i += 1
    if not included:
        raise ValueError('no #include "cpu64.h"')
    if restrict and '#include "recomp_funcs_ne.h"' not in out:
        raise ValueError('restrict unit without #include "recomp_funcs.h"')
    text = '\n'.join(out)
    if ('void L_' + SHAPES['depth'] + '(') in text:
        # Execute the bulk once before each back-edge target. The last group
        # stays lifted to reproduce the exact live-out flags and scratch regs.
        for label, mode in zip(('L_' + va + ':' for va in SHAPES['depth_loops']), (1, 0)):
            if text.count('\n' + label) != 1:
                raise ValueError('missing render depth loop ' + label)
            text = text.replace('\n' + label, '\n#ifdef __ANDROID__\n'
                                '    prey_native_depth_groups(c, %d);\n#endif\n%s' % (mode, label))
        text = text.replace('#include "localflags64.h"', '#include "localflags64.h"\n'
                            '#ifdef __ANDROID__\nvoid prey_native_depth_groups(CPU *, int);\n#endif', 1)
    hosts = list(NATIVE_CALLS.values()) + [h for _, _, h in NATIVE_REGIONS.values()] + ['R_' + v for v, _, _ in NATIVE_REGIONS.values()]
    for native in hosts:
        if native + '(c)' in text:
            decl = 'void %s(CPU *c%s);' % (native, ' CPU_NOESCAPE' if restrict else '')
            text = text.replace('#include "localflags64.h"', '#include "localflags64.h"\n' + decl, 1)
    return text


def one(path, restrict=False):
    global RESTRICT
    RESTRICT = restrict
    stats = {k: 0 for k in ('transformed', 'no_flags', 'eh_skipped', 'spills', 'spills_other', 'reloads', 'native_calls',
                            'native_regions', 'restrict_functions', 'restrict_skipped_units')}
    text = path.read_text(encoding='utf-8')
    new = transform_unit(text, stats)
    dst = (OUT_RESTRICT if restrict else OUT) / path.name
    data = new.encode('utf-8')
    if not dst.exists() or dst.read_bytes() != data:
        tmp = dst.with_suffix('.tmp')
        tmp.write_bytes(data)
        tmp.replace(dst)
    else:
        os.utime(dst, None)   # same text: newer than its source again (compile_lifted.py checks)
    return path.name, stats


def noescape_header():
    """recomp_funcs.h with every `CPU *c` parameter declared noescape (the first declaration is
    the one clang keeps the attribute of), next to the restrict units."""
    src = (GENERATED / 'recomp_funcs.h').read_text(encoding='utf-8')
    count = src.count('(CPU *c);')
    text = src.replace('(CPU *c);', '(CPU *c __attribute__((noescape)));')
    dst = OUT_RESTRICT / 'recomp_funcs_ne.h'
    if not dst.exists() or dst.read_text(encoding='utf-8') != text:
        dst.write_text(text, encoding='utf-8')
    return count


def units(jobs, restrict=False, edition="base"):
    out_dir = OUT_RESTRICT if restrict else OUT
    out_dir.mkdir(parents=True, exist_ok=True)
    if restrict:
        print('LOCALFLAGS_NOESCAPE declarations=%d' % noescape_header())
    sources = sorted(GENERATED.glob('recomp_funcs_*.c'))
    total = {}
    with concurrent.futures.ProcessPoolExecutor(max_workers=jobs, initializer=configure, initargs=(edition,)) as pool:
        for name, stats in pool.map(one, sources, [restrict] * len(sources), chunksize=4):
            for k, v in stats.items():
                total[k] = total.get(k, 0) + v
    print('LOCALFLAGS_UNITS units=%d %s' % (len(sources), ' '.join('%s=%d' % kv for kv in sorted(total.items()))))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--edition', choices=('base', 'whiplash'), default='base')
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('header')
    p = sub.add_parser('units')
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 4) - 2))
    p.add_argument('--restrict', action='store_true')
    p = sub.add_parser('check')
    p.add_argument('unit')
    p.add_argument('--restrict', action='store_true')
    a = ap.parse_args()
    configure(a.edition)
    if a.cmd == 'header':
        make_header()
    elif a.cmd == 'units':
        units(a.jobs, a.restrict, a.edition)
    else:
        (OUT_RESTRICT if a.restrict else OUT).mkdir(parents=True, exist_ok=True)
        if a.restrict:
            noescape_header()
        name, stats = one(GENERATED / ('recomp_funcs_%s.c' % a.unit), a.restrict)
        print(name, stats)


if __name__ == '__main__':
    main()
