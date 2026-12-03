"""Select size-pass sets from sibling prey_size_{A,B,C} trees.

Run tools/size_merge.py --sets A,B,C (or A,C to restore B, or none).
Then point PREY_LIFTED_OBJECTS at build/arm64/objects-size for build_android.py.
"""
import argparse
import filecmp
import re
import shutil
import subprocess
from pathlib import Path

import compile_lifted as cl

ROOT = cl.ROOT
SOURCE = ROOT / "build/localflags-r/src"
RELEASE = ROOT / "build/arm64/objects-pgo7"
SIZE_SOURCE = ROOT / "build/localflags-r-size/src"
SIZE_OBJECTS = RELEASE.with_name("objects-size")
VARIANTS = {"A": "out-objects", "B": "out-objects-noout", "C": "out-objects-noout"}


def copy_changed(src, dest):
    if dest.is_file() and filecmp.cmp(src, dest, shallow=False):
        return
    staged = dest.with_suffix(dest.suffix + ".tmp")
    shutil.copy2(src, staged)
    staged.replace(dest)


def select(names):
    selected = {}
    for name in names:
        tree = ROOT.parent / ("prey_size_" + name)
        for unit in (tree / "SET.txt").read_text().splitlines():
            if not re.fullmatch(r"[0-9]{4}", unit) or unit in {"0250", "0282", "0285", "0291", "0292", "0295"}:
                raise ValueError(f"invalid or protected unit {unit!r}")
            stem = "recomp_funcs_" + unit
            if stem in selected:
                raise ValueError(f"duplicate unit {stem}")
            src = tree / "build/localflags-r/src" / (stem + ".c")
            obj = tree / VARIANTS[name] / (stem + ".o")
            for path in (src, obj, SOURCE / src.name, RELEASE / obj.name):
                if not path.is_file():
                    raise FileNotFoundError(path)
            selected[stem] = (src, obj)
    return selected


def check_symbols(selected):
    nm = cl.CLANG.with_name("llvm-nm.exe")

    def definitions(directory, files):
        output = subprocess.check_output(
            [nm, "-A", "--format=posix", "--defined-only", "--extern-only", "--no-sort", *files],
            cwd=directory, text=True)
        # Filename, symbol and type. Values and sizes can change with minsize.
        return sorted(tuple(line.split()[:3]) for line in output.splitlines())

    objects = sorted(p.name for p in SIZE_OBJECTS.glob("*.o"))
    for start in range(0, len(objects), 24):
        batch = objects[start:start + 24]
        changed = [name for name in batch if Path(name).stem in selected]
        if changed and definitions(RELEASE, changed) != definitions(SIZE_OBJECTS, changed):
            raise SystemExit(f"external definitions differ in {changed}")
        output = subprocess.check_output([nm, "-A", "--defined-only", "--no-sort", *batch],
                                         cwd=SIZE_OBJECTS, text=True)
        for line in output.splitlines():
            if "OUTLINED_FUNCTION" in line:
                raise SystemExit(f"outlined helper: {line}")
    print(f"external definitions matched in {len(selected)} units; zero helpers in {len(objects)} objects")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sets", required=True)
    parser.add_argument("--sources-only", action="store_true")
    parser.add_argument("--check-symbols", action="store_true")
    args = parser.parse_args()
    names = [] if args.sets == "none" else args.sets.split(",")
    if set(names) - VARIANTS.keys() or len(set(names)) != len(names):
        parser.error("--sets accepts A,B,C, a subset, or none")
    selected = select(names)
    SIZE_SOURCE.mkdir(parents=True, exist_ok=True)
    for src in SOURCE.iterdir():
        copy_changed(selected[src.stem][0] if src.stem in selected else src, SIZE_SOURCE / src.name)
    if args.sources_only:
        return
    SIZE_OBJECTS.mkdir(parents=True, exist_ok=True)
    unknown = {p.name for p in SIZE_OBJECTS.glob("*.o")} - {p.name for p in RELEASE.glob("*.o")}
    if unknown:
        raise SystemExit(f"unexpected objects in output: {sorted(unknown)}")
    for item in RELEASE.iterdir():
        dest = SIZE_OBJECTS / item.name
        if item.stem in selected:
            if item.suffix == ".stamp":
                # A release stamp would falsely authorize reusing a transformed object.
                dest.unlink(missing_ok=True)
                continue
            if item.suffix == ".o":
                item = selected[item.stem][1]
        copy_changed(item, dest)
    if args.check_symbols:
        check_symbols(selected)
    print(f"merged sets={args.sets} replaced_objects={len(selected)}", flush=True)


if __name__ == "__main__":
    main()
