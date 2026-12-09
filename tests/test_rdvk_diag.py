"""Pattern compare and Vulkan memory-type names for the Adreno diagnostics."""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_pattern_and_memflags():
    zig = shutil.which("zig")
    if not zig:
        raise RuntimeError("zig cc is required")
    source = r'''
#include "android/vulkan/rdvk_diag_pure.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    uint8_t a[64], b[64];
    rdvk_diag_pattern(a, 64, 3);
    assert(!rdvk_diag_compare(a, 64, 3, NULL));
    rdvk_diag_pattern(b, 64, 4);
    assert(rdvk_diag_compare(a, 64, 4, NULL));
    assert(memcmp(a, b, 64) != 0);
    a[9] ^= 1;
    size_t off = 99;
    assert(rdvk_diag_compare(a, 64, 3, &off) && off == 9);
    char names[64];
    rdvk_diag_memflags(0x1u | 0x2u | 0x4u | 0x8u | 0x10u, names, sizeof names);
    assert(!strcmp(names, "DL|HV|HC|HCACHED|LAZY"));
    rdvk_diag_memflags(0, names, sizeof names);
    assert(!strcmp(names, "-"));
    assert(!strcmp(rdvk_diag_skip_name(1), "alloc_heavy"));
    assert(!strcmp(rdvk_diag_skip_name(2), "alloc_heavy2"));
    assert(!strcmp(rdvk_diag_skip_name(3), "alloc_result"));
    assert(!strcmp(rdvk_diag_skip_name(4), "alloc_mark"));
    assert(!strcmp(rdvk_diag_skip_name(5), "alloc_image"));
    assert(!strcmp(rdvk_diag_skip_name(6), "budget"));
    assert(!strcmp(rdvk_diag_skip_name(7), "no_pool"));
    assert(!strcmp(rdvk_diag_skip_name(8), "unsupported"));
    assert(!strcmp(rdvk_diag_skip_name(9), "vk_error"));
    assert(!strcmp(rdvk_diag_skip_name(0), "vk_error"));
    assert(rdvk_diag_rgba8(0, 0, 0, 1) == 0xFF000000u);
    assert(rdvk_diag_rgba8(1, 0, 0, 1) == 0xFF0000FFu);
    assert(rdvk_diag_rgba8(0, 1, 0, 1) == 0xFF00FF00u);
    assert(rdvk_diag_rgba8(0, 0, 1, 1) == 0xFFFF0000u);
    assert(rdvk_diag_rgba8(1, 1, 1, 1) == 0xFFFFFFFFu);
    assert(rdvk_diag_rgba8(1, 1, 0, 1) == 0xFF00FFFFu);
    return 0;
}
'''
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "diag.c"
        path.write_text(source, encoding="utf-8")
        binary = Path(folder) / "diag"
        subprocess.run([zig, "cc", "-Werror", "-I", str(ROOT), str(path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
