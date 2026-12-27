"""Differential checks against existing private lift fragments, no regeneration."""
import os
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import re
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "android/host"
RUNTIME = ROOT / "native/runtime64"
WALK = (0x1805FA161, 0x1806146E1)
INSERT = (0x1805FC560, 0x180616AE0)


def source(moon, restricted=True):
    tree = (("generated/preydll", "generated/whiplash"),
            ("build/localflags-r/src", "build/whiplash-localflags-r/src"))[restricted][moon]
    path = ROOT / tree / f"recomp_funcs_{123+2*moon:04d}.c"
    if not path.exists():
        pytest.skip(f"local lift required: {path}")
    return path.read_text()


def body(text, va):
    i = text.index(f"void L_{va:012X}(")
    return text[i:text.index("\n}", i)+2]


def test_walk_equivalence():
    for restricted in (False, True):
        for offset in (0, 0x163):
            def relative(moon):
                start = WALK[moon]
                code = body(source(moon, restricted), start+offset)
                code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
                code = re.sub(r"(000|0x)(18[0-9A-F]{7})",
                              lambda m: m[1]+str(int(m[2],16)-start), code)
                return "".join(code.split())
            assert relative(0) == relative(1)


def compile_executable(tmp_path, sources, *flags):
    cc = ["zig", "cc", "-Wno-parentheses-equality"] if os.name == "nt" else ["cc"]
    if not shutil.which(cc[0]):
        pytest.skip(f"{cc[0]} required")
    exe = tmp_path / ("check.exe" if os.name == "nt" else "check")
    subprocess.run([*cc, "-O2", "-std=c11", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
                    "-I"+str(tmp_path), "-I"+str(RUNTIME), *flags, *map(str, sources),
                    "-lm", "-o", str(exe)], check=True)
    return exe


def compile_run(tmp_path, sources, *flags):
    exe = compile_executable(tmp_path, sources, *flags)
    subprocess.run([str(exe)], check=True, timeout=90)


@pytest.fixture(scope="module", params=(0, 1), ids=("base", "moon"))
def compiled_pathfinder(request, tmp_path_factory):
    moon = request.param
    cc = ["zig", "cc", "-Wno-parentheses-equality"] if os.name == "nt" else ["cc"]
    if not shutil.which(cc[0]):
        pytest.skip(f"{cc[0]} required")
    tmp_path = tmp_path_factory.mktemp("path-oracle")
    text = source(moon)
    walk = WALK[moon]
    # The fixture records entry to the actual insert boundary and replaces
    # only the stateful insert and the two exits *after* the comparison.
    oracle = '#include "cpu64.h"\n#include "localflags64.h"\n'
    oracle += text[text.index("/* Guest memory:"):text.index("\nvoid L_")] + "\n"
    oracle += f"""
void observe_insert(CPU *);
void record_exit(CPU *, int);
void L_{INSERT[moon]:012X}(CPU *c) {{ observe_insert(c); }}
void L_{walk+0x18d:012X}(CPU *c) {{ record_exit(c,1); }}
void L_{walk+0x1a7:012X}(CPU *c) {{ record_exit(c,2); }}
"""
    oracle += body(text, walk) + "\n" + body(text, walk+0x163)
    oracle += f"""
void oracle_walk(CPU *c) {{ L_{walk:012X}(c); }}
void oracle_resume(CPU *c) {{ L_{walk+0x163:012X}(c); }}
"""
    src = tmp_path / "oracle.c"
    src.write_text(oracle)
    obj = tmp_path / "oracle.o"
    subprocess.run([*cc, "-O2", "-std=c11", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
                    "-I"+str(RUNTIME), "-c", str(src), "-o", str(obj)], check=True)
    def build(mutate):
        target = tmp_path / str(mutate)
        target.mkdir()
        return path_executable(target, moon, obj, mutate)
    # Independent compiler jobs share only the read-only oracle object.
    with ThreadPoolExecutor(max_workers=3) as pool:
        return dict(enumerate(pool.map(build, range(3))))


def path_executable(tmp_path, moon, obj, mutate):
    kernel = (HOST / "prey_native_pathfinder.inc").read_text()
    if mutate:
        changed = (kernel.replace("winner = node+0x40", "winner = node+0x48") if mutate == 1 else
                   kernel.replace("wr32(c->rax+0x2c, c->rcx)", "wr32(c->rax+0x2c, c->rcx ^ 1)"))
        assert changed != kernel
        kernel = changed
    (tmp_path / "prey_native_pathfinder.inc").write_text(kernel)
    return compile_executable(tmp_path, [ROOT / "tests/test_native_pathfinder.c", obj],
                              f"-DMOON={moon}", f"-DMUTATE={mutate}")


@pytest.mark.parametrize("mutate", (0, 1, 2), ids=("clean", "pick-mutation", "store-mutation"))
def test_pathfinder(compiled_pathfinder, mutate):
    subprocess.run([str(compiled_pathfinder[mutate])], check=True, timeout=90)


