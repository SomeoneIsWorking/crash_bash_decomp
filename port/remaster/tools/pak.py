# Alchemy .pak reader (layout after kishimisu/Crash-NST-Modding-Tool, as the CTR recomp's archive_reader.py); run alone it extracts every file: pak.py ARCHIVE OUTDIR
import struct, lzma, zlib, sys, os
class Archive:
    def __init__(self, path):
        self.b = b = open(path, 'rb').read()
        u = lambda o: struct.unpack_from('<I', b, o)[0]
        assert u(0) == 0x1a414749, 'not a pak'
        self.version = u(4); count = u(12); self.sector = u(16); names = struct.unpack_from('<Q', b, 40)[0]
        nd = b[names:names + u(48)]
        self.files = []
        for i in range(count):
            off, ordn, size, comp = struct.unpack_from('<4I', b, 56 + count * 4 + i * 16)
            off |= (ordn & 0xff) << 32
            n = u(names + i * 4); e = nd.find(b'\0', n); n = e + 1; e = nd.find(b'\0', n)
            self.files.append(dict(path=nd[n:e].decode(), offset=off, size=size, comp=comp))
        p = 56 + count * 20; self.tables = []
        for fmt, n in zip(('I', 'H', 'B'), struct.unpack_from('<3I', b, 28)):
            self.tables.append(struct.unpack_from('<' + str(n) + fmt, b, p)); p += n * struct.calcsize(fmt)
    def extract(self, f):
        b = self.b; off, size, comp = f['offset'], f['size'], f['comp']
        if comp == 0xffffffff: return b[off:off + size]
        table, shift = (self.tables[2], 7) if size <= 127 * self.sector else ((self.tables[1], 15) if size <= 32767 * self.sector else (self.tables[0], 31))
        parts = []
        for i in range((size + 32767) // 32768):
            entry = table[(comp & 0xfffffff) + i]; p = off + (entry & ((1 << shift) - 1)) * self.sector; n = min(32768, size - i * 32768)
            if not entry >> shift: part = b[p:p + n]
            else:
                pre = 4 if self.version >= 13 else 2
                ln = int.from_bytes(b[p:p + pre], 'little'); kind = comp >> 28; p += pre
                if kind == 1: part = zlib.decompress(b[p:p + ln], -15)
                elif kind == 2:
                    pr = b[p:p + 5]; v = pr[0]; lc = v % 9; v //= 9; lp = v % 5; pb = v // 5
                    d = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[dict(id=lzma.FILTER_LZMA1, dict_size=struct.unpack_from('<I', pr, 1)[0], lc=lc, lp=lp, pb=pb)])
                    part = d.decompress(b[p + 5:p + 5 + ln], max_length=n)
                else: raise ValueError(kind)
            parts.append(part[:n])
        return b''.join(parts)
if __name__ == '__main__':
    a = Archive(sys.argv[1]); out = sys.argv[2]
    for f in a.files:
        print(f['size'], f['path'])
        dst = os.path.join(out, f['path'].replace(':', '_').lstrip('/\\'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, 'wb').write(a.extract(f))
