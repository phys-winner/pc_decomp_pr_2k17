"""Read the existing lifts only. All compilation and mutation files are temporary."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import os
import re
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "android/host"
RUNTIME = ROOT / "native/runtime64"
# ids, closest, vertices, point, chkstk, no-island constant
BASE = (0x180642350, 0x1806414E0, 0x180642AD0, 0x18060C270, 0x181B776E0, 0x181C7EB40)
MOON = (0x18065D5C0, 0x18065C750, 0x18065DD40, 0x180626A60, 0x181CA6880, 0x181DBDAB0)
READ_COUNTER = '''
#ifndef MESH_BENCH_UNCOUNTED
void mesh_observe_read(uint64_t);
#define MESH_READ(type, name) static inline type mesh_##name(uint64_t a) { \\
    mesh_observe_read(a); return name(a); }
MESH_READ(uint8_t, rd8)
MESH_READ(uint16_t, rd16)
MESH_READ(uint32_t, rd32)
MESH_READ(uint64_t, rd64)
#undef MESH_READ
#undef rd8
#undef rd16
#undef rd32
#undef rd64
#define rd8 mesh_rd8
#define rd16 mesh_rd16
#define rd32 mesh_rd32
#define rd64 mesh_rd64
#endif
'''


def bodies(moon, restricted):
    if restricted:
        folder = ROOT / ("build/whiplash-localflags-r/src" if moon else "build/localflags-r/src")
    else:
        folder = ROOT / ("generated/whiplash" if moon else "generated/preydll")
    units = (131, 131, 131, 126, 590) if moon else (129, 129, 129, 124, 562)
    result = []
    for va, unit in zip(MOON if moon else BASE, units):
        path = folder / f"recomp_funcs_{unit:04d}.c"
        if not path.exists():
            pytest.skip(f"local lift required: {path}")
        s = path.read_text()
        start = s.index(f"void L_{va:012X}(")
        result.append(s[start:s.index("\n}", start)+2])
    return result, s[s.index("/* Guest memory:"):s.index("\nvoid L_")] if restricted else ""


def normalized(body, addresses, entry):
    # Compare every C statement including local flags and effective addresses.
    # Relocate entry-relative PCs, helper targets and the single RIP load.
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    def relocate(m):
        va = int(m[2], 16)
        if va in addresses:
            return m[1] + f"symbol{addresses.index(va)}"
        assert entry <= va < entry+0x800
        return m[1] + f"pc{va-entry}"
    return "".join(re.sub(r"(0x|000)(18[0-9A-F]{7})", relocate, body).split())


def test_mesh_edition_equivalence():
    for restricted in (False, True):
        base, _ = bodies(False, restricted)
        moon, _ = bodies(True, restricted)
        for i in range(5):
            assert normalized(base[i], BASE, BASE[i]) == normalized(moon[i], MOON, MOON[i])


def oracle(tmp_path, moon):
    funcs, volatile = bodies(moon, True)
    ids, closest, vertices, point, probe, const = MOON if moon else BASE
    # Stack limit below the allocated test frame. Keep the actual probe.
    code = '''
#include "cpu64.h"
#include "instructions/cpu64_instructions.h"
#include "localflags64.h"
#define rd_gs64(off) 0ull
void guest_unsupported(uint64_t va, const char *why) { abort(); }
int64_t g_image_delta;
static float missing = -1.0f;
'''
    code += volatile + "\n" + READ_COUNTER
    code += "\n".join(funcs[i] for i in (0, 2, 3, 4, 1))
    code += f"\nvoid oracle_init(void) {{ g_image_delta=(uintptr_t)&missing-0x{const:X}ull; }}\n"
    code += "void (*hot_raw(uint64_t va))(CPU *) { switch(va) {\n"
    for va in (ids, closest, vertices, point, probe):
        code += f"case 0x{va:X}ull: return L_{va:012X};\n"
    code += "default: abort(); } }\n"
    path = tmp_path / "mesh_oracle.c"
    path.write_text(code)
    return path


@pytest.fixture(scope="module", params=(False, True), ids=("base", "moon"))
def compiled_mesh(request, tmp_path_factory):
    cc = ["zig", "cc", "-Wno-parentheses-equality"] if os.name == "nt" else ["cc"]
    if not shutil.which(cc[0]):
        pytest.skip(f"{cc[0]} required")
    folder = tmp_path_factory.mktemp("mesh-oracle")
    obj = folder / "oracle.o"
    subprocess.run([*cc, "-O2", "-std=c11", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
                    "-fno-math-errno", "-I"+str(RUNTIME), "-c", str(oracle(folder, request.param)),
                    "-o", str(obj)], check=True)
    def build(mutate):
        target = folder / str(mutate)
        target.mkdir()
        return mesh_executable(target, request.param, cc, obj, mutate)
    # Independent compiler jobs share only the read-only oracle object.
    with ThreadPoolExecutor(max_workers=3) as pool:
        return dict(enumerate(pool.map(build, range(3))))


def mesh_executable(tmp_path, moon, cc, obj, mutate):
    kernel = (HOST / "prey_native_mesh.inc").read_text()
    if mutate:
        changed = (kernel.replace("id = (tile << 10)", "id = (tile << 11)") if mutate == 1 else
                   kernel.replace("wr32(distance, best->distance)", "wr32(distance, best->distance ^ 1)"))
        assert changed != kernel
        kernel = changed
    (tmp_path / "prey_native_mesh.inc").write_text(kernel)
    (tmp_path / "read_counter.inc").write_text(READ_COUNTER)
    native = (HOST / "prey_native.c").read_text()
    i = native.index("static int test_same_exit(")
    (tmp_path / "same_exit.inc").write_text(native[i:native.index("\n}", i)+2])
    exe = tmp_path / ("mesh.exe" if os.name == "nt" else "mesh")
    subprocess.run([*cc, "-O2", "-std=c11", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
                    "-fno-math-errno", f"-DMOON={int(moon)}", f"-DMUTATE={int(mutate)}",
                    "-I"+str(tmp_path), "-I"+str(RUNTIME), str(ROOT / "tests/test_native_mesh.c"),
                    str(obj), "-lm", "-o", str(exe)], check=True)
    return exe


@pytest.mark.parametrize("mutate", (0, 1, 2), ids=("clean", "id-mutation", "store-mutation"))
def test_mesh_oracle(compiled_mesh, mutate):
    subprocess.run([str(compiled_mesh[mutate])], check=True, timeout=30)


def test_mesh_neon(tmp_path):
    # Unicorn's Windows exception handler probes memory on startup. Isolate
    # it from pytest's first-chance exception reporting.
    pytest.importorskip("unicorn")
    if os.name != "nt":
        pytest.skip("uses the Windows NDK")
    sys.path.insert(0, str(ROOT / "tools"))
    import build_android
    clang = build_android.clang_bin() / "clang.exe"
    if not clang.exists():
        pytest.skip("NDK required")
    subprocess.run([sys.executable, "-B", str(Path(__file__)), str(tmp_path), str(clang)], check=True)


def run_neon(tmp_path, clang):
    """Run the actual Android tile loop including LD3 lane loads, guards and tail."""
    import random
    import struct
    import unicorn as uc
    from unicorn import arm64_const as arm
    kernel = (HOST / "prey_native_mesh.inc").read_text()
    loop = kernel[kernel.index("typedef struct {"):kernel.index("static uint32_t mesh_lookup")]
    src = tmp_path / "tile.c"
    src.write_text('''#include "cpu64.h"
#include <arm_neon.h>
''' + loop + '''
int entry(MeshQuery *q, const uint32_t *box) {
    const uint32_t origin[3]={0}, size[3]={1048576,1048576,1048576};
    return mesh_tile(q, 1, origin, size, box);
}
''')
    binary = tmp_path / "tile.bin"
    subprocess.run([str(clang), "--target=aarch64-linux-android30", "-O2", "-fno-stack-protector",
                    "-fno-strict-aliasing", "-ffunction-sections", "-nostdlib", "-no-pie",
                    "-Wl,--oformat=binary,-Ttext=0x10000,-e,entry", "-I"+str(RUNTIME),
                    str(src), "-o", str(binary)], check=True)
    m = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
    m.mem_map(0x10000, 0x30000)
    m.mem_write(0x10000, binary.read_bytes())
    # End the vertex array exactly at the end of the mapping.
    v = 0x40000-6*97
    m.mem_write(0x22000, struct.pack("<Q", 0x23000))
    m.mem_write(0x23008, struct.pack("<QQ", 0x24000, v))
    rng = random.Random(70)
    for case in range(400):
        n = rng.randrange(1, 50)
        limit = rng.choice([0, 1, 7, 8, 9, 17, 64])
        verts = [tuple(rng.randrange(65536) * 16 for _ in range(3)) for _ in range(97)]
        tris = [[rng.randrange(97) for _ in range(3)] for _ in range(n)]
        tris[0][2] = 96
        lo = [rng.randrange(1048576) for _ in range(3)]
        hi = [rng.randrange(1048576) for _ in range(3)]
        if case % 3 == 0:
            lo, hi = [0]*3, [1048576]*3
            if limit and limit < n:
                tris[limit][0] = 65535  # Unmapped. Must not gather this lane.
        elif case % 3 == 1:
            lo = hi = list(verts[96])
        expected = []
        for i, tri in enumerate(tris):
            if all(max(verts[t][k] for t in tri) >= lo[k] and min(verts[t][k] for t in tri) <= hi[k]
                   for k in range(3)):
                expected.append(1024+i)
                if len(expected) == limit:
                    break
        m.mem_write(v, b"".join(struct.pack("<HHH", *(x >> 4 for x in xyz)) for xyz in verts))
        m.mem_write(0x24000, b"".join(struct.pack("<HHH14x", *t) for t in tris))
        m.mem_write(0x23028, struct.pack("<H", n))
        m.mem_write(0x20000, struct.pack("<QQQQf", 0x22000, 0x26000, limit, 0, 0))
        m.mem_write(0x21000, struct.pack("<6I", *lo, *hi))
        m.mem_write(0x26000, b"\xff"*256)
        m.reg_write(arm.UC_ARM64_REG_X0, 0x20000)
        m.reg_write(arm.UC_ARM64_REG_X1, 0x21000)
        m.reg_write(arm.UC_ARM64_REG_SP, 0x30000)
        m.reg_write(arm.UC_ARM64_REG_LR, 0x18000)
        m.emu_start(0x10000, 0x18000, count=100000)
        assert m.reg_read(arm.UC_ARM64_REG_PC) == 0x18000
        assert struct.unpack("<Q", m.mem_read(0x20018, 8))[0] == len(expected)
        assert list(struct.unpack("<64I", m.mem_read(0x26000, 256))) == expected + [0xffffffff]*(64-len(expected))


if __name__ == "__main__":
    run_neon(Path(sys.argv[1]), Path(sys.argv[2]))
