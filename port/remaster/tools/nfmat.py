# Looks at a Crash Team Racing Nitro-Fueled model's materials, for the remaster's reader (port/remaster/nitro.c): which material file
# each of its draw calls names, whether that file is in the same archive, and what each material holds: its objects' types, the pictures
# (handles) it names and the colours (float4s) it has. For a model that draws white or without pictures. Reads the player's own files;
# writes nothing. Python 3, in tools/dk: tools/dk python3 port/remaster/tools/nfmat.py ARCHIVE.pak MODELPATH [OTHER.pak...]
import bisect, struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pak import Archive

class IGZ:
    def __init__(self, b):
        self.b = b
        self.secs = []
        for i in range(8):
            a, bb, c, d = struct.unpack_from('<4I', b, 16 + i * 16)
            if c == 0 and d == 0: break
            self.secs.append((c, d))
        p, end = self.secs[0]; end += p; self.fix = {}
        while p < end:
            tag = b[p:p+4].decode(); count, size, start = struct.unpack_from('<3I', b, p + 4)
            self.fix[tag] = (count, b[p + start:p + size]); p += size
        self.tmet = [x.decode() for x in self.fix['TMET'][1].split(b'\0') if x]
        self.tstr = self.strings('TSTR')
        self.s1 = self.secs[1][0]
        self.objs = {}
        for o in self.packed('RVTB'):
            t = self.u64(self.s1 + o)
            self.objs[o] = self.tmet[t] if t < len(self.tmet) else '?%d' % t
        self.offs = sorted(self.objs)
        self.rofs = set(self.packed('ROFS')) if 'ROFS' in self.fix else set()
        self.rhnd = set(self.packed('RHND')) if 'RHND' in self.fix else set()
        body = self.fix['EXNM'][1] if 'EXNM' in self.fix else b''
        n = self.fix['EXNM'][0] if 'EXNM' in self.fix else 0
        self.exnm = [(self.tstr[struct.unpack_from('<I', body, 8*i)[0] & 0x7fffffff],
                      self.tstr[struct.unpack_from('<I', body, 8*i+4)[0] & 0x7fffffff]) for i in range(n)]
    def strings(self, tag):
        out = []; body = self.fix[tag][1]; i = 0
        while len(out) < self.fix[tag][0] and i < len(body):
            e = body.index(b'\0', i); out.append(body[i:e].decode('latin1')); i = e + 1
            if i < len(body) and body[i] == 0 and (i % 2): i += 1
        return out
    def packed(self, tag):
        count, body = self.fix[tag]; vals = []; last = 0; shift = 0; val = 0
        for byte in body:
            for nib in (byte & 15, byte >> 4):
                val |= (nib & 7) << shift
                if nib & 8: shift += 3
                else:
                    last = last + val * 4; vals.append(last); val = 0; shift = 0
                    if len(vals) == count: return vals
        return vals
    def u64(self, o): return struct.unpack_from('<Q', self.b, o)[0]
    def u32(self, o): return struct.unpack_from('<I', self.b, o)[0]
    def end(self, o):
        i = bisect.bisect_right(self.offs, o); return self.offs[i] if i < len(self.offs) else self.secs[1][1]
    def walk(self, o):
        seen = set(); stack = [o]; out = []
        while stack:
            x = stack.pop()
            if x in seen or x not in self.objs: continue
            seen.add(x); out.append(x)
            for f in range(x, self.end(x), 8):
                if f in self.rofs: stack.append(self.u64(self.s1 + f) & 0x7ffffff)
        return out

def find(paks, path):
    for a in paks:
        for f in a.files:
            p = f['path'].replace('\\', '/')
            if p.lower().endswith(path.lower()) and (len(p) == len(path) or p[-len(path)-1] in '/:'):
                return a, f
    return None, None

# a material file by its name: that file, or the one of that name made for this model ("NAME,MODEL,BITS.igz": a level's material files
# each have only what their own model uses), or else any model's
def find_material(paks, file, model):
    a, f = find(paks, file)
    if f is not None: return a, f
    stem = file[:-4].lower(); other = (None, None)
    for a in paks:
        for f in a.files:
            b = f['path'].replace('\\', '/').split('/')[-1].lower()
            if b.startswith(stem + ','):
                if b.startswith(stem + ',' + model.lower() + ','): return a, f
                if other[1] is None: other = (a, f)
    return other

def show_material(g, o, name):
    print('  material', name, g.objs.get(o))
    pics, consts = [], []
    for x in g.walk(o):
        t = g.objs[x]
        for f in range(x, g.end(x), 8):
            if f in g.rhnd: pics.append(g.exnm[g.u32(g.s1 + f) & 0x7fffffff][1])
        if t.startswith('igShaderConstantValue') and x + 16 in g.rofs:
            c = g.u64(g.s1 + x + 16) & 0x7ffffff
            n = g.u64(g.s1 + c + 16)
            cname = g.tstr[n] if n < len(g.tstr) else '?'
            if t.endswith('Vector'): v = '(%.3f %.3f %.3f %.3f)' % struct.unpack_from('<4f', g.b, g.s1 + x + 32)
            elif t.endswith('Float'): v = '%.3f' % struct.unpack_from('<f', g.b, g.s1 + x + 24)
            elif t.endswith('Bool'): v = str(g.b[g.s1 + x + 24])
            elif t.endswith('Int'): v = str(struct.unpack_from('<i', g.b, g.s1 + x + 24)[0])
            else: v = t
            consts.append('%s = %s' % (cname, v))
    for p in sorted(set(pics)): print('    picture', p)
    for c in sorted(set(consts)): print('    ', c)

def main():
    paks = [Archive(p) for p in [sys.argv[1]] + sys.argv[3:]]
    a, f = find(paks, sys.argv[2])
    if f is None: sys.exit('no %s in those archives' % sys.argv[2])
    g = IGZ(a.extract(f))
    print(f['path'], 'in', os.path.basename(a.path if hasattr(a, 'path') else sys.argv[1]))
    want = {}
    for name, space in g.exnm:
        file = space.split(',')[0] + '.igz'
        if 'material' in space.lower() or 'materials' in file.lower():
            want.setdefault(file, set()).add(name)
    print('materials it names:', {k: sorted(v) for k, v in want.items()})
    print('pictures it names itself:', sorted(set(s for n, s in g.exnm if s.lower().startswith(('colormap', 'textures')))))
    for file, names in want.items():
        ma, mf = find_material(paks, file, os.path.basename(f['path'].replace('\\', '/'))[:-4])
        if mf is None:
            print(' ', file, ': NOT in these archives'); continue
        print(' ', file, 'in', ma.files is not None and mf['path'])
        m = IGZ(ma.extract(mf))
        nl = [o for o, t in m.objs.items() if t == 'igNameList']; ol = [o for o, t in m.objs.items() if t == 'igObjectList']
        if not nl or not ol: print('    no name list'); continue
        n = m.u64(m.s1 + nl[0] + 16) & 0xffffffff
        for i in range(n):
            nm = m.tstr[m.u64(m.s1 + nl[0] + 40 + 16 * i)]
            if nm in names:
                show_material(m, m.u64(m.s1 + ol[0] + 40 + 8 * i) & 0x7ffffff, nm)
        for nm in names:
            if nm not in [m.tstr[m.u64(m.s1 + nl[0] + 40 + 16 * i)] for i in range(n)]:
                print('  material', nm, ': not in', file)

main()
