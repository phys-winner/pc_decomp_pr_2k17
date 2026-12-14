"""Make locked read-modify-writes atomic in already generated C (the msvcp140 dependency).

The msvcp140 lift comes from the Frostpunk generator, which strips x86 `lock` and emits a
plain load/op/store. tools/lift_prey.py now lifts PreyDll with cpu64.h's lock_* helpers;
this rewrites the same instruction forms in generated files that are not produced by it.
It changes only lines whose trailing comment is a `lock inc/dec/add/sub` instruction and
fails if such a line has an unexpected shape. Running it again changes nothing.

    python tools/fix_lock_rmw.py generated/dependencies/msvcp140/recomp
    python tools/fix_lock_rmw.py --edition whiplash
"""
import re
import sys
from pathlib import Path

LINE = re.compile(
    r"^(?P<indent>\s*)wr(?P<w>8|16|32|64)\((?P<addr>.+?), \(uint(?P=w)_t\)\("
    r"(?P<fn>flags_incs|flags_decs|flags_add|flags_sub)\(c, rd(?P=w)\((?P=addr)\)"
    r"(?:, (?P<src>.+?))?, (?P<sz>[1248])\)\)\);(?P<tail>\s*/\* [0-9A-F]+: lock (?P<op>inc|dec|add|sub) .*\*/)\s*$")
LOCKED = re.compile(r"/\* [0-9A-F]+: lock (inc|dec|add|sub|or|and|xor|neg|not) ")
STACK_FENCE = re.compile(r'/\* ([0-9A-F]+): lock or dword ptr \[rsp\], 0 \*/$')


def canonical_stack_fence(lines, index):
    """PreyLifter already emits a full fence and the original stack/flag effect."""
    for head in (index, index - 1):
        if head < 0 or head + 1 >= len(lines):
            continue
        first, second = lines[head].strip(), lines[head + 1].strip()
        match = STACK_FENCE.search(first)
        other = STACK_FENCE.search(second)
        if (match and other and match[1] == other[1]
                and first.split('/*')[0].strip() == '__atomic_thread_fence(__ATOMIC_SEQ_CST);'
                and second.split('/*')[0].strip() ==
                'wr32((c->rsp), (uint32_t)(flags_logicz(c, rd32((c->rsp)) | 0x0u, 4)));'):
            return True
    return False


def rewrite(line: str):
    match = LINE.match(line)
    if not match:
        return None
    width = match["w"]
    kind = "uint%s_t" % width
    address = match["addr"]
    fn = match["fn"]
    size = match["sz"]
    if fn in ("flags_incs", "flags_decs"):
        helper = "lock_add" if fn == "flags_incs" else "lock_sub"
        body = "{ %s _old = %s%s(%s, (%s)1u); (void)%s(c, _old, %s); }" % (
            kind, helper, width, address, kind, fn, size)
    else:
        helper = "lock_add" if fn == "flags_add" else "lock_sub"
        body = "{ %s _v = (%s)(%s); %s _old = %s%s(%s, _v); (void)%s(c, _old, _v, %s); }" % (
            kind, kind, match["src"], kind, helper, width, address, fn, size)
    return match["indent"] + body + match["tail"]


def main() -> None:
    import argparse
    from prey_editions import edition
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", nargs="?", type=Path)
    parser.add_argument("--edition", choices=("base", "whiplash"))
    args = parser.parse_args()
    if args.root is None and args.edition is None:
        parser.error("root or --edition is required")
    root = args.root or edition(args.edition)["generated"]
    if args.edition == "whiplash" and root.resolve() != edition("whiplash")["generated"].resolve():
        parser.error("Whiplash output must be generated/whiplash")
    changed_files = changed_lines = 0
    for path in sorted(root.glob("*.c")):
        text = path.read_text(encoding="utf-8")
        lines = text.split("\n")
        changed = False
        for index, line in enumerate(lines):
            if not LOCKED.search(line) or "lock_" in line:
                continue
            if canonical_stack_fence(lines, index):
                continue
            new = rewrite(line)
            if new is None:
                raise SystemExit(f"unexpected locked form in {path.name}:{index + 1}: {line.strip()}")
            lines[index] = new
            changed = True
            changed_lines += 1
        if changed:
            path.write_text("\n".join(lines), encoding="utf-8", newline="")
            changed_files += 1
    print(f"FIX_LOCK_RMW files={changed_files} lines={changed_lines}")


if __name__ == "__main__":
    main()
