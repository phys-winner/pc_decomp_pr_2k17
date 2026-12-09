"""Texture cache mip limit in the lifted code: CImageDDSFile::LoadFromFile (0x18101C350) reads
r_texturesstreamingSkipMips (0x182B1C4EC) once, at 0x18101C534, to leave top mips out of an image.  This
tool replaces that read in the lifted unit with prey_texture_skip_mips(c) (android/host/prey_texture_limit.c),
which gives the textures the renderer serves from the texture cache the cache's skip and every other
texture the game's own value, then compiles that one unit into a copy of an object set:

    python -X utf8 -B tools/texcache_hook.py                       # objects-pgo7 -> objects-pgo7-tex
    python -X utf8 -B tools/texcache_hook.py --base objects-lfr --out objects-lfr-tex

The flags are recovered from the base set's stamp of the unit (tools/compile_lifted.py digest: source,
flags, runtime headers), so the patched unit is built exactly like its neighbours (PGO profile and
optimizer limits included).  Every other object is hard-linked from the base set.
"""
import argparse
import hashlib
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import compile_lifted as cl  # noqa: E402

UNIT = "recomp_funcs_0295"
SOURCES = ROOT / "build" / "localflags-r" / "src"
PATCHED = ROOT / "build" / "texcache-hook" / "src"
READ = "rd32(GVA(0x182B1C4EC))"
MARK = "/* 00018101C534: sub eax, dword ptr [rip + 0x1afffb2] */"
OPT = ("-mllvm -capture-tracking-max-uses-to-explore=1000000 -mllvm -dse-memoryssa-scanlimit=1000 "
       "-mllvm -dse-memoryssa-walklimit=1000 -mllvm -dse-memoryssa-path-check-limit=500 -mllvm -memssa-check-limit=1000").split()


def digest(text: bytes, flags):
    sha = hashlib.sha256(text)
    sha.update("\0".join(flags).encode("utf-8"))
    for header in cl.RUNTIME_HEADERS:
        sha.update(header.name.encode("utf-8") + b"\0" + header.read_bytes())
    return sha.hexdigest()


def base_flags(base: Path, text: bytes):
    """The flags whose digest is the base set's stamp of the unit."""
    stamp = (base / (UNIT + ".stamp")).read_text(encoding="utf-8").strip()
    profile = (ROOT / "build" / "pgo" / "prey.profdata")
    candidates = []
    names = {profile.as_posix(), str(profile), profile.as_posix().replace("C:/disk_d/", "D:/"),
             str(profile).replace("C:\\disk_d\\", "D:\\")}   # D: maps C:\disk_d here
    for prof in [[]] + [["-fprofile-instr-use=" + n] for n in sorted(names)]:
        for opt in ([], OPT):
            candidates.append(list(cl.FLAGS) + prof + opt)
    for flags in candidates:
        # Existing release stamps predate the machine-outliner fix.
        legacy = [flag for flag in flags if flag != "-mno-outline"]
        if stamp in (digest(text, flags), digest(text, legacy)):
            return flags
    raise SystemExit(f"no known flag set reproduces {base / (UNIT + '.stamp')}")


def patch(text: str) -> str:
    lines = text.split("\n")
    hits = [i for i, line in enumerate(lines) if MARK in line]
    if len(hits) != 1 or lines[hits[0]].count(READ) != 1:
        raise SystemExit(f"{UNIT}: the read of r_texturesstreamingSkipMips at 0x18101C534 is not where expected")
    lines[hits[0]] = lines[hits[0]].replace(READ, "prey_texture_skip_mips(c)")
    out = "\n".join(lines)
    proto = "uint32_t prey_texture_skip_mips(CPU *c);   /* android/host/prey_texture_limit.c (tools/texcache_hook.py) */\n"
    first = out.find("\nvoid ")
    if first < 0:
        raise SystemExit(f"{UNIT}: no function definition found")
    return out[:first + 1] + proto + out[first + 1:]


def ensure(base: Path, out: Path = None) -> Path:
    """The object set ase with the hooked unit: ase-tex beside it (built or refreshed); returns it.
    tools/build_android.py links that set."""
    base = Path(base)
    if base.name.endswith("-tex"):
        return base
    out = Path(out) if out else base.parent / (base.name + "-tex")
    source = (SOURCES / (UNIT + ".c")).read_bytes()
    flags = base_flags(base, source)
    patched = patch(source.decode("utf-8")).encode("utf-8")
    PATCHED.mkdir(parents=True, exist_ok=True)
    unit = PATCHED / (UNIT + ".c")
    if not unit.exists() or unit.read_bytes() != patched:
        unit.write_bytes(patched)
    out.mkdir(parents=True, exist_ok=True)
    linked = 0
    for item in base.iterdir():
        if item.stem == UNIT or item.suffix not in (".o", ".stamp"):
            continue
        target = out / item.name
        if target.exists() and os.path.samefile(target, item):
            continue
        if target.exists():
            target.unlink()
        os.link(item, target)
        linked += 1
    obj, stamp = out / (UNIT + ".o"), out / (UNIT + ".stamp")
    want = digest(patched, flags)
    if not (obj.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == want):
        tmp = obj.with_suffix(".tmp.o")
        # the unit includes headers that sit beside it in the localflags source folder
        done = subprocess.run([str(cl.CLANG), *flags, "-I" + str(SOURCES), "-c", str(unit), "-o", str(tmp)], capture_output=True, text=True)
        if done.returncode:
            raise SystemExit("compile failed:\n" + (done.stderr or done.stdout)[-4000:])
        if obj.exists():
            obj.unlink()
        tmp.replace(obj)
        stamp.write_text(want + "\n", encoding="utf-8")
    print("TEXCACHE_HOOK unit=%s objects=%s linked=%d object_sha256=%s" %
          (UNIT, out, linked, hashlib.sha256(obj.read_bytes()).hexdigest()), flush=True)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", default="objects-pgo7")
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    base = ROOT / "build" / "arm64" / args.base
    ensure(base, ROOT / "build" / "arm64" / args.out if args.out else None)


if __name__ == "__main__":
    main()