def test_import_chain_start(tmp_path):
    text = (HOST / "win64.c").read_text()
    # Execute the shipped switch through step zero and count provider
    # calls. Stand in for the unrelated later steps with a single success.
    prefix = text[text.index("static int import_chain("):text.index("    IMPORT_STEP(1)")]
    src = tmp_path / "chain.c"
    src.write_text(r'''
#include "cpu64.h"
#include <assert.h>
enum { IMPORT_CRT=1, IMPORT_KERNEL=2, IMPORT_USER=4 };
static int dll_checks, platform_checks;
static int check_dll(const char *dll, const char *s) { ++dll_checks; return strcmp(dll,s); }
#define strcasecmp check_dll
static int prey_platform_import(CPU *c, const char *dll, const char *name) {
    ++platform_checks; return !strcmp(name,"platform");
}
static int win64_stdio_call(CPU *c, const char *n) { return 0; }
static int win64_math_call(CPU *c, const char *n) { return 1; }
''' + prefix + r'''
    IMPORT_STEP(1)
    IMPORT_DONE;
    }
    return 0;
}
int main(void) {
    CPU c={0};
    unsigned step=99;
    uint64_t handle=5;
    c.rcx=(uintptr_t)&handle;
    assert(import_chain(&c,"GfeSDK.dll","NVGSDK_Create",0,0,&step));
    assert(!step && !handle && c.rax==(uint32_t)-1022 && c.rsp==8 && !platform_checks);
    assert(import_chain(&c,"x","platform",0,step,&step) && !step && c.rsp==16);
    assert(import_chain(&c,"x","powf",1,step,&step) && !step && c.rsp==24);
    assert(import_chain(&c,"x","later",0,step,&step) && step==1 && c.rsp==32);
    assert(import_chain(&c,"x","later",0,step,&step) && step==1 && c.rsp==40);
    assert(dll_checks==4 && platform_checks==3);
    return 0;
}
''')
    compile_run(tmp_path, [src])

def test_android_walk(tmp_path):
    """Run the Android-compiled tree reduction under Unicorn when available."""
    import sys
    pytest.importorskip("unicorn")
    if os.name != "nt":
        pytest.skip("uses the Windows NDK")
    sys.path.insert(0, str(ROOT / "tools"))
    import build_android
    clang = build_android.clang_bin() / "clang.exe"
    if not clang.exists():
        pytest.skip("NDK required")
    kernel = (HOST / "prey_native_pathfinder.inc").read_text()
    scan = kernel[kernel.index("typedef struct { uint64_t node"):kernel.index("/* 1806147A4")]
    src = tmp_path / "scan.c"
    src.write_text('''#include "cpu64.h"
static int scan_entry(uint64_t head, uint64_t count, void *pick);
int entry(uint64_t head, uint64_t count, void *pick) {
    return scan_entry(head, count, pick);
}
''' + scan + '''
static int scan_entry(uint64_t head, uint64_t count, void *pick) {
    return path_minimum(head, count, 0x1.fffffep127f, pick);
}
void *memcpy(void *dst, const void *src, size_t n) {
    volatile uint8_t *d = dst;
    for (size_t i=0; i<n; ++i) d[i] = ((const uint8_t *)src)[i];
    return dst;
}
''')
    binary = tmp_path / "walk.bin"
    subprocess.run([str(clang), "--target=aarch64-linux-android30", "-O2", "-fno-stack-protector",
                    "-fno-strict-aliasing", "-ffunction-sections", "-nostdlib", "-no-pie",
                    "-Wl,--oformat=binary,-Ttext=0x10000,-e,entry", "-I"+str(RUNTIME),
                    str(src), "-o", str(binary)], check=True)
    # Isolate Unicorn's Windows exception handler from pytest's faulthandler.
    subprocess.run([sys.executable, "-B", str(Path(__file__)), str(binary)], check=True)


def run_android(binary):
    import random
    import struct
    import unicorn as uc
    from unicorn import arm64_const as arm
    m = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
    m.mem_map(0x10000, 0x400000)
    m.mem_write(0x10000, binary.read_bytes())
    rng = random.Random(12)
    head, out, base = 0x20000, 0x21000, 0x30000
    for case in range(50):
        n = 10001 if case < 4 else rng.randrange(1, 200)
        data = bytearray(n*232)
        order = list(range(n))
        rng.shuffle(order)
        costs = [float(rng.randrange(-10, 10)) for _ in range(n)]
        if case % 5 == 0:
            costs = [0.0 if i%2 else -0.0 for i in range(n)]
        if case % 5 == 1:
            costs[n//2] = float("nan")
        def link(lo, hi):
            if lo == hi:
                return head
            mid = (lo+hi)//2
            offset = 232*order[mid]
            struct.pack_into("<Q8xQ", data, offset, link(lo,mid), link(mid+1,hi))
            struct.pack_into("<f", data, offset+0xe0, costs[mid])
            return base+offset
        m.mem_write(head+8, struct.pack("<Q", link(0,n)))
        m.mem_write(base, bytes(data))
        for reg, val in ((arm.UC_ARM64_REG_X0, head), (arm.UC_ARM64_REG_X1, n),
                         (arm.UC_ARM64_REG_X2, out), (arm.UC_ARM64_REG_SP, 0x400000),
                         (arm.UC_ARM64_REG_LR, 0x18000)):
            m.reg_write(reg, val)
        m.emu_start(0x10000, 0x18000, count=5000000)
        assert m.reg_read(arm.UC_ARM64_REG_PC) == 0x18000
        assert m.reg_read(arm.UC_ARM64_REG_X0) == int(case % 5 != 1)
        if case % 5 != 1:
            best = min(costs)
            first = base+232*order[costs.index(best)]+0x40
            last = next(x for x in reversed(costs) if x == best)
            assert m.mem_read(out, 12) == struct.pack("<Qf", first, last)


if __name__ == "__main__":
    import sys
    run_android(Path(sys.argv[1]))
