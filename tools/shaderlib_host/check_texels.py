"""Validate RDVK's specialized tiled shader and format accessors on the PC."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import build_rdvk as rdvk
from shaderlib_host.texel_helpers import formats

# Use the same specialization entry point that Context calls on the device.
DRIVER = r"""
#include "texel_specialize.h"
#include <cstdlib>
#include <fstream>
int main(int argc, char** argv) {
    if (argc < 8 || (argc - 3) % 5) return 1;
    std::ifstream f(argv[1], std::ios::binary | std::ios::ate);
    if (!f) return 1;
    std::vector<uint32_t> base(size_t(f.tellg()) / 4), variant;
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(base.data()), base.size() * 4)) return 1;
    std::vector<rdvk::texel::Slot> slots;
    for (int i = 3; i < argc; i += 5) {
        auto arg = [&](int j) { return uint32_t(std::strtoul(argv[i + j], nullptr, 10)); };
        slots.push_back({arg(0), arg(1), arg(2), arg(3), arg(4)});
    }
    if (!rdvk::texel::specialize(base, slots, variant)) return 1;
    return !std::ofstream(argv[2], std::ios::binary).write(
        reinterpret_cast<const char*>(variant.data()), variant.size() * 4);
}
"""


def main():
    rdvk.texel_helpers()
    shader_tools = rdvk.ndk() / "shader-tools/windows-x86_64"
    with tempfile.TemporaryDirectory(prefix="rdvk-texel-check-") as tmp:
        folder = Path(tmp)
        driver = folder / "specialize.cpp"
        driver.write_text(DRIVER, encoding="ascii")
        exe = folder / "specialize.exe"
        subprocess.run(["zig", "c++", "-std=c++17", "-O2", "-I" + str(rdvk.LIB_SRC),
                        "-I" + str(rdvk.GEN), "-I" + str(rdvk.DXVK / "include/spirv/include"),
                        driver, rdvk.LIB_SRC / "texel_specialize.cpp", "-o", exe], check=True)
        base, variant = folder / "base.spv", folder / "variant.spv"

        def check(*args):
            subprocess.run([exe, base, variant, *map(str, args)], check=True)
            subprocess.run([shader_tools / "spirv-val.exe", "--target-env", "vulkan1.3", variant], check=True)

        raw = (rdvk.ROOT / "build/shader-offline/payload-4/2288b5fdd3cc0304.rspv").read_bytes()
        icb = 32 + 12 * struct.unpack_from("<I", raw, 28)[0]
        base.write_bytes(raw[icb + 8 + struct.unpack_from("<I", raw, icb)[0]:])
        for page in (0, 65536):
            check(854, 42, 0, 327240, page)

        for kind, prefix in (("u", "u"), ("i", "i"), ("f", "")):
            source = folder / "sample.comp"
            source.write_text(f"""#version 450
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_KHR_memory_scope_semantics : require
#pragma use_vulkan_memory_model
layout(binding=0) uniform {prefix}textureBuffer src;
layout(binding=1) coherent writeonly uniform {prefix}imageBuffer dst;
layout(binding=2,r32ui) uniform uimageBuffer atom;
void main() {{
    int i = int(gl_GlobalInvocationID.x) + textureSize(src) - imageSize(dst);
    imageStore(dst, i, texelFetch(src, i));
    imageAtomicAdd(atom, i, 1u);
}}
""", encoding="ascii")
            subprocess.run([shader_tools / "glslc.exe", "--target-env=vulkan1.3", source, "-o", base], check=True)
            for fmt, (_, encoding, _) in formats().items():
                if (encoding if encoding in ("i", "u") else "f") == kind:
                    check(0, fmt, 4, 327240, 0, 1, fmt, 4, 327240, 0, 2, 42, 4, 327240, 65536)
    print(f"validated tiled mask, {len(formats())} read/write formats and paged atomics")


if __name__ == "__main__":
    main()
