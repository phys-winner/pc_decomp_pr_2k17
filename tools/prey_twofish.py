"""Twofish-128 block encryption (Schneier et al. 1998) with precomputed key-dependent tables,
and libtomcrypt-style CTR (CTR_COUNTER_LITTLE_ENDIAN, first pad = E(IV))."""

_T = {
    0: ([8, 1, 7, 13, 6, 15, 3, 2, 0, 11, 5, 9, 14, 12, 10, 4],
        [14, 12, 11, 8, 1, 2, 3, 5, 15, 4, 10, 6, 7, 0, 9, 13],
        [11, 10, 5, 14, 6, 13, 9, 0, 12, 8, 15, 3, 2, 4, 7, 1],
        [13, 7, 15, 4, 1, 2, 6, 14, 9, 11, 3, 0, 8, 5, 12, 10]),
    1: ([2, 8, 11, 13, 15, 7, 6, 14, 3, 1, 9, 4, 0, 10, 12, 5],
        [1, 14, 2, 11, 4, 12, 3, 7, 6, 13, 10, 5, 15, 9, 0, 8],
        [4, 12, 7, 5, 1, 6, 9, 10, 0, 14, 13, 8, 2, 11, 3, 15],
        [11, 9, 5, 1, 12, 3, 13, 14, 6, 4, 7, 15, 2, 0, 8, 10]),
}


def _ror4(x, n):
    return ((x >> n) | (x << (4 - n))) & 0xF


def _q(t, x):
    t0, t1, t2, t3 = t
    a0, b0 = x >> 4, x & 15
    a1 = a0 ^ b0
    b1 = a0 ^ _ror4(b0, 1) ^ ((8 * a0) & 15)
    a2, b2 = t0[a1], t1[b1]
    a3 = a2 ^ b2
    b3 = a2 ^ _ror4(b2, 1) ^ ((8 * a2) & 15)
    a4, b4 = t2[a3], t3[b3]
    return (b4 << 4) | a4


Q0 = [_q(_T[0], x) for x in range(256)]
Q1 = [_q(_T[1], x) for x in range(256)]


def _gfmul(a, b, poly):
    r = 0
    while b:
        if b & 1:
            r ^= a
        a <<= 1
        if a & 0x100:
            a ^= poly
        b >>= 1
    return r


MDS = [[0x01, 0xEF, 0x5B, 0x5B], [0x5B, 0xEF, 0xEF, 0x01], [0xEF, 0x5B, 0x01, 0xEF], [0xEF, 0x01, 0xEF, 0x5B]]
RS = [[0x01, 0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E], [0xA4, 0x56, 0x82, 0xF3, 0x1E, 0xC6, 0x68, 0xE5],
      [0x02, 0xA1, 0xFC, 0xC1, 0x47, 0xAE, 0x3D, 0x19], [0xA4, 0x55, 0x87, 0x5A, 0x58, 0xDB, 0x9E, 0x03]]
M32 = 0xFFFFFFFF


def _mds_col(col, y):
    """Contribution of input byte y in column col to the 32-bit MDS output (little-endian bytes)."""
    return sum(_gfmul(MDS[row][col], y, 0x169) << (8 * row) for row in range(4))


_MDS_T = [[_mds_col(c, y) for y in range(256)] for c in range(4)]


def _rol(x, n):
    return ((x << n) | (x >> (32 - n))) & M32


def _ror(x, n):
    return ((x >> n) | (x << (32 - n))) & M32


def _h_bytes(y, L):
    """h for k=2 on the bytes y0..y3 with L = (L0, L1) as byte lists; returns the MDS input bytes."""
    l0, l1 = L
    y0, y1, y2, y3 = y
    return (Q1[Q0[Q0[y0] ^ l1[0]] ^ l0[0]],
            Q0[Q0[Q1[y1] ^ l1[1]] ^ l0[1]],
            Q1[Q1[Q0[y2] ^ l1[2]] ^ l0[2]],
            Q0[Q1[Q1[y3] ^ l1[3]] ^ l0[3]])


def _h(x, L):
    b = _h_bytes([(x >> (8 * i)) & 0xFF for i in range(4)], L)
    return _MDS_T[0][b[0]] ^ _MDS_T[1][b[1]] ^ _MDS_T[2][b[2]] ^ _MDS_T[3][b[3]]


