"""The scene depth copy in cached memory that is not coherent (Mali): Texture::cached_read in objects.cpp and context.cpp."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
LIB = ROOT / "android/vulkan/lib"
OBJECTS = (LIB / "objects.cpp").read_text(encoding="utf-8")
CONTEXT = (LIB / "context.cpp").read_text(encoding="utf-8")

STUBS = r'''
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "android/vulkan/lib/lever.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
namespace d3d { constexpr uint32_t CPU_ACCESS_READ = 0x20000, CPU_ACCESS_WRITE = 0x10000; }
struct Allocation { VkDeviceMemory memory{}; VkDeviceSize offset = 0, size = 0; uint8_t* mapped = nullptr; };
struct Texture { uint32_t cpu = 0; Allocation linear_memory; std::vector<VkDeviceSize> sub_offset; std::vector<uint32_t> sub_pitch; uint8_t cached_read = 0; uint64_t last_use = 0; };
/* Submissions up to `fence` have ended, `now` is being recorded; the marker plays no part here. */
struct Fake { VkDevice device{}; VkPhysicalDeviceMemoryProperties memory_properties{}; uint64_t now = 10, fence = 9; int blocked = 0;
    uint64_t serial() const { return now; }
    bool staged_write_ready(uint64_t s, bool blocking) { CHECK(s < now); if (s <= fence) return true; if (!blocking) return false; fence = s; ++blocked; return true; } } gpu;
struct { void flush() { ++gpu.now; } } g_ctx;
/* `memory` is what the GPU sees, `cpu` what the caches hold: only the two calls move bytes between them. */
std::vector<uint8_t> memory, cpu;
int flushes, invalidates;
VkResult flush(VkDevice, uint32_t n, const VkMappedMemoryRange* r) { CHECK(n == 1 && !r->offset && r->size == VK_WHOLE_SIZE); memory = cpu; ++flushes; return VK_SUCCESS; }
VkResult invalidate(VkDevice, uint32_t n, const VkMappedMemoryRange* r) { CHECK(n == 1 && !r->offset && r->size == VK_WHOLE_SIZE); cpu = memory; ++invalidates; return VK_SUCCESS; }
struct { VkResult (*vkFlushMappedMemoryRanges)(VkDevice, uint32_t, const VkMappedMemoryRange*) = flush;
         VkResult (*vkInvalidateMappedMemoryRanges)(VkDevice, uint32_t, const VkMappedMemoryRange*) = invalidate; } vk;
void vk_check(VkResult r, const char*) { CHECK(r == VK_SUCCESS); }
std::string mode, last;
std::string property(const char* name) { CHECK(!strcmp(name, "debug.prey.rdvk_cachedread")); return mode; }
void log(const char* f, ...) { char b[400]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); last = b; }
namespace lever = rdvk::lever;
'''

MAIN = r'''
uint8_t pick(std::vector<uint32_t> types, uint32_t access = d3d::CPU_ACCESS_READ, VkDeviceSize size = 1 << 20, bool data = false, uint32_t bits = ~0u) {
    gpu.memory_properties = {};
    for (uint32_t f : types) gpu.memory_properties.memoryTypes[gpu.memory_properties.memoryTypeCount++].propertyFlags = f;
    Texture t; t.cpu = access;
    VkMemoryRequirements req{size, 64, bits};
    return cached_read_wanted(&t, req, data);
}
int main(int, char** argv) {
    mode = argv[1];
    const int on = atoi(argv[2]);
    CHECK(pick({7, 11, 17, 33}) == on);             /* Mali, driver r44p1 */
    CHECK(pick({7, 15, 11}) == 0);                  /* Adreno: cached and coherent, the usual path has it */
    CHECK(pick({15}) == 0 && pick({7}) == 0 && pick({1, 7}) == 0);
    CHECK(pick({7, 11}, d3d::CPU_ACCESS_READ, 1 << 20, false, 1) == 0);     /* the buffer may not live there */
    CHECK(pick({7, 11}, d3d::CPU_ACCESS_WRITE) == 0 && pick({7, 11}, d3d::CPU_ACCESS_READ | d3d::CPU_ACCESS_WRITE) == 0);
    CHECK(pick({7, 11}, d3d::CPU_ACCESS_READ, 16383) == 0 && pick({7, 11}, d3d::CPU_ACCESS_READ, 16384) == on);
    CHECK(pick({7, 11}, d3d::CPU_ACCESS_READ, 1 << 20, true) == 0);

    Texture t; t.cached_read = 0;
    cached_read_sync(&t); cached_read_sync(&t, true); cached_read_mark(&t);
    CHECK(!flushes && !invalidates);                /* every other copy: nothing happens */
    memory.assign(4096, 1); cpu.assign(4096, 2);
    t.linear_memory.mapped = cpu.data(); t.linear_memory.size = 4096; t.sub_offset = {0}; t.sub_pitch = {64};
    t.cached_read = 1;
    cached_read_mark(&t);
    CHECK(!flushes && cpu[0] == 2);                 /* the marks belong to mode 2 */
    cached_read_sync(&t);
    CHECK(invalidates == 1 && cpu[4095] == 1);
    t.cached_read = 2;
    cached_read_mark(&t);
    CHECK(flushes == 1 && memory[0] == 0xC4 && memory[4095] == 0xC4);
    memory.assign(4096, 3);                         /* the GPU's copy */
    cached_read_sync(&t);
    cached_read_check(&t, 0, 64, 0);
    CHECK(last.find("maps=1 words=1024 stale=0") != std::string::npos && last.find(" ok") != std::string::npos);
    t.last_use = 10;                                /* recorded, not submitted: the old contents stay */
    cached_read_mark(&t);
    gpu.now = 11;                                   /* submitted, the fence is open */
    cached_read_mark(&t);
    CHECK(flushes == 1 && !gpu.blocked);
    t.last_use = 11;
    cached_read_finish(&t);                         /* a CPU access outside Map submits and waits for the fence */
    CHECK(gpu.now == 12 && gpu.fence == 11 && gpu.blocked == 1);
    cached_read_finish(&t);
    CHECK(gpu.now == 12 && gpu.blocked == 1);
    Texture plain; plain.last_use = 12;
    cached_read_finish(&plain);
    CHECK(gpu.now == 12 && gpu.blocked == 1);       /* every other copy: neither */
    cached_read_mark(&t);
    CHECK(flushes == 2);
    memory.assign(4096, 3);                         /* without the invalidation the check must fail */
    for (int i = 0; i < 599; ++i) cached_read_check(&t, 0, 64, 0);
    CHECK(last.find("maps=600") != std::string::npos && last.find("stale=613376 ") != std::string::npos && last.find("FAILED") != std::string::npos);
    puts("ok");
}
'''


def function(source, head):
    start = source.index(head)
    return source[start:source.index("\n}\n", start) + 3]


def test_choice_and_sync(tmp_path):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    sync = CONTEXT[CONTEXT.index("static void cached_read_sync("):CONTEXT.index("uint32_t Context::map(Resource* r")]
    (tmp_path / "t.cpp").write_text(STUBS + function(OBJECTS, "uint8_t cached_read_wanted(") + sync + MAIN, encoding="utf-8")
    built = subprocess.run([zig, "c++", "-std=c++20", "-O1", "-w", "-I", str(ROOT), "-I", str(ROOT / "third_party/dxvk/include/vulkan/include"),
                            str(tmp_path / "t.cpp"), "-o", str(tmp_path / "t.exe")], capture_output=True, text=True)
    assert not built.returncode, built.stderr[-4000:]
    for mode, on in (("", "1"), ("1", "1"), ("0", "0"), ("2", "2"), ("-1", "0")):
        out = subprocess.run([str(tmp_path / "t.exe"), mode, on], capture_output=True, text=True).stdout
        assert out == "ok\n", (mode, out)


def test_map_invalidates_after_the_wait_and_before_the_pointer():
    body = function(CONTEXT, "uint32_t Context::map(Resource* r")
    staging = body[body.index("if (t->usage == d3d::USAGE_STAGING) {"):body.index("if (t->usage == d3d::USAGE_DYNAMIC) {")]
    order = [staging.index(s) for s in ("return DXGI_ERROR_WAS_STILL_DRAWING", "timed_wait_for(t, type, flags)",
                                         "if (t->cached_read && !gpu.staged_write_ready(t->last_use, ", "cached_read_sync(t)", "out->pData")]
    assert order == sorted(order)
    # Not inside the branch that waits: a map that does not wait gets the invalidation too.
    assert "        }\n        if (t->cached_read == 2) {" in staging and "} else cached_read_sync(t);\n        out->pData" in staging


def test_every_cpu_access_has_its_sync():
    """Each use of the mapped pointer of a staging copy, except the ones that only dynamic textures or fresh copies reach."""
    uses = [m.start() for m in re.finditer(r"->linear_memory\.mapped", CONTEXT)]
    names = []
    for at in uses:
        before = CONTEXT[max(0, at - 420):at]
        names.append("cached_read_sync(" in before or "cached_read != 2" in before or "static void cached_read_check(" in before
                     or CONTEXT[at:at + 40].startswith("->linear_memory.mapped = s.data"))
    assert len(uses) == 6 and all(names), names
    # Whoever else reads the pointer must be looked at.
    for path in sorted(LIB.glob("*")):
        if path.suffix in (".cpp", ".inc", ".h") and path.name not in ("context.cpp", "objects.cpp"):
            assert "linear_memory.mapped" not in path.read_text(encoding="utf-8"), path.name


def test_cpu_access_outside_map_waits_for_the_fence():
    """The buffer marker may be ahead of the fence, and an invalidation before the end of the submission is worth nothing."""
    assert CONTEXT.count("cached_read_finish(t);\n        cached_read_sync(t);") == 1       # update_subresource
    assert CONTEXT.count("cached_read_finish(s);\n        cached_read_sync(s);") == 1       # the BC path of copy_region


def test_every_copy_into_a_staging_copy_becomes_visible_to_the_cpu():
    ends = [m.end() for m in re.finditer(r"vkCmdCopy(?:ImageTo)?Buffer\(cmd_, [^;]*?\b[td]->linear, [^;]*;", CONTEXT)]
    assert len(ends) == 4
    for at in ends:
        after = CONTEXT[at:at + 1700]
        barrier = after[:after.index("use(")] if "use(" in after else after
        assert "VK_PIPELINE_STAGE_HOST_BIT" in barrier
