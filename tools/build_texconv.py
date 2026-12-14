"""Texture cache converter of the Prey port (android/texcache):

    python -X utf8 -B tools/build_texconv.py android   # build/android/texconv/libprey_texconv.so (launcher, JNI)
                                                       # + build/android/texconv/prey_texconv (adb command line)
    python -X utf8 -B tools/build_texconv.py host      # build/texcache/host/prey_texconv.exe (PC checks, MSVC)

Inputs are pinned submodules: astcenc (baff485b, Apache-2.0; digest checked below),
bcdec, and zlib 1.3.1 (PC host build only). Android links the platform zlib.
"""
import argparse
import concurrent.futures
import hashlib
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_android as ba  # noqa: E402  (NDK location, Frostpunk root)

SRC = ROOT / "android" / "texcache"
ASTC = ROOT / "third_party" / "astcenc" / "Source"
ASTC_DIGEST = "d807231792bed3a7605594e6a04094d478cc9fba88885b96709b253098107bef"
BCDEC = ROOT / "third_party" / "bcdec"
HOST_ZLIB = ROOT / "third_party" / "zlib"
ANDROID_OUT = ROOT / "build" / "android" / "texconv"
HOST_OUT = ROOT / "build" / "texcache" / "host"
VCVARS = Path(r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat")
VCVARS = next((p for p in (Path(os.environ.get('PREY_VCVARS64', str(VCVARS))),
    Path(r'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat')) if p.is_file()), VCVARS)


def astc_sources():
    h = hashlib.sha256()
    for p in sorted(ASTC.iterdir()):
        if p.suffix == ".h" or (p.suffix == ".cpp" and p.name.startswith("astcenc_")):
            h.update(p.name.encode() + hashlib.sha256(p.read_bytes().replace(b"\r\n", b"\n")).digest())
    if h.hexdigest() != ASTC_DIGEST:
        raise SystemExit("astcenc sources changed: %s (expected %s)" % (h.hexdigest(), ASTC_DIGEST))
    return sorted(p for p in ASTC.glob("astcenc_*.cpp"))


def android(jobs):
    clangxx = ba.clang_bin() / "clang++.exe"
    obj = ANDROID_OUT / "obj"
    obj.mkdir(parents=True, exist_ok=True)
    common = ["--target=aarch64-linux-android30", "-std=c++17", "-O2", "-fPIC", "-fvisibility=hidden", "-g0",
              "-ffunction-sections", "-fdata-sections", "-DNDEBUG"]
    astc_flags = ["-DASTCENC_NEON=1", "-DASTCENC_SVE=0", "-DASTCENC_SSE=0", "-DASTCENC_AVX=0", "-DASTCENC_POPCNT=0",
                  "-DASTCENC_F16C=0", "-w"]
    own = ["-Wall", "-Wextra", "-I" + str(SRC), "-I" + str(ASTC), "-I" + str(BCDEC)]
    units = [(p, astc_flags + ["-I" + str(ASTC)]) for p in astc_sources()]
    launcher_native = ba.launcher_root() / "native"
    own += ["-I" + str(launcher_native)]
    units += [(launcher_native / "zipmount.c", ["-x", "c", "-std=c11", "-D_GNU_SOURCE"]), (SRC / "prey_pak.cpp", own)]
    headers = hashlib.sha256(b"".join(p.read_bytes() for p in sorted(SRC.glob("*.h")))).hexdigest()[:12]

    def one(item, extra=()):
        src, flags = item
        flags = common + list(flags) + list(extra)
        key = hashlib.sha256(src.read_bytes() + " ".join(flags).encode() + headers.encode()).hexdigest()[:16]
        out = obj / ("%s-%s.o" % (src.stem, key))
        if not out.exists():
            done = subprocess.run([str(clangxx), *flags, "-c", str(src), "-o", str(out) + ".tmp"], capture_output=True, text=True)
            if done.returncode:
                raise SystemExit("compile failed: %s\n%s" % (src, done.stderr[-6000:]))
            os.replace(str(out) + ".tmp", out)
        return out

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        objects = list(pool.map(one, units))
    jni = one((SRC / "texconv.cpp", own))
    cli = one((SRC / "texconv.cpp", own + ["-DPREY_TEXCONV_CLI=1"]))
    link = ["-Wl,--gc-sections", "-Wl,--no-undefined", "-Wl,-z,max-page-size=16384", "-Wl,--build-id=sha1", "-static-libstdc++", "-lz", "-llog"]
    lib = ANDROID_OUT / "libprey_texconv.so"
    exe = ANDROID_OUT / "prey_texconv"
    for target, extra, main in ((lib, ["-shared", "-Wl,-soname,libprey_texconv.so"], jni), (exe, ["-pie"], cli)):
        done = subprocess.run([str(clangxx), "--target=aarch64-linux-android30", *extra, *map(str, objects), str(main), *link, "-o", str(target)],
                              capture_output=True, text=True)
        if done.returncode:
            raise SystemExit("link failed: %s\n%s" % (target, done.stderr[-6000:]))
        print("TEXCONV %s bytes=%d sha256=%s" % (target, target.stat().st_size, hashlib.sha256(target.read_bytes()).hexdigest()), flush=True)
    return lib


def host(jobs):
    HOST_OUT.mkdir(parents=True, exist_ok=True)
    obj = HOST_OUT / "obj"
    obj.mkdir(exist_ok=True)
    astc_defs = ["/DASTCENC_SSE=41", "/DASTCENC_POPCNT=1", "/DASTCENC_AVX=0", "/DASTCENC_NEON=0", "/DASTCENC_SVE=0", "/DASTCENC_F16C=0"]
    units = [(p, ["/std:c++17", "/O2", "/EHsc", "/w", "/I" + str(ASTC)] + astc_defs) for p in astc_sources()]
    units += [(HOST_ZLIB / n, ["/O2", "/w", "/I" + str(HOST_ZLIB)]) for n in ("adler32.c", "crc32.c", "inffast.c", "inflate.c", "inftrees.c", "zutil.c")]
    own = ["/std:c++17", "/O2", "/EHsc", "/W3", "/DPREY_TEXCONV_CLI=1", "/D_CRT_SECURE_NO_WARNINGS", "/I" + str(SRC), "/I" + str(ASTC),
           "/I" + str(BCDEC), "/I" + str(HOST_ZLIB)]
    units += [(SRC / "prey_pak.cpp", own), (SRC / "texconv.cpp", own)]

    def one(item):
        src, flags = item
        out = obj / (src.stem + ".obj")
        script = obj / (src.stem + ".bat")
        script.write_text('@call "%s" >nul\r\ncl /nologo /c %s "%s" /Fo"%s"\r\n' % (VCVARS, " ".join(flags), src, out))
        done = subprocess.run(["cmd", "/c", str(script)], capture_output=True, text=True)
        if done.returncode:
            raise SystemExit("compile failed: %s\n%s" % (src, (done.stdout + done.stderr)[-6000:]))
        return out

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        objects = list(pool.map(one, units))
    exe = HOST_OUT / "prey_texconv.exe"
    script = obj / "link.bat"
    script.write_text('@call "%s" >nul\r\nlink /nologo /OUT:"%s" %s\r\n' % (VCVARS, exe, " ".join('"%s"' % o for o in objects)))
    done = subprocess.run(["cmd", "/c", str(script)], capture_output=True, text=True)
    if done.returncode:
        raise SystemExit("link failed\n%s" % (done.stdout + done.stderr)[-6000:])
    print("TEXCONV_HOST %s" % exe, flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("target", choices=("android", "host"))
    ap.add_argument("--jobs", type=int, default=3)
    args = ap.parse_args()
    (android if args.target == "android" else host)(args.jobs)


if __name__ == "__main__":
    main()