class Twofish128:
    def __init__(self, key: bytes):
        assert len(key) == 16
        m = list(key)
        words = [int.from_bytes(key[4 * i:4 * i + 4], 'little') for i in range(4)]
        me = [words[0], words[2]]
        mo = [words[1], words[3]]
        tob = lambda w: [(w >> (8 * i)) & 0xFF for i in range(4)]
        Le, Lo = [tob(me[0]), tob(me[1])], [tob(mo[0]), tob(mo[1])]
        s = []
        for i in range(2):
            v = m[8 * i:8 * i + 8]
            s.append([0, 0, 0, 0])
            for r in range(4):
                acc = 0
                for c in range(8):
                    acc ^= _gfmul(RS[r][c], v[c], 0x14D)
                s[i][r] = acc
        S = [s[1], s[0]]  # (S_{k-1}, ..., S_0)
        rho = 0x01010101
        K = []
        for i in range(20):
            A = _h((2 * i * rho) & M32, Le)
            B = _rol(_h(((2 * i + 1) * rho) & M32, Lo), 8)
            K.append((A + B) & M32)
            K.append(_rol((A + 2 * B) & M32, 9))
        self.K = K
        # key-dependent S-boxes merged with the MDS columns: g(x) = G0[b0]^G1[b1]^G2[b2]^G3[b3]
        l0, l1 = S
        self.G = [
            [_MDS_T[0][Q1[Q0[Q0[y] ^ l1[0]] ^ l0[0]]] for y in range(256)],
            [_MDS_T[1][Q0[Q0[Q1[y] ^ l1[1]] ^ l0[1]]] for y in range(256)],
            [_MDS_T[2][Q1[Q1[Q0[y] ^ l1[2]] ^ l0[2]]] for y in range(256)],
            [_MDS_T[3][Q0[Q1[Q1[y] ^ l1[3]] ^ l0[3]]] for y in range(256)],
        ]

    def encrypt_block(self, block: bytes) -> bytes:
        K = self.K
        G0, G1, G2, G3 = self.G
        r0 = int.from_bytes(block[0:4], 'little') ^ K[0]
        r1 = int.from_bytes(block[4:8], 'little') ^ K[1]
        r2 = int.from_bytes(block[8:12], 'little') ^ K[2]
        r3 = int.from_bytes(block[12:16], 'little') ^ K[3]
        for r in range(16):
            t0 = G0[r0 & 0xFF] ^ G1[(r0 >> 8) & 0xFF] ^ G2[(r0 >> 16) & 0xFF] ^ G3[r0 >> 24]
            x = ((r1 << 8) | (r1 >> 24)) & M32
            t1 = G0[x & 0xFF] ^ G1[(x >> 8) & 0xFF] ^ G2[(x >> 16) & 0xFF] ^ G3[x >> 24]
            f0 = (t0 + t1 + K[2 * r + 8]) & M32
            f1 = (t0 + 2 * t1 + K[2 * r + 9]) & M32
            r2 ^= f0
            r2 = ((r2 >> 1) | (r2 << 31)) & M32
            r3 = (((r3 << 1) | (r3 >> 31)) & M32) ^ f1
            r0, r1, r2, r3 = r2, r3, r0, r1
        c = (r2 ^ K[4], r3 ^ K[5], r0 ^ K[6], r1 ^ K[7])
        return b''.join(v.to_bytes(4, 'little') for v in c)


def ctr_xor(cipher: Twofish128, iv: bytes, data: bytes) -> bytes:
    """libtomcrypt CTR, CTR_COUNTER_LITTLE_ENDIAN over the full 16-byte counter."""
    out = bytearray(len(data))
    ctr = int.from_bytes(iv, 'little')
    pos = 0
    n = len(data)
    while pos < n:
        pad = cipher.encrypt_block(ctr.to_bytes(16, 'little'))
        chunk = data[pos:pos + 16]
        for i, b in enumerate(chunk):
            out[pos + i] = b ^ pad[i]
        pos += 16
        ctr = (ctr + 1) & ((1 << 128) - 1)
    return bytes(out)


def _self_test():
    key = bytes(16)
    pt = bytes(16)
    ct = Twofish128(key).encrypt_block(pt)
    assert ct.hex().upper() == '9F589F5CF6122C32B6BFEC2F2AE8C35A', ct.hex()
    ct2 = Twofish128(key).encrypt_block(ct)
    assert ct2.hex().upper() == 'D491DB16E7B1C39E86CB086B789F5419', ct2.hex()
    ct3 = Twofish128(ct).encrypt_block(ct2)
    assert ct3.hex().upper() == '019F9809DE1711858FAAC3A3BA20FBC3', ct3.hex()


_self_test()

if __name__ == '__main__':
    print('twofish self-test passed')
