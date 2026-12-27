"""Direct C calls for direct guest calls in the lifted PreyDll code.

    python -X utf8 tools/direct_calls.py [--check]

The pcrecomp lifter emits every call, even `call 0x18158EDF0`, as `dispatch(c, 0x18158EDF0ull)`.
dispatch() (android/host/bootstrap.c) then runs its host hooks and looks the target up in the
dispatch table.  A simpleperf profile of the render thread in the level (c1-150) had dispatch()
as its largest self cost (18.7%), and 730 836 of the 937 773 call sites are direct.  Wiki note 19:
the biggest lever is the representation of every lifted function, not a few rewritten ones.

A direct site becomes `L_<VA>(c)` when
  - the target is an entry of the dispatch table (generated/preydll/recomp_dispatch.c), and
  - neither the target nor the return address of the call appears anywhere in the host sources
    (android/host, android/dxvk, android/vulkan): every hosted replacement (prey_switch_block,
    the key/menu/AEA blocks), every target dispatch() special-cases and every hook keyed by a return
    address names its address there, so those sites keep dispatch().
Indirect call sites get a per-site cache (dispatch_site, android/host/bootstrap.c; wiki note 02 per-site
caches) unless their return address is hosted.  The rewrite is textual and idempotent; the lift
(tools/lift_prey.py) runs it at its end.
"""
import re
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "generated" / "preydll"
HOST_DIRS = [ROOT / "android" / "host", ROOT / "android" / "dxvk", ROOT / "android" / "vulkan"]
SITE = re.compile(r"(push64\(c, 0x([0-9A-F]+)ull\); )?dispatch\(c, 0x([0-9A-F]+)ull\)")


EDITION = "base"


def configure(edition="base"):
    global GEN, EDITION, RIP_READERS
    from prey_editions import edition as get_edition
    GEN = get_edition(edition)["generated"]
    EDITION = edition
    RIP_READERS = tuple('L_'+pc+':' for pc in json.loads((ROOT/'config/prey_native_shapes.json').read_text())[edition]['guard_loops'])


def entries():
    """The functions a unit can call by name: in the dispatch table and declared in recomp_funcs.h.  Those of
    tools/lift_orphans.py are not declared there (the header is part of every object's stamp): dispatch() finds them."""
    text = (GEN / "recomp_dispatch.c").read_text(encoding="utf-8", errors="replace")
    rows = {int(m.group(1), 16) for m in re.finditer(r"\{ 0x([0-9A-F]+)ull, L_[0-9A-F]+ \}", text)}
    header = GEN / "recomp_funcs.h"
    if not header.exists():     # a scratch folder of a test
        return rows
    return rows & {int(va, 16) for va in re.findall(r"^void L_([0-9A-F]+)\(CPU \*c\);", header.read_text(encoding="utf-8"), re.M)}


# Host files also hold hand-kept copies of lifted blocks (prey_switch_blocks.c, prey_aea_table.c,
# ...).  Inside them an address is only a call target, a pushed return address or the rip
# bookkeeping of the copy - not a hook - and so are the disassembly comments.  Counting those kept
# the busiest callees on dispatch() (0x1800A8B20 alone: 35 141 sites).  Every other spelling of an
# address (case labels, `target ==`, `saved_ret ==`, tables, GVA) still counts, and so do the names
# of host functions that stand for an address (block_<VA>, L_<VA>).
# Strings first, so "Prey/Engine/*.pak" does not open a comment.
HOST_TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.S)


def strip_comments(text):
    return HOST_TOKEN.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else " ", text)
HOST_COPY_FORM = re.compile(r"(?:\bdispatch(?:_jmp)?\(c, |\bpush64\(c, |c->rip = )0x[0-9A-Fa-f]+ull")
HOST_LITERAL = re.compile(r"0x(1[89][0-9A-Fa-f]{7})(?![0-9A-Fa-f])")
HOST_NAME = re.compile(r"\b(?:L_0{3}|block_)(1[89][0-9A-Fa-f]{7})\b")


def host_addresses():
    found = set()
    for folder in (HOST_DIRS if EDITION == 'base' else ()):
        for path in folder.rglob("*"):
            if path.suffix.lower() not in (".c", ".h", ".cpp", ".inc"):
                continue
            text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            for m in HOST_NAME.finditer(text):
                found.add(int(m.group(1), 16))
            for m in HOST_LITERAL.finditer(HOST_COPY_FORM.sub(" ", text)):
                found.add(int(m.group(1), 16))
    # Descriptor literals moved out of common host sources during the edition
    # split. They still identify hosted targets and return-PC hooks. Read only
    # the selected descriptor; another edition's PCs are unrelated code here.
    descriptor = ROOT / 'android/editions' / (EDITION + '.c')
    descriptors = [descriptor]
    if EDITION == 'base':
        descriptors.append(descriptor.with_name('base_addresses.inc'))
    for path in descriptors:
        if path.exists():
            text = strip_comments(path.read_text(encoding='utf-8'))
            found.update(int(m.group(1),16) for m in HOST_LITERAL.finditer(text))
    # These addresses are macro arguments rather than C hex literals. Include
    # the selected edition explicitly, so regeneration and --wrap objects both
    # reach the same stable native dispatch entry.
    bindings = ROOT / 'android/editions/native_hot_addresses.inc'
    if bindings.exists():
        for base, moon in re.findall(r'PREY_HOT_ENTRY\(\d+, ([0-9A-F]+), ([0-9A-F]+)\)', bindings.read_text()):
            found.add(int(base if EDITION == 'base' else moon, 16))
    return found


