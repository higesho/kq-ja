"""SCI2/2.1（KQ7）のリソースを読む。ScummVM 2.0.0 の resource.cpp / decompressor.cpp（LZS）を写したもの
  python sci2resource.py <ゲームフォルダ> list
  python sci2resource.py <ゲームフォルダ> dump <type> <number> <出力>
種類の番号は SCI2.1 の表（0 view, 2 script, 7 font, 15 message, 17 heap ...）"""
import os
import struct
import sys

TYPES = ['view', 'pic', 'script', 'anim', 'sound', 'etc', 'vocab', 'font', 'cursor', 'patch', 'bitmap', 'palette',
         'audio', 'audio2', 'sync', 'message', 'map', 'heap', 'chunk', 'audio36', 'sync36', 'translation', 'robot',
         'vmd', 'duck', 'clut', 'tga', 'zzz']


class LZS:
    def __init__(self, src, size):
        self.s = src; self.p = 0; self.bits = 0; self.n = 0; self.size = size

    def msb(self, k):
        while self.n < k:
            b = self.s[self.p] if self.p < len(self.s) else 0
            self.p += 1
            self.bits |= b << (24 - self.n); self.n += 8
            self.bits &= 0xFFFFFFFF
        r = self.bits >> (32 - k)
        self.bits = (self.bits << k) & 0xFFFFFFFF; self.n -= k
        return r

    def complen(self):
        v = self.msb(2)
        if v < 3:
            return v + 2
        v = self.msb(2)
        if v < 3:
            return v + 5
        c = 8
        while True:
            nb = self.msb(4); c += nb
            if nb != 15:
                return c

    def run(self):
        out = bytearray()
        while len(out) < self.size:
            if self.msb(1):
                if self.msb(1):
                    offs = self.msb(7)
                    if not offs:
                        break
                else:
                    offs = self.msb(11)
                ln = self.complen()
                h = len(out) - offs
                for _ in range(ln):
                    out.append(out[h]); h += 1
            else:
                out.append(self.msb(8))
        return bytes(out)


class Game:
    def __init__(self, gdir):
        self.dir = gdir
        m = open(os.path.join(gdir, 'RESOURCE.MAP'), 'rb').read()
        dirs = []
        p = 0
        while True:
            t = m[p]; o = m[p + 1] | (m[p + 2] << 8); p += 3
            dirs.append((t, o))
            if t == 0xFF:
                break
        self.entries = {}
        for i in range(len(dirs) - 1):
            t, o = dirs[i]; e = dirs[i + 1][1]
            for q in range(o, e, 6):
                num, off = struct.unpack_from('<HI', m, q)
                self.entries[(t & 0x7F, num)] = off
        self.vol = open(os.path.join(gdir, 'RESOURCE.000'), 'rb')

    def patch(self, t, num):
        ext = {2: 'SCR', 17: 'HEP', 15: 'MSG', 0: 'V56', 7: 'FON'}.get(t)
        if ext:
            for d in (self.dir, os.path.join(self.dir, 'PATCHES')):
                p = os.path.join(d, '%d.%s' % (num, ext))
                if os.path.exists(p):
                    b = open(p, 'rb').read()
                    return b[2 + b[1]:] if b[1] < 0x80 else b[2:]
        return None

    def read(self, t, num, patches=True):
        if patches:
            r = self.patch(t, num)
            if r is not None:
                return r
        off = self.entries[(t, num)]
        f = self.vol; f.seek(off)
        tt, nn, packed, unpacked, comp = struct.unpack('<BHIIH', f.read(13))
        src = f.read(packed)
        if comp == 0:
            return src[:unpacked]
        if comp == 32:
            return LZS(src, unpacked).run()
        raise ValueError('compression %d' % comp)

    def numbers(self, t):
        return sorted(n for (tt, n) in self.entries if tt == t)


if __name__ == '__main__':
    g = Game(sys.argv[1])
    if sys.argv[2] == 'list':
        from collections import Counter
        c = Counter(t for t, n in g.entries)
        print({TYPES[t] if t < len(TYPES) else t: n for t, n in sorted(c.items())})
    elif sys.argv[2] == 'dump':
        t = TYPES.index(sys.argv[3]) if not sys.argv[3].isdigit() else int(sys.argv[3])
        open(sys.argv[5], 'wb').write(g.read(t, int(sys.argv[4])))
