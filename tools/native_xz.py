"""The edition libraries as chunked xz in assets/native (ported from The Void's build_game_apk.py).

libprey_game_base.so and libprey_game_whiplash.so are most of the APK. Deflate sees
only 32 KiB back; the lifted code repeats far beyond that. Each library is cut into
CHUNK-sized pieces, each packed as an xz stream of its own (ARM64 branch filter,
word-aligned LZMA2 literals, CRC32 check), concatenated in assets/native/<lib>.xz
(stored, so the unpacker maps it). assets/native/index.txt has one line per library:

    <name> <unpacked bytes> <sha256 of the unpacked library> <chunk bytes> <packed size 1>,<packed size 2>,...

android/unpack/unpack.c (libpreyxz.so) unpacks the chunks in parallel on the first
start of an edition (android/app/GameLibrary.java).
"""
import hashlib
import os
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
XZ_EMBEDDED = ROOT / "third_party" / "xz-embedded"   # 0BSD, COPYING
CHUNK = 32 << 20    # GameLibrary.java / unpack.c take it from index.txt
XZ_SOURCES = ("xz_crc32.c", "xz_crc64.c", "xz_dec_stream.c", "xz_dec_lzma2.c", "xz_dec_bcj.c")


def xz_tool():
    """XZ Utils 5.4+ (the ARM64 branch filter; Python's lzma module lacks it):
    $XZ, the PATH, else Git for Windows' copy."""
    for candidate in (os.environ.get("XZ"), shutil.which("xz"), r"C:\Program Files\Git\mingw64\bin\xz.exe"):
        if candidate and Path(candidate).is_file():
            version = subprocess.run([candidate, "--robot", "--version"], capture_output=True, text=True).stdout
            line = next((l for l in version.splitlines() if l.startswith("XZ_VERSION=")), None)
            if line and int(line.split("=")[1]) >= 50040002:
                return candidate
    raise SystemExit("xz 5.4 or newer is needed (XZ Utils; Git for Windows has one in mingw64/bin)")


def file_sha256(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def xz_args(tool, chunk):
    return [tool, "--stdout", "--arm64", f"--lzma2=preset=9e,dict={chunk},lc=0,lp=2,pb=2",
            "--check=crc32", "--threads=1"]


def compress_library(library, cache_dir, chunk=CHUNK, jobs=None):
    """Packs `library` as independent xz streams of `chunk` input bytes each. The cache
    file names the library content and the compression profile.
    Returns (xz path, sha256 of the library, [packed stream sizes])."""
    library, cache_dir = Path(library), Path(cache_dir)
    digest = file_sha256(library)
    out = cache_dir / f"{library.name}.{digest[:16]}.c{chunk}-lp2.xz"
    table = out.with_suffix(".sizes")
    if not (out.is_file() and table.is_file()):
        cache_dir.mkdir(parents=True, exist_ok=True)
        for old in cache_dir.glob(f"{library.name}.*"):
            old.unlink()
        data = library.read_bytes()
        if not data:
            raise SystemExit(f"empty library: {library}")
        tool = xz_tool()

        def pack(at):
            return subprocess.run(xz_args(tool, chunk), input=data[at:at + chunk],
                                  capture_output=True, check=True).stdout

        workers = jobs or max(1, min(4, (os.cpu_count() or 4) - 2))
        with ThreadPoolExecutor(max_workers=workers) as pool:
            streams = list(pool.map(pack, range(0, len(data), chunk)))
        part = out.with_suffix(".part")
        part.write_bytes(b"".join(streams))
        table.write_text(",".join(str(len(s)) for s in streams), encoding="ascii", newline="")
        part.replace(out)
    sizes = [int(s) for s in table.read_text(encoding="ascii").split(",")]
    if sum(sizes) != out.stat().st_size:
        raise SystemExit(f"stale xz cache: {out}")
    return out, digest, sizes


def index_line(name, total, digest, chunk, sizes):
    return f"{name} {total} {digest} {chunk} {','.join(map(str, sizes))}\n"


def parse_index(text):
    """{name: (total, sha256, chunk, [sizes])}; the format GameLibrary.java reads."""
    entries = {}
    for line in text.split("\n"):
        if not line.strip():
            continue
        name, total, digest, chunk, sizes = line.split(" ")
        entries[name] = (int(total), digest, int(chunk), [int(s) for s in sizes.split(",")])
    return entries


def build_unpacker(clang, out, main=False):
    """libpreyxz.so (JNI, GameLibrary.java) or, with main=True, the adb-shell command
    `xzunpack IN.xz OUT TOTAL CHUNK SIZE1,SIZE2,...` for on-device checks."""
    xz = XZ_EMBEDDED / "linux" / "lib" / "xz"
    if not (XZ_EMBEDDED / "linux/include/linux/xz.h").is_file():
        raise SystemExit("third_party/xz-embedded is missing")
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    cmd = [str(clang), "--target=aarch64-linux-android30", "-O2", "-std=gnu11", "-fPIC",
           "-Wall", "-Wextra", "-DXZ_DEC_ARM64", "-DXZ_USE_CRC64", "-DXZ_DEC_SINGLE",
           "-I" + str(XZ_EMBEDDED / "linux/include/linux"), "-I" + str(XZ_EMBEDDED / "userspace"),
           str(ROOT / "android" / "unpack" / "unpack.c"), *(str(xz / name) for name in XZ_SOURCES),
           "-Wl,-z,max-page-size=16384", "-Wl,--build-id=sha1", "-Wl,-s", "-pthread"]
    if main:
        cmd += ["-DUNPACK_MAIN", "-fPIE", "-pie"]
    else:
        cmd += ["-shared", "-landroid", "-llog"]
    result = subprocess.run(cmd + ["-o", str(out)], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"unpacker build failed\n{(result.stdout + result.stderr)[-4000:]}")
    return out
