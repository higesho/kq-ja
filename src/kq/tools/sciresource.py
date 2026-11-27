"""SCI（0/1/1.1）のリソースを読む。ScummVM 2.0.0 の resource.cpp / decompressor.cpp / common/dcl.cpp を写したもの
  python sciresource.py <ゲームフォルダ> list
  python sciresource.py <ゲームフォルダ> dump <type> <number> <出力>
"""
import os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(os.path.dirname(HERE), 'ref', 'scummvm-2.0.0')

# ---------------- 解凍 ----------------
class Bits:
    def __init__(self, d):
        self.d = d; self.p = 0; self.bits = 0; self.n = 0
    def byte(self):
        b = self.d[self.p] if self.p < len(self.d) else 0
        self.p += 1
        return b
    def msb(self, n):
        while self.n < n:
            self.bits |= self.byte() << (24 - self.n); self.n += 8
            self.bits &= 0xFFFFFFFF
        r = self.bits >> (32 - n)
        self.bits = (self.bits << n) & 0xFFFFFFFF; self.n -= n
        return r
    def lsb(self, n):
        while self.n < n:
            self.bits |= self.byte() << self.n; self.n += 8
        r = self.bits & ((1 << n) - 1)
        self.bits >>= n; self.n -= n
        return r

def unpack_huffman(src, size):
    numnodes = src[0]; term = src[1] | 0x100
    nodes = src[2:2 + numnodes * 2]
    b = Bits(src[2 + numnodes * 2:]); out = bytearray()
    while len(out) < size:
        i = 0
        while nodes[i + 1]:
            if b.msb(1):
                nx = nodes[i + 1] & 0x0F
                if nx == 0:
                    c = b.msb(8) | 0x100; break
            else:
                nx = nodes[i + 1] >> 4
            i += nx << 1
        else:
            c = nodes[i] | (nodes[i + 1] << 8)
        if c == term:
            break
        out.append(c & 0xFF)
    return bytes(out)

def unpack_lzw(src, size):
    b = Bits(src); out = bytearray()
    numbits, curtoken, endtoken = 9, 0x102, 0x1FF
    tl = [0] * 4096; tll = [0] * 4096
    while len(out) < size:
        tok = b.lsb(numbits)
        if tok == 0x101:
            break
        if tok == 0x100:
            numbits, endtoken, curtoken = 9, 0x1FF, 0x102; continue
        if tok > 0xFF:
            last = tll[tok] + 1
            st = tl[tok]
            for i in range(last):
                if len(out) >= size: break
                out.append(out[st + i])
        else:
            last = 1; out.append(tok)
        if curtoken > endtoken and numbits < 12:
            numbits += 1; endtoken = (endtoken << 1) + 1
        if curtoken <= endtoken:
            tl[curtoken] = len(out) - last; tll[curtoken] = last; curtoken += 1
    return bytes(out)

def unpack_lzw1(src, size):
    b = Bits(src); out = bytearray()
    numbits, curtoken, endtoken = 9, 0x102, 0x1FF
    data = [0] * 0x1004; nxt = [0] * 0x1004
    lastchar = 0; lastbits = 0; start = 0
    while len(out) < size:
        bs = b.msb(numbits)
        if bs == 0x101:
            break
        if start == 0:
            out.append(bs & 0xFF); lastbits = bs; lastchar = bs & 0xFF; start = 1; continue
        if bs == 0x100:
            numbits, curtoken, endtoken, start = 9, 0x102, 0x1FF, 0; continue
        tok = bs; stak = []
        if tok >= curtoken:
            tok = lastbits; stak.append(lastchar)
        while 0xFF < tok < 0x1004:
            stak.append(data[tok]); tok = nxt[tok]
        lastchar = tok & 0xFF; stak.append(lastchar)
        while stak and len(out) < size:
            out.append(stak.pop())
        if curtoken <= endtoken:
            data[curtoken] = lastchar; nxt[curtoken] = lastbits; curtoken += 1
            if curtoken == endtoken and numbits < 12:
                numbits += 1; endtoken = (endtoken << 1) + 1
        lastbits = bs
    return bytes(out)

_trees = None
def dcl_trees():
    global _trees
    if _trees:
        return _trees
    src = open(os.path.join(REF, 'common', 'dcl.cpp'), encoding='latin-1').read()
    res = {}
    for name in ('length_tree', 'distance_tree', 'ascii_tree'):
        body = src[src.index('static const int %s[]' % name):]
        body = body[:body.index('};')]
        t = []
        for m in re.finditer(r'(BN|LN)\((\d+),\s*(\d+)(?:,\s*(\d+))?\)', body):
            if m.group(1) == 'BN':
                t.append((int(m.group(3)) << 12) | int(m.group(4)))
            else:
                t.append(int(m.group(3)) | 0x40000000)
        res[name] = t
    _trees = res
    return res

