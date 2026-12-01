"""Build the Windows x64 translator with Zig's clang and libc++."""
import argparse
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import build_rdvk as rdvk


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=rdvk.ROOT / "build/shader-offline/host")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    # Keep the host overlay independent from concurrent Android builds.
    rdvk.TREE = args.out.resolve() / "src"
    sources = rdvk.compiler_tree()
    includes = rdvk.DXVK / "include"
    cmd = ["zig", "c++", "-target", "x86_64-windows-gnu", "-std=c++17", "-O2", "-DNDEBUG",
           "-DVK_NO_PROTOTYPES", "-I" + str(rdvk.TREE),
           "-I" + str(includes / "vulkan/include"), "-I" + str(includes / "spirv/include"),
           str(HERE / "main.cpp"), *map(str, sources), "-o", str(args.out / "shaderlib.exe")]
    subprocess.run(cmd, check=True)


if __name__ == "__main__":
    main()
