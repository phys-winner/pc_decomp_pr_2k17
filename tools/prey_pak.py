"""Read-only reader for Prey's encrypted CryEngine PAKs (HEADERS_ENCRYPTED_STREAMCIPHER_KEYTABLE):
the RSA public key comes from the player's PreyDll.dll, the key table and CDR IV are RSA-OAEP
"signed" blocks (decrypted with the public key, CryEngine's custom_rsa_decrypt_key_ex), the CDR and
each file are Twofish-CTR (libtomcrypt little-endian counter), files are raw DEFLATE after it."""
import hashlib
import json
import struct
import zlib
from pathlib import Path

from prey_twofish import Twofish128, ctr_xor

RSA_DER = b'\x30\x81\x89\x02\x81\x81\x00'


class PakKey(tuple):
    """The legacy public key plus hash-pinned edition-specific alternatives."""
    def __new__(cls, primary, alternatives=()):
        value = super().__new__(cls, primary)
        value.alternatives = tuple(alternatives)
        return value


def rsa_key(dll: Path):
    data = dll.read_bytes()
    # Whiplash also contains this short prefix in executable instructions.
    # Require the complete DER INTEGER exponent rather than a prefix hit.
    candidates = []
    off = data.find(RSA_DER)
    while off >= 0:
        if data[off + 135:off + 140] == b'\x02\x03\x01\x00\x01':
            candidates.append(off)
        off = data.find(RSA_DER, off + 1)
    assert len(candidates) == 1, 'expected one complete RSA public key'
    off = candidates[0]
    n = int.from_bytes(data[off + 7:off + 7 + 128], 'big')
    e_field = data[off + 7 + 128:off + 7 + 128 + 5]
    assert e_field[:2] == b'\x02\x03'
    e = int.from_bytes(e_field[2:5], 'big')
    alternatives = []
    recipes = Path(__file__).resolve().parents[1] / 'config/prey_pak_key_recipes.json'
    digest = hashlib.sha256(data).hexdigest()
    for recipe in json.loads(recipes.read_text(encoding='utf-8')):
        if recipe['dll_sha256'] != digest:
            continue
        der = b''.join(data[off:off+length] for off,length in recipe['fragments'])
        assert len(der) == 140 and der[:7] == RSA_DER and der[135:] == bytes.fromhex('0203010001')
        alternatives.append((int.from_bytes(der[7:135], 'big'), 65537))
    return PakKey((n, e), alternatives)


def _mgf1(seed, length, h):
    out = b''
    c = 0
    while len(out) < length:
        out += h(seed + c.to_bytes(4, 'big')).digest()
        c += 1
    return out[:length]


def oaep_decode(em: bytes, h=hashlib.sha256, label=b''):
    hl = h().digest_size
    if em[0] != 0:
        return None
    masked_seed, masked_db = em[1:1 + hl], em[1 + hl:]
    seed = bytes(a ^ b for a, b in zip(masked_seed, _mgf1(masked_db, hl, h)))
    db = bytes(a ^ b for a, b in zip(masked_db, _mgf1(seed, len(masked_db), h)))
    if db[:hl] != h(label).digest():
        return None
    rest = db[hl:]
    i = rest.find(b'\x01')
    if i < 0 or any(rest[:i]):
        return None
    return rest[i + 1:]


def rsa_open(block: bytes, key):
    n, e = key
    m = pow(int.from_bytes(block, 'big'), e, n).to_bytes(128, 'big')
    for h in (hashlib.sha256, hashlib.sha1):
        r = oaep_decode(m, h)
        if r is not None:
            return r
    raise ValueError('RSA block did not decode with OAEP sha256/sha1')


class Entry:
    __slots__ = ('name', 'method', 'crc', 'csize', 'usize', 'local', 'pak', 'nlen', 'xlen')


