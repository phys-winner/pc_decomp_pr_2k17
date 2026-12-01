"""Compile the PreyDll lift to Android ARM64 objects. Objects only; no link."""
import hashlib
import os
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
GENERATED = ROOT / "generated" / "preydll"
# PREY_LIFTED_SOURCES / PREY_LIFTED_OBJECTS: compile another shape of the same units (for example
# tools/localflags.py's build/localflags/src) into its own object folder.  recomp_dispatch.c,
# recomp_imports.c and eh64.c always come from the canonical lift.
# Default since 2026-11-21: tools/localflags.py --restrict output (lift_prey.py runs it after
# direct_calls.py); PREY_LIFTED_SOURCES=generated/preydll builds the canonical shape.
UNITS = Path(os.environ.get("PREY_LIFTED_SOURCES", str(ROOT / "build" / "localflags-r" / "src")))
OUT = Path(os.environ.get("PREY_LIFTED_OBJECTS", str(ROOT / "build" / "arm64" / "objects-lfr")))
NDK = Path(os.environ.get("ANDROID_NDK", r"C:\Users\Xilonen\AppData\Local\Android\Sdk\ndk\27.2.12479018"))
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


# PERF-PLAN 5.1: extra flags for every lifted unit, e.g. PGO
#   PREY_LIFTED_EXTRA_FLAGS="-fprofile-instr-generate" (instrumented objects, own PREY_LIFTED_OBJECTS dir)
#   PREY_LIFTED_EXTRA_FLAGS="-fprofile-instr-use=build/pgo/prey.profdata"
# They are part of the stamp digest, so switching rebuilds.
EXTRA_FLAGS = os.environ.get("PREY_LIFTED_EXTRA_FLAGS", "").split()
# PERF-PLAN 5.2: optimizer limits.  LLVM's capture tracking gives up after 100 uses of a pointer
# (capture-tracking-max-uses-to-explore), and every `c->reg` of a lifted function is a use of `c`,
# so in any function of more than a few dozen instructions `CPU *restrict c` counted as captured:
# each guest load or store could then alias every register, and stores to `c` that the next
# instruction overwrites, or loads of a register that was just stored, stayed in the code.
#   PREY_LIFTED_OPT_FLAGS="-mllvm -capture-tracking-max-uses-to-explore=1000000 ..." (all units)
#   PREY_LIFTED_OPT_SKIP=...   units that keep the default limits: 0630 (72 MB of jump tables), 0157 and
#   0461 (one 8-12k-line function each; with the limits raised they did not finish in 30 minutes)
OPT_FLAGS = os.environ.get("PREY_LIFTED_OPT_FLAGS", "").split()
OPT_SKIP = set(filter(None, os.environ.get("PREY_LIFTED_OPT_SKIP",
                                           "recomp_funcs_0630,recomp_funcs_0157,recomp_funcs_0461").split(",")))


def unit_flags(src: Path, text: bytes):
    flags = list(FLAGS) + EXTRA_FLAGS
    if OPT_FLAGS and src.stem not in OPT_SKIP:
        flags += OPT_FLAGS
    if any(rip in text for rip in ZBUF_GUARD_RIPS):
        flags.append("-DPREY_ZBUF_GUARD=1")
    return flags


def compile_one(src: Path):
    obj = OUT / (src.stem + ".o")
    stamp = obj.with_suffix(".stamp")
    text = src.read_bytes()
    flags = unit_flags(src, text)
    sha = hashlib.sha256(text)
    sha.update("\0".join(flags).encode("utf-8"))
    for header in RUNTIME_HEADERS:
        sha.update(header.name.encode("utf-8") + b"\0" + header.read_bytes())
    digest = sha.hexdigest()
    if obj.exists() and stamp.exists() and stamp.read_text(encoding="utf-8").strip() == digest:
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
    sources += [GENERATED / "recomp_dispatch.c", GENERATED / "recomp_imports.c", ROOT / "native" / "runtime64" / "eh64.c"]
    jobs = int(os.environ.get("PREY_LIFTED_JOBS", "0")) or max(1, (os.cpu_count() or 4) - 2)
    print(f"COMPILE_START sources={len(sources)} jobs={jobs}", flush=True)
    started = time.monotonic()
    failed = 0
    done = 0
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
    print(f"COMPILE_DONE failed={failed} seconds={time.monotonic() - started:.0f}", flush=True)
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
