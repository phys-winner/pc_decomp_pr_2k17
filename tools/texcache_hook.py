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
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import compile_lifted as cl  # noqa: E402

SOURCES = cl.UNITS
PATCHED = ROOT / "build" / ("texcache-hook-whiplash" if cl.EDITION["name"] == "whiplash" else "texcache-hook") / "src"
READ = "rd32(GVA(0x182C95AF4))" if cl.EDITION["name"] == "whiplash" else "rd32(GVA(0x182B1C4EC))"
MARK = "/* 00018103FA24:" if cl.EDITION["name"] == "whiplash" else "/* 00018101C534:"
OPT = ("-mllvm -capture-tracking-max-uses-to-explore=1000000 -mllvm -dse-memoryssa-scanlimit=1000 "
       "-mllvm -dse-memoryssa-walklimit=1000 -mllvm -dse-memoryssa-path-check-limit=500 -mllvm -memssa-check-limit=1000").split()


def locate_unit(sources=None):
    matches = [p.stem for p in (sources or SOURCES).glob("recomp_funcs_*.c") if MARK.encode() in p.read_bytes()]
    if len(matches) != 1:
        raise SystemExit(f"mip instruction {MARK}: expected one source, found {matches}")
    return matches[0]


def digest(text: bytes, flags, header_overrides=None):
    sha = hashlib.sha256(text)
    sha.update("\0".join(flags).encode("utf-8"))
    for header in cl.source_headers(text):
        value=header_overrides.get(header.name,header.read_bytes()) if header_overrides else header.read_bytes()
        sha.update(header.name.encode("utf-8") + b"\0" + value)
    return sha.hexdigest()


def previous_guard_header(text):
    """Recover only the pre-descriptor guard header for a non-guard unit.

    An exact full stamp match is still mandatory. Any other header/source/flag
    change fails closed; this is not a fallback to guessed release flags.
    """
    if any(marker in text for marker in cl.ZBUF_GUARD_RIPS):return None
    header=(ROOT/'native/runtime64/cpu64.h').read_bytes()
    addresses={k:int(v,16) for k,v in re.findall(r'\.(\w+)=UINT64_C\((0x[0-9A-Fa-f]+)\)',(ROOT/'android/editions/base_addresses.inc').read_text())}
    grid=addresses['occlusion_grid']
    pcs=[addresses[k] for k in ('occlusion_paint_first','occlusion_paint_second','occlusion_paint_box')]
    # Strip only the edition selection around the two guard predicates. The
    # resulting bytes still have to reproduce the object's exact old digest.
    header=re.sub(rb'#if defined\(PREY_ZBUF_DYNAMIC\)\n.*?#else\n(    if \(a .*?)\n#endif', rb'\1', header, count=1, flags=re.S)
    header=re.sub(rb'#if defined\(PREY_ZBUF_DYNAMIC\)\n.*?#else\n(    if \(rip .*?)\n#endif', rb'\1', header, count=1, flags=re.S)
    marker=b'extern uint64_t prey_zbuf_bounds[5]; /* selected edition: lower/upper bound and three loop PCs */\n'
    if header.count(marker)!=1:return None
    header=header.replace(marker,b'')
    return {'cpu64.h':header}


def base_flags(base: Path, text: bytes, unit):
    """The flags whose digest is the base set's stamp of the unit."""
    stamp = (base / (unit + ".stamp")).read_text(encoding="utf-8").strip()
    profile = (ROOT / "build" / "pgo" / ("whiplash.profdata" if cl.EDITION["name"] == "whiplash" else "prey.profdata"))
    candidates = []
    # Historical stamps may use a drive alias. Supply those exact profile paths
    # through PREY_PROFILE_PATH_ALIASES (semicolon-separated), without publishing
    # a developer machine's mount layout.
    cwd_profile = Path.cwd() / profile.relative_to(ROOT)
    names = {profile.as_posix(), str(profile), cwd_profile.as_posix(), str(cwd_profile)}
    names.update(n for n in os.environ.get("PREY_PROFILE_PATH_ALIASES", "").split(";") if n)
    for prof in [[], ["-fprofile-instr-generate"]] + [["-fprofile-instr-use=" + n] for n in sorted(names)]:
        for opt in ([], OPT):
            candidates.append(list(cl.FLAGS) + prof + opt)
    versions=[None]
    previous=previous_guard_header(text) if cl.EDITION["name"] == "base" else None
    if previous:versions.append(previous)
    for flags in candidates:
        # Existing release stamps predate the machine-outliner fix.
        legacy = [flag for flag in flags if flag != "-mno-outline"]
        for headers in versions:
            if stamp in (digest(text, flags,headers), digest(text, legacy,headers)):
                if headers:print('TEXCACHE_FLAGS matched_previous_guard_header non_guard_unit=1',flush=True)
                return flags
    raise SystemExit(f"no known flag set reproduces {base / (unit + '.stamp')}")


def patch(text: str) -> str:
    lines = text.split("\n")
    hits = [i for i, line in enumerate(lines) if MARK in line]
    if len(hits) != 1 or lines[hits[0]].count(READ) != 1:
        raise SystemExit(f"mip read at {MARK} is not where expected")
    lines[hits[0]] = lines[hits[0]].replace(READ, "prey_texture_skip_mips(c)")
    out = "\n".join(lines)
    proto = "uint32_t prey_texture_skip_mips(CPU *c);   /* android/host/prey_texture_limit.c (tools/texcache_hook.py) */\n"
    first = out.find("\nvoid ")
    if first < 0:
        raise SystemExit("mip source: no function definition found")
    return out[:first + 1] + proto + out[first + 1:]


def ensure(base: Path, out: Path = None) -> Path:
    """The object set ase with the hooked unit: ase-tex beside it (built or refreshed); returns it.
    tools/build_android.py links that set."""
    base = Path(base)
    if base.name.endswith("-tex"):
        base = base.with_name(base.name[:-4])
    UNIT = locate_unit()
    out = Path(out) if out else base.parent / (base.name + "-tex")
    source = (SOURCES / (UNIT + ".c")).read_bytes()
    flags = base_flags(base, source, UNIT)
    if cl.profile_stale(base, tuple(f for f in flags if f.startswith("-fprofile-instr-use="))):
        raise SystemExit(f"PGO profile changed: recompile lifted objects in {base}")
    patched = patch(source.decode("utf-8")).encode("utf-8")
    PATCHED.mkdir(parents=True, exist_ok=True)
    unit = PATCHED / (UNIT + ".c")
    if not unit.exists() or unit.read_bytes() != patched:
        unit.write_bytes(patched)
    out.mkdir(parents=True, exist_ok=True)
    stale_profile = cl.profile_stale(out, tuple(f for f in flags if f.startswith("-fprofile-instr-use=")))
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
    if stale_profile or not (obj.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == want):
        tmp = obj.with_suffix(".tmp.o")
        # the unit includes headers that sit beside it in the localflags source folder
        done = subprocess.run([str(cl.CLANG), *flags, "-I" + str(SOURCES), "-c", str(unit), "-o", str(tmp)], capture_output=True, text=True)
        if done.returncode:
            raise SystemExit("compile failed:\n" + (done.stderr or done.stdout)[-4000:])
        if obj.exists():
            obj.unlink()
        tmp.replace(obj)
        stamp.write_text(want + "\n", encoding="utf-8")
    (out / ".prey-profile-sha256").write_text(cl.profile_digest(tuple(f for f in flags if f.startswith("-fprofile-instr-use="))) + "\n", encoding="utf-8")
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
