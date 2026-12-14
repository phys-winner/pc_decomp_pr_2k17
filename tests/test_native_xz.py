"""Edition libraries as chunked xz in assets/native (tools/native_xz.py, GameLibrary.java, unpack.c)."""
import hashlib
import os
import random
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import native_xz  # noqa: E402


def have_xz():
    try:
        native_xz.xz_tool()
        return True
    except SystemExit:
        return False


def synthetic_library(path, size):
    rng = random.Random(1234)
    words = [rng.getrandbits(32).to_bytes(4, "little") for _ in range(512)]
    data = bytearray(b"\x7fELF")
    while len(data) < size:
        data += rng.choice(words)
    path.write_bytes(bytes(data[:size]))
    return bytes(data[:size])


@pytest.mark.skipif(not have_xz(), reason="XZ Utils 5.4+ not found")
def test_compress_library_chunks_and_index(tmp_path):
    chunk = 64 << 10
    lib = tmp_path / "libprey_game_base.so"
    data = synthetic_library(lib, 3 * chunk + 12345)
    xz, digest, sizes = native_xz.compress_library(lib, tmp_path / "cache", chunk=chunk, jobs=2)
    assert digest == hashlib.sha256(data).hexdigest()
    assert len(sizes) == 4 and all(s > 0 for s in sizes)
    blob = xz.read_bytes()
    assert sum(sizes) == len(blob)
    # Every chunk is an independent xz stream (magic, CRC32 check flag, footer magic) of its own size.
    tool = native_xz.xz_tool()
    at, out = 0, b""
    for k, size in enumerate(sizes):
        stream = blob[at:at + size]
        assert stream[:6] == b"\xfd7zXZ\x00" and stream[6:8] == b"\x00\x01"   # check type CRC32
        assert stream[-2:] == b"YZ"
        piece = subprocess.run([tool, "-dc"], input=stream, capture_output=True, check=True).stdout
        assert len(piece) == (chunk if k < 3 else 12345)
        out += piece
        at += size
    assert out == data
    # index.txt: <name> <bytes> <sha256> <chunk> <sizes>, the line GameLibrary.java splits on spaces.
    line = native_xz.index_line(lib.name, len(data), digest, chunk, sizes)
    assert line.endswith("\n") and line.count("\n") == 1
    fields = line.strip().split(" ")
    assert len(fields) == 5 and fields[0] == lib.name and int(fields[1]) == len(data)
    assert len(fields[2]) == 64 and int(fields[3]) == chunk
    assert [int(s) for s in fields[4].split(",")] == sizes
    assert native_xz.parse_index(line + line.replace("base", "whiplash")) == {
        "libprey_game_base.so": (len(data), digest, chunk, sizes),
        "libprey_game_whiplash.so": (len(data), digest, chunk, sizes)}
    # The cache is reused for the same content and profile.
    again = native_xz.compress_library(lib, tmp_path / "cache", chunk=chunk)
    assert again == (xz, digest, sizes) and xz.stat().st_size == len(blob)


def test_index_limits_match_unpacker():
    source = (ROOT / "android/unpack/unpack.c").read_text(encoding="utf-8")
    assert "#define MAX_CHUNKS 256" in source
    assert "Java_com_prey_staticrecomp_GameLibrary_nativeUnpack" in source
    assert "Java_com_prey_staticrecomp_GameLibrary_nativeUnpacked" in source
    # 32 MiB chunks (parallel first-start unpack): both editions stay far below MAX_CHUNKS and fit the int chunk field.
    assert native_xz.CHUNK == 32 << 20 and native_xz.CHUNK < 2 ** 31
    java = (ROOT / "android/app/GameLibrary.java").read_text(encoding="utf-8")
    assert 'System.loadLibrary("preyxz")' in java and '"native/index.txt"' in java
    assert ".part" in java and "renameTo" in java
    edition = (ROOT / "android/host/prey_edition.c").read_text(encoding="utf-8")
    assert "prey_android_game_library" in edition and '"libprey_game_base.so"' in edition


def ndk_clang():
    sdk = Path(os.environ.get("ANDROID_SDK", Path(os.environ.get("LOCALAPPDATA", "")) / "Android" / "Sdk"))
    clang = sdk / "ndk" / "27.2.12479018" / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    return clang if clang.is_file() else None


@pytest.mark.skipif(ndk_clang() is None, reason="NDK 27.2.12479018 not found")
def test_unpacker_builds_for_arm64(tmp_path):
    lib = native_xz.build_unpacker(ndk_clang(), tmp_path / "libpreyxz.so")
    cmd = native_xz.build_unpacker(ndk_clang(), tmp_path / "xzunpack", main=True)
    for path in (lib, cmd):
        head = path.read_bytes()[:20]
        assert head[:4] == b"\x7fELF" and int.from_bytes(head[18:20], "little") == 183   # EM_AARCH64