def unpack_dcl(src, size):
    T = dcl_trees(); b = Bits(src); out = bytearray()
    def look(t):
        p = 0
        while not (t[p] & 0x40000000):
            p = (t[p] & 0xFFF) if b.lsb(1) else (t[p] >> 12)
        return t[p] & 0xFFFF
    mode = b.lsb(8); dtype = b.lsb(8)
    dsize = {4: 1024, 5: 2048, 6: 4096}[dtype]
    while len(out) < size:
        if b.lsb(1):
            v = look(T['length_tree'])
            ln = v + 2 if v < 8 else 8 + (1 << (v - 7)) + b.lsb(v - 7)
            if ln == 519:
                break
            v = look(T['distance_tree'])
            off = ((v << 2) | b.lsb(2)) if ln == 2 else ((v << dtype) | b.lsb(dtype))
            off += 1
            for _ in range(ln):
                out.append(out[-off])
        else:
            out.append(look(T['ascii_tree']) if mode == 1 else b.lsb(8))
    return bytes(out[:size])

# ---------------- 地図と巻 ----------------
TYPES0 = ['view', 'pic', 'script', 'text', 'sound', 'memory', 'vocab', 'font', 'cursor', 'patch',
          'bitmap', 'palette', 'cdaudio', 'audio', 'sync', 'message', 'map', 'heap', 'audio36', 'sync36', 'xlate']

class Game:
    def __init__(self, gdir):
        self.dir = gdir
        self.map = open(os.path.join(gdir, 'RESOURCE.MAP'), 'rb').read()
        self.entries = {}   # (type, num) -> (vol, off)
        self.kind = None
        self._read_map()

    def _vol(self, v):
        for n in ('RESOURCE.%03d' % v, 'resource.%03d' % v):
            p = os.path.join(self.dir, n)
            if os.path.exists(p):
                return p
        raise FileNotFoundError('RESOURCE.%03d' % v)

    def _read_map(self):
        m = self.map
        # SCI1 以降は先頭が種類の目次（種類 0x80〜, u16 位置）
        if m[0] >= 0x80 and m[0] <= 0x91:
            dirs = []
            p = 0
            while True:
                t = m[p]; o = m[p + 1] | (m[p + 2] << 8); p += 3
                dirs.append((t, o))
                if t == 0xFF:
                    break
            # 項目の大きさ: 6 (SCI1) か 5 (SCI1.1)
            sizes = [(dirs[i + 1][1] - dirs[i][1]) for i in range(len(dirs) - 1)]
            esize = 5 if all(s % 5 == 0 for s in sizes) and not all(s % 6 == 0 for s in sizes) else 6
            self.kind = 'sci11' if esize == 5 else 'sci1'
            for i in range(len(dirs) - 1):
                t, o = dirs[i]; e = dirs[i + 1][1]
                for q in range(o, e, esize):
                    num = m[q] | (m[q + 1] << 8)
                    if esize == 6:
                        v = struct.unpack('<I', m[q + 2:q + 6])[0]
                        self.entries[(t & 0x7F, num)] = (v >> 28, v & 0x0FFFFFFF)
                    else:
                        v = m[q + 2] | (m[q + 3] << 8) | (m[q + 4] << 16)
                        self.entries[(t & 0x7F, num)] = (0, v << 1)
        else:
            self.kind = 'sci0'
            for q in range(0, len(m) - 5, 6):
                rid, v = struct.unpack('<HI', m[q:q + 6])
                if rid == 0xFFFF:
                    break
                self.entries[(rid >> 11, rid & 0x7FF)] = (v >> 26, v & 0x3FFFFFF)

    def read(self, t, num):
        vol, off = self.entries[(t, num)]
        f = open(self._vol(vol), 'rb'); f.seek(off)
        if self.kind == 'sci0':
            h = f.read(8)
            _, packed, unpacked, method = struct.unpack('<HHHH', h); packed -= 4
        else:
            h = f.read(9)
            _, _, packed, unpacked, method = struct.unpack('<BHHHH', h)
            if self.kind == 'sci1':
                packed -= 4
        src = f.read(packed)
        if method == 0:
            return src[:unpacked]
        if self.kind == 'sci0':
            fn = {1: unpack_lzw, 2: unpack_huffman}.get(method)
        else:
            fn = {1: unpack_huffman, 2: unpack_lzw1, 18: unpack_dcl, 19: unpack_dcl, 20: unpack_dcl}.get(method)
        if not fn:
            raise ValueError('method %d (%s %d)' % (method, TYPES0[t] if t < len(TYPES0) else t, num))
        return fn(src, unpacked)

    def numbers(self, t):
        return sorted(n for (tt, n) in self.entries if tt == t)

if __name__ == '__main__':
    g = Game(sys.argv[1])
    if sys.argv[2] == 'list':
        from collections import Counter
        c = Counter(t for t, n in g.entries)
        print(g.kind, {TYPES0[t] if t < len(TYPES0) else t: n for t, n in sorted(c.items())})
    elif sys.argv[2] == 'dump':
        t = TYPES0.index(sys.argv[3]) if not sys.argv[3].isdigit() else int(sys.argv[3])
        open(sys.argv[5], 'wb').write(g.read(t, int(sys.argv[4])))
