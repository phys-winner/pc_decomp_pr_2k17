"""Compile the PreyDll lift to Android ARM64 objects. Objects only; no link."""
import hashlib
import json
import os
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import subprocess
import time
from functools import lru_cache

ROOT = Path(__file__).resolve().parents[1]
from prey_editions import edition
EDITION = edition(os.environ.get("PREY_EDITION", "base"))
GENERATED = EDITION["generated"]
# PREY_LIFTED_SOURCES / PREY_LIFTED_OBJECTS: compile another shape of the same units (for example
# tools/localflags.py's build/localflags/src) into its own object folder.  recomp_dispatch.c,
# recomp_imports.c and eh64.c always come from the canonical lift.
# Default since 2026-11-21: tools/localflags.py --restrict output (lift_prey.py runs it after
# direct_calls.py); PREY_LIFTED_SOURCES=generated/preydll builds the canonical shape.
UNITS = Path(os.environ.get("PREY_LIFTED_SOURCES", str(EDITION["restricted"])))
OUT = Path(os.environ.get("PREY_LIFTED_OBJECTS", str(ROOT / "build" / "arm64" / ("objects-whiplash" if EDITION["name"] == "whiplash" else "objects-lfr"))))
SDK = Path(os.environ.get("ANDROID_SDK", os.environ.get("ANDROID_SDK_ROOT",
           os.environ.get("ANDROID_HOME", str(Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData/Local")) / "Android/Sdk")))))
NDK = Path(os.environ.get("ANDROID_NDK", str(SDK / "ndk/27.2.12479018")))
CLANG = NDK / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin" / "clang.exe"
FLAGS = [
    "--target=aarch64-linux-android30", "-O2", "-std=c11", "-fPIC", "-fvisibility=hidden",
    "-ffunction-sections", "-fdata-sections", "-fno-strict-aliasing", "-fwrapv",
    "-ffp-contract=off", "-fno-math-errno", "-g0", "-w", "-mno-outline",
    # No -fno-inline-functions: in clang it means OnlyAlwaysInlining, so every static inline
    # runtime helper (rd64, push64, flags) became a real call and c1-153 booted twice as slowly.
    "-I" + str(ROOT / "native" / "runtime64"),
    "-I" + str(GENERATED),
]


# The occlusion paint loops (cpu64.h prey_zbuf_oob) need the Z-buffer guard; only the unit
# that holds them is compiled with it, so other SSE memory accesses stay plain memcpy.
ZBUF_GUARD_RIPS = (b"0x18023BF20ull", b"0x18023C9F0ull", b"0x18023CD90ull",
                   # the loop labels too: tools/direct_calls.py removes rip stores elsewhere
                   b"L_00018023BF20:", b"L_00018023C9F0:", b"L_00018023CD90:")
# The stamp covers the flags and the runtime headers that every unit inlines: a header-only
# change (the lock helpers, the guard) must rebuild the objects.
RUNTIME_HEADERS = sorted((ROOT / "native" / "runtime64").glob("*.h"))
# Stable include roles, independent of drive aliases or absolute path spelling.
# Canonical headers precede source-local helpers in the digest on every machine.
canonical_headers = sorted(GENERATED.glob("*.h"))
RUNTIME_HEADERS += canonical_headers
canonical_paths = {p.resolve() for p in canonical_headers}
RUNTIME_HEADERS += sorted(p for p in UNITS.glob("*.h") if p.resolve() not in canonical_paths)
if EDITION["name"] == "whiplash":
    FLAGS.append("-DPREY_EDITION_WHIPLASH=1")


# PERF-PLAN 5.1: extra flags for every lifted unit, e.g. PGO
#   PREY_LIFTED_EXTRA_FLAGS="-fprofile-instr-generate" (instrumented objects, own PREY_LIFTED_OBJECTS dir)
#   PREY_LIFTED_EXTRA_FLAGS="-fprofile-instr-use=build/pgo/prey.profdata"
# They are part of the stamp digest, so switching rebuilds.
EXTRA_FLAGS = os.environ.get("PREY_LIFTED_EXTRA_FLAGS", "").split()
# A profile holds the function hashes of one edition's lift.
for _flag in EXTRA_FLAGS:
    if _flag.startswith("-fprofile-instr-use=") and ("whiplash" in Path(_flag.split("=", 1)[1]).name) != (EDITION["name"] == "whiplash"):
        raise SystemExit(f"{EDITION['name']} must be compiled with its own PGO profile, not {_flag}")
#   PREY_LIFTED_EXTRA_SKIP=... units compiled without the extra flags (0630 never finishes instrumented)
EXTRA_SKIP = set(filter(None, os.environ.get("PREY_LIFTED_EXTRA_SKIP", "").split(",")))
# PERF-PLAN 5.2: optimizer limits.  LLVM's capture tracking gives up after 100 uses of a pointer
# (capture-tracking-max-uses-to-explore), and every `c->reg` of a lifted function is a use of `c`,
# so in any function of more than a few dozen instructions `CPU *restrict c` counted as captured:
# each guest load or store could then alias every register, and stores to `c` that the next
# instruction overwrites, or loads of a register that was just stored, stayed in the code.
#   PREY_LIFTED_OPT_FLAGS="-mllvm -capture-tracking-max-uses-to-explore=1000000 ..." (all units)
#   PREY_LIFTED_OPT_SKIP=...   units that keep the default limits: 0630 (72 MB of jump tables), 0157 and
#   0461 (one 8-12k-line function each; with the limits raised they did not finish in 30 minutes)
OPT_FLAGS = os.environ.get("PREY_LIFTED_OPT_FLAGS", "").split()
# Pinned Whiplash units: >20 MB total C or >450 kB in one lifted body.
# These include jump-table-heavy units and the counterparts of base's LLVM outliers.
DEFAULT_OPT_SKIP = ("recomp_funcs_0001,recomp_funcs_0008,recomp_funcs_0013,recomp_funcs_0015,recomp_funcs_0043,recomp_funcs_0150,recomp_funcs_0159,recomp_funcs_0180,recomp_funcs_0225,recomp_funcs_0226,recomp_funcs_0227,recomp_funcs_0228,recomp_funcs_0230,recomp_funcs_0231,recomp_funcs_0233,recomp_funcs_0234,recomp_funcs_0253,recomp_funcs_0347,recomp_funcs_0487,recomp_funcs_0488,recomp_funcs_0489,recomp_funcs_0517,recomp_funcs_0575,recomp_funcs_0663,recomp_funcs_0664"
                    if EDITION["name"] == "whiplash" else
                    "recomp_funcs_0630,recomp_funcs_0157,recomp_funcs_0461")
OPT_SKIP = set(filter(None, os.environ.get("PREY_LIFTED_OPT_SKIP", DEFAULT_OPT_SKIP).split(",")))
# Optional fixed unit list for isolated CPU scheduling experiments. Flags enter
# the existing per-object digest; the default produces identical flags/stamps.
# PREY_LIFTED_A76_UNITS=recomp_funcs_0045,recomp_funcs_0021 (unit stems).
TUNE_UNITS = set(filter(None, os.environ.get("PREY_LIFTED_A76_UNITS", "").split(",")))
if TUNE_UNITS & {"recomp_funcs_0630", "recomp_funcs_0157", "recomp_funcs_0461", "recomp_funcs_0295"}:
    raise SystemExit("A76 experiment includes an excluded unit")


def unit_flags(src: Path, text: bytes):
    flags = list(FLAGS) + ([] if src.stem in EXTRA_SKIP else EXTRA_FLAGS)
    if src.stem in TUNE_UNITS:
        flags.append("-mtune=cortex-a76")
    if OPT_FLAGS and src.stem not in OPT_SKIP:
        flags += OPT_FLAGS
    guard_rips = ZBUF_GUARD_RIPS if EDITION["name"] == "base" else tuple(('L_'+pc+':').encode() for pc in json.loads((ROOT/'config/prey_native_shapes.json').read_text())[EDITION['name']]['guard_loops'])
    if any(rip in text for rip in guard_rips):
        flags.append("-DPREY_ZBUF_GUARD=1")
    return flags


@lru_cache(maxsize=None)
def profile_digest(flags):
    """Hash profile bytes once per invocation; preserve existing per-unit stamps."""
    profiles = [Path(f.split("=", 1)[1]) for f in flags if f.startswith("-fprofile-instr-use=")]
    if not profiles:
        return "none"
    values = [hashlib.sha256(p.read_bytes()).hexdigest() for p in profiles]
    return values[0] if len(values) == 1 else hashlib.sha256("\0".join(values).encode()).hexdigest()


@lru_cache(maxsize=None)
def profile_stale(out, flags):
    marker = out / ".prey-profile-sha256"
    digest = profile_digest(flags)
    out.mkdir(parents=True, exist_ok=True)
    try:
        with marker.open("x", encoding="utf-8") as stream:
            stream.write(digest + "\n")  # Adopt pre-marker object sets without invalidation.
    except FileExistsError:
        pass
    return marker.read_text(encoding="utf-8").strip() != digest


def source_headers(text):
    """Selective spin helper dependency; unrelated object stamps stay identical."""
    headers = list(RUNTIME_HEADERS)
    if b'#include "spin/cpu64_spin.h"' in text:
        headers.append(ROOT / "native/runtime64/spin/cpu64_spin.h")
    if b'#include "spin/cpu64_list.h"' in text:
        headers.append(ROOT / "native/runtime64/spin/cpu64_list.h")
    if b'#include "spin/cpu64_meshlist.h"' in text:
        headers.append(ROOT / "native/runtime64/spin/cpu64_meshlist.h")
    if b'#include "instructions/cpu64_instructions.h"' in text:
        headers.append(ROOT / "native/runtime64/instructions/cpu64_instructions.h")
    if b'#include "instructions/cpu64_sse_arith.h"' in text:
        headers.append(ROOT / "native/runtime64/instructions/cpu64_sse_arith.h")
        if b'#include "instructions/cpu64_instructions.h"' not in text:
            headers.append(ROOT / "native/runtime64/instructions/cpu64_instructions.h")
    if b'#include "instructions/cpu64_control.h"' in text:
        headers.append(ROOT / "native/runtime64/instructions/cpu64_control.h")
    if b'#include "instructions/cpu64_avx.h"' in text:
        headers.append(ROOT / "native/runtime64/instructions/cpu64_avx.h")
    return headers


def compile_one(src: Path):
    obj = OUT / (src.stem + ".o")
    stamp = obj.with_suffix(".stamp")
    text = src.read_bytes()
    flags = unit_flags(src, text)
    sha = hashlib.sha256(text)
    sha.update("\0".join(flags).encode("utf-8"))
    for header in source_headers(text):
        sha.update(header.name.encode("utf-8") + b"\0" + header.read_bytes())
    digest = sha.hexdigest()
    stale_profile = profile_stale(OUT, tuple(EXTRA_FLAGS))
    if not stale_profile and obj.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest:
        return src.name, "reused", ""
    tmp = obj.with_suffix(".tmp.o")
    result = subprocess.run([str(CLANG), *flags, "-c", str(src), "-o", str(tmp)], capture_output=True, text=True)
    if result.returncode:
        tmp.unlink(missing_ok=True)
        return src.name, "failed", (result.stderr or result.stdout)[-4000:]
    tmp.replace(obj)
    stamp.write_text(digest + "\n", encoding="utf-8")
    return src.name, "compiled", ""


def main():
    if not CLANG.exists():
        raise SystemExit(f"clang missing: {CLANG}")
    # Reject known opposite-edition destinations even before the first stamp exists.
    wrong = (EDITION["name"] == "whiplash" and OUT.name.startswith(("objects-pgo", "objects-lfr"))) or (EDITION["name"] == "base" and "whiplash" in OUT.name.lower())
    owner = OUT / ".prey-edition"
    if wrong or (owner.exists() and owner.read_text().strip() != EDITION["name"]):
        raise SystemExit(f"edition/objects-dir mismatch: {EDITION['name']} -> {OUT}")
    OUT.mkdir(parents=True, exist_ok=True)
    sources = sorted(UNITS.glob("recomp_funcs_*.c"))
    if UNITS != GENERATED:
        canonical = sorted(GENERATED.glob("recomp_funcs_*.c"))
        if len(sources) != len(canonical):
            raise SystemExit(f"{UNITS} does not hold every unit of {GENERATED}: run tools/localflags.py units --restrict")
        stale = [g.name for g in canonical if g.stat().st_mtime > (UNITS / g.name).stat().st_mtime]
        if stale:
            raise SystemExit(f"{len(stale)} units of {GENERATED} are newer than {UNITS} (first {stale[0]}): "
                             "run tools/localflags.py units --restrict")
    opposite = edition("base" if EDITION["name"] == "whiplash" else "whiplash")
    if UNITS.resolve() in {opposite["generated"].resolve(), opposite["restricted"].resolve()}:
        raise SystemExit(f"edition/source mismatch: {EDITION['name']} -> {UNITS}")
    try:
        with owner.open("x", encoding="utf-8") as marker:
            marker.write(EDITION["name"] + "\n")
    except FileExistsError:
        if owner.read_text().strip() != EDITION["name"]:
            raise SystemExit(f"edition/objects-dir mismatch: {EDITION['name']} -> {OUT}")
    sources += [GENERATED / "recomp_dispatch.c", GENERATED / "recomp_imports.c", ROOT / "native" / "runtime64" / "eh64.c"]
    jobs = int(os.environ.get("PREY_LIFTED_JOBS", "0")) or max(1, (os.cpu_count() or 4) - 2)
    print(f"COMPILE_START sources={len(sources)} jobs={jobs}", flush=True)
    started = time.monotonic()
    failed = 0
    done = 0
    profile_stale(OUT, tuple(EXTRA_FLAGS))
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(compile_one, src) for src in sources]
        for future in as_completed(futures):
            name, status, diagnostic = future.result()
            done += 1
            if status == "failed":
                failed += 1
                print(f"COMPILE_FAIL {name}\n{diagnostic}", flush=True)
            elif done % 25 == 0 or done == len(sources):
                print(f"COMPILE_PROGRESS {done}/{len(sources)} {time.monotonic() - started:.0f}s", flush=True)
    if not failed:
        (OUT / ".prey-profile-sha256").write_text(profile_digest(tuple(EXTRA_FLAGS)) + "\n", encoding="utf-8")
    print(f"COMPILE_DONE failed={failed} seconds={time.monotonic() - started:.0f}", flush=True)
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
