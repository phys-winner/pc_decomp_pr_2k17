"""Re-lift the packed SSE compares (cmpps/cmppd) of an already generated PreyDll tree.

The shared pcrecomp lift64 tests its scalar compare pattern (which also matches the ps/pd mnemonics)
before its packed branch, so every packed compare came out as a float compare of lane 0 and lanes
1-3 kept the destination's bits (cmppd compared the low half of each double as a float).  2026-11-21:
72 sites in 10 units, among them the coverage-buffer rasterizer/merge/dilation, Wwise effects and
double-precision math.  tools/lift_prey.py's PreyLifter lifts them correctly now; this rewrites the
tree lifted before without a full relift (which would also drop the hand patch of unit 0365).

Every broken line is lifted again from the DLL bytes at its address with PreyLifter.sse(), so the text
is exactly what a relift gives; the address comment of the line stays.  Idempotent.  Afterwards run
tools/localflags.py units --restrict and tools/compile_lifted.py.

    python -X utf8 -B tools/fix_packed_cmp.py [--check] [DLL]
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lift_prey  # noqa: E402  (puts pcrecomp on sys.path)
import generate64  # noqa: E402

GENERATED = ROOT / "generated" / "preydll"
BROKEN = re.compile(r"^(?P<indent>\s*)\{ float _a = c->xmm\[\d+\]\.f32\[0\], _b = .*?; c->xmm\[\d+\]\.u32\[0\] = .*? \? 0xFFFFFFFFu : 0u; \}"
                    r"(?P<comment>\s*/\* (?P<va>[0-9A-F]{12}): (?P<mn>cmp[a-z]+p[sd]) [^*]*\*/\s*)$")


def main():
    import argparse
    from prey_editions import edition
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", nargs="?", type=Path)
    parser.add_argument("--edition", choices=("base", "whiplash"), default="base")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    selected = edition(args.edition)
    check = args.check
    dll = args.dll or selected["dll"]
    generated = selected["generated"]
    if lift_prey.digest(dll) != selected["sha256"]:
        raise SystemExit("not the pinned edition DLL: %s" % dll)
    data, base, image_size, entry, sections, *_ = generate64.read_pe(dll)
    read_va = generate64.make_reader(data, base, sections)
    lifter = lift_prey.PreyLifter(image_size=image_size, read_va=read_va, image_base=base)
    fixed = units = 0
    for path in sorted(generated.glob("recomp_funcs_*.c")):
        text = path.read_bytes().decode("utf-8")
        if ": cmp" not in text:
            continue
        lines = text.split("\n")
        changed = 0
        for i, line in enumerate(lines):
            m = BROKEN.match(line)
            if not m:
                continue
            va = int(m.group("va"), 16)
            insn = next(lifter.md.disasm(read_va(va, 16), va))
            if insn.mnemonic != m.group("mn"):
                raise SystemExit("%s: %#x is %s, the comment says %s" % (path.name, va, insn.mnemonic, m.group("mn")))
            body = lifter.sse(insn)
            if not body or len(body) != 1 or "/*" in body[0]:
                raise SystemExit("%s: unexpected lift of %#x: %r" % (path.name, va, body))
            lines[i] = m.group("indent") + body[0] + " " + m.group("comment").lstrip()
            changed += 1
        if changed:
            units += 1
            fixed += changed
            if not check:
                path.write_bytes("\n".join(lines).encode("utf-8"))   # the generated tree uses LF
            print("FIX_PACKED_CMP %s sites=%d" % (path.name, changed))
    print("FIX_PACKED_CMP units=%d sites=%d%s" % (units, fixed, " (check only)" if check else ""))


if __name__ == "__main__":
    main()
