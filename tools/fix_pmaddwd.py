"""Rewrite emitted PMADDWD sums so the dword add cannot be signed-overflow UB.

The pinned lifter still emits:

    c->xmm[K].i32[i] = (int32_t)_d.i16[a] * _s.i16[a] + (int32_t)_d.i16[b] * _s.i16[b];

Each product fits in int32. Their sum can be 2147483648, which is undefined as a
signed add. PreyLifter.sse now emits the unsigned-sum form; this pass rewrites
trees lifted before that override. Idempotent. Other text is left unchanged.

    python -X utf8 -B tools/fix_pmaddwd.py [--check] [trees...]
"""
import argparse
import re
import sys
from pathlib import Path

OLD = re.compile(
    r"c->xmm\[(?P<k>\d+)\]\.i32\[(?P<i>\d+)\] = "
    r"\(int32_t\)_d\.i16\[(?P<a>\d+)\] \* _s\.i16\[(?P<a2>\d+)\]"
    r" \+ \(int32_t\)_d\.i16\[(?P<b>\d+)\] \* _s\.i16\[(?P<b2>\d+)\];"
)


def _repl(match):
    if match["a"] != match["a2"] or match["b"] != match["b2"]:
        return match.group(0)
    return (
        "c->xmm[%s].u32[%s] = (uint32_t)((int32_t)_d.i16[%s] * _s.i16[%s])"
        " + (uint32_t)((int32_t)_d.i16[%s] * _s.i16[%s]);"
        % (match["k"], match["i"], match["a"], match["a"], match["b"], match["b"])
    )


def transform(text):
    """Return (new_text, replacement_count). A second call returns count 0."""
    count = 0

    def repl(match):
        nonlocal count
        new = _repl(match)
        if new != match.group(0):
            count += 1
        return new

    return OLD.sub(repl, text), count


def repair_tree(tree, paths=None, check=False):
    """Rewrite .c files under tree. paths limits the set. Writes only on change.

    Returns (files_changed, sites).
    """
    tree = Path(tree)
    files = list(paths) if paths is not None else sorted(tree.glob("*.c"))
    changed = 0
    sites = 0
    for path in files:
        path = Path(path)
        if path.suffix != ".c" or not path.is_file():
            continue
        raw = path.read_bytes()
        text = raw.decode("utf-8")
        out, n = transform(text)
        if not n:
            continue
        changed += 1
        sites += n
        if not check:
            path.write_bytes(out.encode("utf-8"))
        print("FIX_PMADDWD %s sites=%d%s" % (path.name, n, " check" if check else ""), flush=True)
    return changed, sites


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trees", nargs="*", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    trees = args.trees or [
        root / "generated" / "preydll",
        root / "build" / "localflags-r" / "src",
        root / "generated" / "whiplash",
        root / "build" / "whiplash-localflags-r" / "src",
        root / "generated" / "dependencies" / "bink2w64" / "recomp",
        root / "generated" / "dependencies" / "msvcp140" / "recomp",
    ]
    extra = root / "generated" / "host" / "prey_extra_lifted.c"
    total_files = 0
    total_sites = 0
    for tree in trees:
        if not tree.exists():
            print("FIX_PMADDWD missing %s" % tree, flush=True)
            continue
        if tree.is_file():
            files, sites = repair_tree(tree.parent, paths=[tree], check=args.check)
        else:
            files, sites = repair_tree(tree, check=args.check)
        total_files += files
        total_sites += sites
        print("FIX_PMADDWD tree=%s files=%d sites=%d" % (tree, files, sites), flush=True)
    if extra.exists() and extra not in trees and all(extra != t for t in trees):
        files, sites = repair_tree(extra.parent, paths=[extra], check=args.check)
        total_files += files
        total_sites += sites
        print("FIX_PMADDWD tree=%s files=%d sites=%d" % (extra, files, sites), flush=True)
    print("FIX_PMADDWD total files=%d sites=%d" % (total_files, total_sites), flush=True)
    return 1 if args.check and total_sites else 0


if __name__ == "__main__":
    sys.exit(main())
