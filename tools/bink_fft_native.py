"""Run Bink 2's audio inverse transform natively (Windows x64, ctypes) for comparison with the lifted
copy on the device (debug.prey.binktest=1 writes files/binkfft-<table>-<n>.bin).

usage: python tools/bink_fft_native.py <bink2w64.dll> [device-dump-dir]
"""
import ctypes
import math
import os
import struct
import sys

FUNC, TABLE_VAR = 0x364E0, 0x57F48
TABLES = (0x42770, 0x42720)  # SSE3, SSE2
SIZES = (64, 256, 1024)


def aligned(n_floats):
    raw = ctypes.create_string_buffer(n_floats * 4 + 64)
    addr = (ctypes.addressof(raw) + 63) & ~63
    return raw, addr


def main():
    dll = ctypes.WinDLL(os.path.abspath(sys.argv[1]))
    base = dll._handle
    func = ctypes.CFUNCTYPE(ctypes.c_uint64, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint64)(base + FUNC)
    var = ctypes.c_uint64.from_address(base + TABLE_VAR)
    dump = sys.argv[2] if len(sys.argv) > 2 else None
    for table in TABLES:
        for n in SIZES:
            var.value = base + table
            keep_out, out = aligned(2048)
            keep_in, inp = aligned(2048)
            src = (ctypes.c_float * n).from_address(inp)
            # The device computes sinf(i * 0.37f) + (float)(i % 7) * 0.1f in float.
            for i in range(n):
                src[i] = ctypes.c_float(ctypes.c_float(math.sin(ctypes.c_float(i * ctypes.c_float(0.37).value).value)).value
                                        + ctypes.c_float((i % 7) * ctypes.c_float(0.1).value).value).value
            func(out, inp, n)
            got = list((ctypes.c_float * n).from_address(out))
            line = f"table={table:x} n={n} out=" + " ".join(f"{x:.6g}" for x in got[:8])
            if dump:
                path = os.path.join(dump, f"binkfft-{table:x}-{n}.bin")
                if os.path.exists(path):
                    dev = struct.unpack(f"<{n}f", open(path, "rb").read(n * 4))
                    bad = [i for i in range(n) if abs(dev[i] - got[i]) > 1e-3 * (1 + abs(got[i]))]
                    line += f"  mismatches={len(bad)}"
                    if bad:
                        line += " first=" + ",".join(str(i) for i in bad[:16])
                        line += " mod8=" + str(sorted({i % 8 for i in bad}))
            print(line)
    var.value = 0


if __name__ == "__main__":
    main()