def write_hosted_header(hosted):
    """The same address set for the runtime: dispatch_site() never caches a target the host handles."""
    rows = ["/* generated by tools/direct_calls.py - addresses the host sources name (hosted replacements,",
            " * dispatch() special cases, return-address hooks): calls to them always go through dispatch(). */",
            "#pragma once", "#include <stdint.h>", "static const uint64_t recomp_hosted[] = {"]
    rows += ["    UINT64_C(0x%X)," % va for va in sorted(hosted)]
    rows += ["};", "#define RECOMP_HOSTED_COUNT %d" % len(hosted), ""]
    text = "\n".join(rows)
    target = GEN / "recomp_hosted.h"
    if not target.exists() or target.read_text(encoding="utf-8") != text:
        target.write_text(text, encoding="utf-8", newline="\n")


INDIRECT = re.compile(r"push64\(c, 0x([0-9A-F]+)ull\); dispatch\(c, _ct\);")
# The default arm of a function's _ljump switch: a jmp out of the function (tail call through a
# vtable or an import thunk).  The return address on the guest stack is the caller's.
# Functions with an EH frame follow it with ES3_EH_LEAVE().
JUMP = "default: dispatch_jmp(c, _ind);"
JUMP_SITE = "default: { static uint64_t _site; dispatch_site(c, _ind, &_site); }"


# A site rewritten earlier whose target or return address the host now names (a new native kernel,
# a new hook) goes back to dispatch(), so the host sees every call again.
DIRECT_SITE = re.compile(r"(?<![\w])(push64\(c, 0x([0-9A-F]+)ull\); )?L_0*([0-9A-F]+)\(c\)")
CACHED_SITE = re.compile(r"push64\(c, 0x([0-9A-F]+)ull\); \{ static uint64_t _site; dispatch_site\(c, _ct, &_site\); \}")


# Instructions the lifter left as RECOMP_TODO but the host emulates (guest_unsupported in
# bootstrap.c): it parsed the text with sscanf on every call and reached the registers through the
# prey_cpu TLS pointer (c1-154 job workers: __svfscanf 2%, render thread: guest_unsupported 1.1%).
# The same operations inline, on `c` (prey_cpu == c inside lifted code).
TODO_SQRTPD = re.compile(r'RECOMP_TODO\(0x[0-9A-Fa-f]+, "sse sqrtpd xmm(\d+), xmm(\d+)"\);')
TODO_HADDPS = re.compile(r'RECOMP_TODO\(0x[0-9A-Fa-f]+, "haddps xmm(\d+), xmm(\d+)"\);')
TODO_SFENCE = re.compile(r'RECOMP_TODO\(0x[0-9A-Fa-f]+, "sfence"\);')


def inline_todo(text, stats):
    def sqrtpd(m):
        d, s = int(m.group(1)), int(m.group(2))
        stats["todo"] += 1
        return ("{ double _s0 = c->xmm[%d].f64[0], _s1 = c->xmm[%d].f64[1]; "
                "c->xmm[%d].f64[0] = __builtin_sqrt(_s0); c->xmm[%d].f64[1] = __builtin_sqrt(_s1); }" % (s, s, d, d))

    def haddps(m):
        d, s = int(m.group(1)), int(m.group(2))
        stats["todo"] += 1
        return ("{ XMM _d = c->xmm[%d], _s = c->xmm[%d]; c->xmm[%d].f32[0] = _d.f32[0] + _d.f32[1]; "
                "c->xmm[%d].f32[1] = _d.f32[2] + _d.f32[3]; c->xmm[%d].f32[2] = _s.f32[0] + _s.f32[1]; "
                "c->xmm[%d].f32[3] = _s.f32[2] + _s.f32[3]; }" % (d, s, d, d, d, d))

    def sfence(m):
        stats["todo"] += 1
        return "__atomic_thread_fence(__ATOMIC_SEQ_CST);"

    text = TODO_SQRTPD.sub(sqrtpd, text)
    text = TODO_HADDPS.sub(haddps, text)
    return TODO_SFENCE.sub(sfence, text)


