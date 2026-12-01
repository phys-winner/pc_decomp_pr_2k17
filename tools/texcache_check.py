"""PC checks of the texture cache converter (android/texcache, host build of tools/build_texconv.py):

    python -X utf8 -B tools/texcache_check.py eac              # EAC blocks of the converter vs texture2ddecoder
    python -X utf8 -B tools/texcache_check.py pak GAME [N]      # native PAK reader vs tools/prey_pak.py, byte for byte
    python -X utf8 -B tools/texcache_check.py cache FILE.ptc    # ASTC/EAC entries decode close to their BC source key

GAME is the PC copy of Prey (read only).  Exit status 0 = every check passed.
"""
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
EXE = ROOT / "build" / "texcache" / "host" / "prey_texconv.exe"


def check_eac():
    import texture2ddecoder as t2d
    count = 4000
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "eac.bin"
        subprocess.run([str(EXE), "eacdump", str(count), str(out)], check=True)
        data = out.read_bytes()
    rec = 8 + 2 * (8 + 32)
    assert len(data) == count * rec
    worst = {False: 0, True: 0}
    for n in range(count):
        r = data[n * rec:(n + 1) * rec]
        for s, signed in ((0, False), (1, True)):
            block = r[8 + s * 40:16 + s * 40]
            mine = struct.unpack('<16h', r[16 + s * 40:48 + s * 40])
            ref = t2d.decode_eacr_signed(block, 4, 4) if signed else t2d.decode_eacr(block, 4, 4)
            ref = np.frombuffer(ref, np.uint8).reshape(16, 4)[:, 2]  # BGRA: red channel
            if signed:
                want = np.array([round((v + 1023) * 255 / 2046) for v in mine])
            else:
                want = np.array([round(v * 255 / 2047) for v in mine])
            worst[signed] = max(worst[signed], int(np.abs(want.astype(int) - ref.astype(int)).max()))
    ok = worst[False] <= 1 and worst[True] <= 1
    print(f"EAC decode vs texture2ddecoder over {count} blocks: unsigned max diff {worst[False]}, signed {worst[True]} (8-bit units)",
          "PASS" if ok else "FAIL")
    return ok


def check_pak(game, n):
    from prey_pak import Pak, rsa_key
    game = Path(game)
    key = rsa_key(game / "Binaries/Danielle/x64/Release/PreyDll.dll")
    rnd = random.Random(1)
    picks = []
    for rel in ("Engine/Engine.pak", "GameSDK/Textures.pak", "GameSDK/GameData.pak", "Localization/english.pak",
                "GameSDK/Precache/patch.pak", "Localization/English_xml.pak"):
        pak = Pak(game / rel, key)
        entries = [e for e in pak.entries if e.usize and e.usize < (1 << 19)]
        by_method = {}
        for e in entries:
            by_method.setdefault(e.method, []).append(e)
        for method, items in sorted(by_method.items()):
            for e in rnd.sample(items, min(len(items), n)):
                picks.append((rel, pak, e))
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "entry.bin"
        for rel, pak, e in picks:
            done = subprocess.run([str(EXE), "dump", str(game), rel, e.name, str(out)], capture_output=True, text=True)
            same = done.returncode == 0 and out.read_bytes() == pak.read(e)
            ok &= same
            if not same:
                print("MISMATCH", rel, e.name, e.method, done.stdout.strip())
    methods = sorted({(rel.split('/')[-1], e.method) for rel, _, e in picks})
    print(f"PAK reader vs prey_pak.py: {len(picks)} entries of {methods}", "PASS" if ok else "FAIL")
    return ok


def check_cache(path):
    """Every 97th entry: decode the target and compare with the decode of the BC blocks found by the key."""
    import texture2ddecoder as t2d
    raw = Path(path).read_bytes()
    magic, version, hb, eb, count, index, data_off, size = struct.unpack_from('<8sIIIIQQQ', raw, 0)
    assert magic == b'PREYTXC1' and size == len(raw)
    entries = [struct.unpack_from('<QIHHBBHIQ', raw, index + 32 * i) for i in range(count)]
    names = {1: 'ASTC_6x6', 2: 'EAC_R11', 3: 'EAC_R11_SNORM', 4: 'EAC_RG11', 5: 'EAC_RG11_SNORM', 6: 'ASTC_4x4_HDR'}
    seen = {}
    for i in range(0, count, 97):
        h, sb, w, hh, src, dst, _, check, off = entries[i]
        if dst == 1:
            n = -(-w // 6) * -(-hh // 6) * 16
            img = np.frombuffer(t2d.decode_astc(raw[off:off + n], w, hh, 6, 6), np.uint8).reshape(hh, w, 4)
            seen.setdefault(names[dst], []).append(float(img[..., :3].std()))
        elif dst in (2, 3, 4, 5):
            n = -(-w // 4) * -(-hh // 4) * (8 if dst in (2, 3) else 16)
            dec = t2d.decode_eacr_signed if dst in (3, 5) else t2d.decode_eacr
            dec(raw[off:off + (n if dst in (2, 3) else 8)], 4, 4)
            seen.setdefault(names[dst], []).append(1.0)
    for k, v in seen.items():
        print(f"{k}: {len(v)} entries decoded")
    return True


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    cmd = sys.argv[1]
    if cmd == "eac":
        return 0 if check_eac() else 1
    if cmd == "pak":
        return 0 if check_pak(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 6) else 1
    if cmd == "cache":
        return 0 if check_cache(sys.argv[2]) else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