class Pak:
    def __init__(self, path: Path, key):
        self.path = path
        self.f = path.open('rb')
        size = path.stat().st_size
        tail_len = min(size, 65536 + 22 + 4096)
        self.f.seek(size - tail_len)
        tail = self.f.read(tail_len)
        pos = tail.rfind(b'PK\x05\x06')
        _, _, _, _, total, cd_size, cd_off, clen = struct.unpack_from('<IHHHHIIH', tail, pos)
        comment = tail[pos + 22:pos + 22 + clen]
        self.plain = clen == 0
        if self.plain:          # a plain ZIP (two English localization paks)
            self.f.seek(cd_off)
            self._parse_cdr(self.f.read(cd_size), total)
            return
        hsize, enc, sign = struct.unpack_from('<IHH', comment, 0)
        assert (hsize, enc) == (8, 3), (hsize, enc)
        p = 8
        signed_size, = struct.unpack_from('<I', comment, p)
        p += signed_size
        enc_size, = struct.unpack_from('<I', comment, p)
        enc_hdr = comment[p + 4:p + enc_size]
        for index,candidate in enumerate((key, *getattr(key, 'alternatives', ()))):
            try:
                iv = rsa_open(enc_hdr[0:128], candidate)
                keys = [rsa_open(enc_hdr[128 + 128 * i:256 + 128 * i], candidate) for i in range(16)]
                if len(iv) != 16 or any(len(k) != 16 for k in keys):
                    continue
                self.cdr_iv, self.keys, self.rsa_key_index = iv, keys, index
                break
            except ValueError:
                continue
        else:
            self.f.close()
            raise ValueError('PAK RSA key candidates did not decode all 17 key blocks')
        assert len(self.cdr_iv) == 16 and all(len(k) == 16 for k in self.keys)
        self.ciphers = [Twofish128(k) for k in self.keys]
        self.f.seek(cd_off)
        cdr = ctr_xor(self.ciphers[0], self.cdr_iv, self.f.read(cd_size))
        self._parse_cdr(cdr, total)

    def _parse_cdr(self, cdr, total):
        path = self.path
        self.entries = []
        q = 0
        for _ in range(total):
            assert cdr[q:q + 4] == b'PK\x01\x02', (path.name, q, cdr[q:q + 8].hex())
            method, = struct.unpack_from('<H', cdr, q + 10)
            crc, csize, usize, nlen, xlen, mlen = struct.unpack_from('<IIIHHH', cdr, q + 16)
            local, = struct.unpack_from('<I', cdr, q + 42)
            e = Entry()
            e.name = cdr[q + 46:q + 46 + nlen].decode('latin1')
            e.method, e.crc, e.csize, e.usize, e.local, e.pak = method, crc, csize, usize, local, self
            e.nlen, e.xlen = nlen, xlen
            self.entries.append(e)
            q += 46 + nlen + xlen + mlen

    @staticmethod
    def iv(e):
        cs, us = e.csize, e.usize
        v = [(us ^ (cs << 12)) & 0xFFFFFFFF, int(not cs), (e.crc ^ (cs << 12)) & 0xFFFFFFFF, (int(not us) ^ cs) & 0xFFFFFFFF]
        return b''.join(x.to_bytes(4, 'little') for x in v)

    def data_offset(self, e):
        # The local headers of the encrypted archives are scrambled: the data follows a 30-byte
        # header and the name of the CDR entry (checked by CRC-32 on the decoded files).
        if self.plain:
            self.f.seek(e.local)
            head = self.f.read(30)
            nlen, xlen = struct.unpack_from('<HH', head, 26)
            return e.local + 30 + nlen + xlen, head
        return e.local + 30 + e.nlen, None

    def read(self, e, limit=None):
        """Decoded bytes of an entry (only a prefix of about `limit` output bytes when given)."""
        off, _ = self.data_offset(e)
        self.f.seek(off)
        want = e.csize if limit is None else min(e.csize, max(256, limit * 2))
        while True:
            self.f.seek(off)
            raw = self.f.read(want)
            if e.method in (13, 14, 12):
                raw = ctr_xor(self.ciphers[(~(e.crc >> 2)) & 0xF], self.iv(e), raw)
            if e.method in (8, 14, 12, 11):
                d = zlib.decompressobj(-15)
                out = d.decompress(raw, 0 if limit is None else limit)
                if limit is None or len(out) >= limit or want >= e.csize:
                    return out
                want = min(e.csize, want * 4)
                continue
            return raw if limit is None else raw[:limit]