# rip bookkeeping: the lifter stores the guest rip at every label and after every call (3.19M
# stores), but no lifted body reads c->rip.  The host reads it only (a) in hosted blocks entered
# through dispatch(), which sets c->rip = target itself (dispatch_image, the dispatch_site hit path),
# and (b) in diagnostics (fault reports, PREY_SPIN).  The store at each function entry stays, so a
# fault still names the function.  Wiki note 02 (fastlift: "no c->rip bookkeeping stores").
RIP_LINE = re.compile(r"^[ \t]*c->rip = 0x[0-9A-F]+ull;[ \t]*$")
RIP_AFTER = re.compile(r"(\bL_[0-9A-F]{12}\(c\);|\bdispatch\(c, (?:0x[0-9A-F]+ull|_ct)\);| \}) c->rip = 0x[0-9A-F]+ull;")


# The Z-buffer guard (cpu64.h prey_zbuf_oob, units built with PREY_ZBUF_GUARD) compares prey_cpu->rip
# with the heads of three occlusion paint loops: their unit keeps every rip store (c1-158 faulted at
# Y=0xF771 after norip removed them).
RIP_READERS = ("L_00018023BF20:", "L_00018023C9F0:", "L_00018023CD90:")


def norip(text, stats):
    if any(label in text for label in RIP_READERS):
        stats["rip_kept_units"] += 1
        return text
    out = []
    prev = ""
    for line in text.split("\n"):
        if RIP_LINE.match(line) and prev != "{":
            stats["rip"] += 1
            continue
        out.append(line)
        if line.strip():
            prev = line.strip()
    text = "\n".join(out)
    text, n = RIP_AFTER.subn(lambda m: m.group(1), text)
    stats["rip"] += n
    return text


def transform(check=False, paths=None):
    """Rewrite all units, or only explicit paths during incremental replay."""
    known = entries()
    hosted = host_addresses()
    write_hosted_header(hosted)
    if len(known) < 100000:
        raise SystemExit("dispatch table looks wrong: %d entries" % len(known))
    stats = {"direct": 0, "kept_hosted": 0, "kept_unknown": 0, "files": 0}

    def replace(m):
        ret = int(m.group(2), 16) if m.group(2) else None
        target = int(m.group(3), 16)
        if target not in known:
            stats["kept_unknown"] += 1
            return m.group(0)
        if target in hosted or (ret is not None and ret in hosted):
            stats["kept_hosted"] += 1
            return m.group(0)
        stats["direct"] += 1
        return (m.group(1) or "") + "L_%012X(c)" % target

    def replace_site(m):
        ret = int(m.group(1), 16)
        if ret in hosted:
            stats["sites_hosted"] += 1
            return m.group(0)
        stats["sites"] += 1
        return "push64(c, 0x%Xull); { static uint64_t _site; dispatch_site(c, _ct, &_site); }" % ret

    def revert_direct(m):
        if int(m.group(3), 16) in hosted or (m.group(2) and int(m.group(2), 16) in hosted):
            stats["reverted"] += 1
            return "%sdispatch(c, 0x%Xull)" % (m.group(1) or "", int(m.group(3), 16))
        return m.group(0)

    def revert_cached(m):
        if int(m.group(1), 16) in hosted:
            stats["reverted"] += 1
            return "push64(c, 0x%sull); dispatch(c, _ct);" % m.group(1)
        return m.group(0)

    stats["sites"] = stats["sites_hosted"] = stats["jumps"] = stats["reverted"] = stats["todo"] = stats["rip"] = stats["rip_kept_units"] = 0
    for path in sorted(GEN.glob("recomp_funcs_*.c") if paths is None else paths):
        text = path.read_text(encoding="utf-8", errors="replace")
        new = DIRECT_SITE.sub(revert_direct, text)
        new = CACHED_SITE.sub(revert_cached, new)
        new = SITE.sub(replace, new)
        new = INDIRECT.sub(replace_site, new)
        stats["jumps"] += new.count(JUMP)
        new = new.replace(JUMP, JUMP_SITE)
        new = inline_todo(new, stats)
        new = norip(new, stats)
        if new != text:
            stats["files"] += 1
            if not check:
                path.write_bytes(new.encode("utf-8"))
    print("DIRECT_CALLS direct=%(direct)d kept_hosted=%(kept_hosted)d kept_unknown=%(kept_unknown)d files=%(files)d "
          "indirect_sites=%(sites)d sites_hosted=%(sites_hosted)d jump_sites=%(jumps)d reverted=%(reverted)d inlined_todo=%(todo)d rip_stores_removed=%(rip)d rip_kept_units=%(rip_kept_units)d" % stats,
          "hosted_addresses=%d entries=%d" % (len(hosted), len(known)), flush=True)
    return stats


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--edition", choices=("base", "whiplash"), default="base")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    configure(args.edition)
    transform(check=args.check)
