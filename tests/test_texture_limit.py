"""Exercise the production DDS mip policy without Android dependencies."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_cookie_mips_survive_constrained_and_game_limits(tmp_path):
    body = (ROOT / "android/host/prey_texture_limit.c").read_text()
    body = body.replace('#include "win64.h"', '').replace('#include "../vulkan/rdvk_memory.h"', '')
    program = r"""
#include <stdint.h>
#include <string.h>
#include <assert.h>
typedef struct { uint64_t r13, rcx; } CPU;
static struct { int constrained; } prey_budget;
static uint32_t game_skip=2, min_mips=8;
#define GVA(a) ((uintptr_t)((a)==0x182B1C4ECull ? &game_skip : &min_mips))
static uint32_t rd32(uint64_t a) { uint32_t v; memcpy(&v,(void*)(uintptr_t)a,4); return v; }
static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v,(void*)(uintptr_t)a,8); return v; }
/* PRODUCTION */
int main(void) {
    unsigned char image[0xb0]={0};
    CPU c={ (uintptr_t)image, 8 };
    uint32_t mips=8; memcpy(image+0x28,&mips,4); image[0xa0]=25;
    const char* names[]={"textures/lights/ArkFlashlight.dds", "Textures/Lights/projectors/test01.dds"};
    prey_texture_cache_limits(0x5fe,2);
    for(int constrained=0;constrained<=1;constrained++) {
        prey_budget.constrained=constrained;
        for(unsigned i=0;i<2;i++) {
            memcpy(image+0x98,&names[i],8); c.rcx=8;
            assert(prey_texture_skip_mips(&c)==0); assert(c.rcx==8);
        }
    }
    const char* other="textures/lights_extra/material.dds";
    memcpy(image+0x98,&other,8);c.rcx=8;
    assert(prey_texture_skip_mips(&c)==4);assert(c.rcx==6);
    prey_budget.constrained=0;c.rcx=8;
    assert(prey_texture_skip_mips(&c)==2);assert(c.rcx==8);
    other=0;memcpy(image+0x98,&other,8);
    prey_texture_cache_limits(0,0);game_skip=1;
    assert(prey_texture_skip_mips(&c)==1);
    return 0;
}
""".replace("/* PRODUCTION */", body)
    source=tmp_path / "texture_limit.c"
    binary=tmp_path / "texture_limit.exe"
    source.write_text(program)
    subprocess.run([shutil.which("zig") or "zig", "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
