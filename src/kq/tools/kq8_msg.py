"""KQ8 の MSG（SCI の message 版 5、頭に型 2 バイト）を読む・書く
  python kq8_msg.py list            … 各 MSG の件数
  python kq8_msg.py dump <out.tsv>  … id<TAB>話し手<TAB>文（id は <MSG 番号>.<noun>.<verb>.<cond>.<seq>）
同じ番号の MSG が複数の世界にある（CastleD と Daventry の 1000 など）。中身が同じなら一つにまとめる"""
import glob, hashlib, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(HERE))), 'Kings Quest 8')

def files():
    out = []
    for p in sorted(glob.glob(os.path.join(GAME, 'GAME', 'ENGLISH', '*.MSG')) + glob.glob(os.path.join(GAME, 'data', '*', 'English', '*.MSG'))):
        out.append(p)
    return out

def parse(b):
    """→ (頭 10 バイト, [(noun, verb, cond, seq, talker, 残り 4 バイト, 文)], 文の後ろの表)
    頭: 版 u32, 文の終わり-6 u16, 後ろの表の数 u16, 件数 u16。文の後ろに作者の覚え書きなどの表が続く"""
    assert b[0:2] == b'\x0f\x00'
    d = b[2:]
    ver = struct.unpack_from('<I', d, 0)[0]
    assert ver // 1000 == 5, ver
    cnt = struct.unpack_from('<H', d, 8)[0]
    recs = []
    for k in range(cnt):
        p = 10 + k * 11
        n, v, c, s, t = d[p:p + 5]
        off = struct.unpack_from('<H', d, p + 5)[0]
        e = d.find(b'\0', off)
        recs.append((n, v, c, s, t, d[p + 7:p + 11], d[off:e]))
    end = struct.unpack_from('<H', d, 4)[0] + 6
    return d[:10], recs, d[end:]

def build(head, recs, trailer):
    """文を差し替えた MSG を組む（後ろの表は元のまま）"""
    cnt = len(recs)
    body = bytearray()
    tab = bytearray()
    base = 10 + cnt * 11
    offs = {}
    for n, v, c, s, t, rest, txt in recs:
        o = base + len(body)
        body += txt + b'\0'
        assert o < 0x10000, 'MSG too large'
        tab += bytes([n, v, c, s, t]) + struct.pack('<H', o) + rest
    h = bytearray(head)
    struct.pack_into('<H', h, 8, cnt)
    end = base + len(body)
    assert end - 6 < 0x10000
    struct.pack_into('<H', h, 4, end - 6)
    return b'\x0f\x00' + bytes(h) + bytes(tab) + bytes(body) + trailer

def unique():
    """{MSG 番号: (代表のパス, [同じ中身のパス])}"""
    seen = {}
    for p in files():
        num = os.path.basename(p).split('.')[0]
        b = open(p, 'rb').read()
        h = hashlib.md5(b).hexdigest()
        seen.setdefault(num, {}).setdefault(h, []).append(p)
    return seen

if __name__ == '__main__':
    if sys.argv[1] == 'list':
        tot = 0; chars = 0
        for num, hs in unique().items():
            for h, ps in hs.items():
                head, recs, tr = parse(open(ps[0], 'rb').read())
                c = sum(len(r[6]) for r in recs)
                tot += len(recs); chars += c
                print(num, len(hs), len(recs), c, [os.path.relpath(x, GAME) for x in ps])
        print('total', tot, chars)
    elif sys.argv[1] == 'dump':
        with open(sys.argv[2], 'w', encoding='utf-8', newline='\n') as f:
            for num, hs in unique().items():
                assert len(hs) == 1, num
                for h, ps in hs.items():
                    head, recs, tr = parse(open(ps[0], 'rb').read())
                    for n, v, c, s, t, rest, txt in recs:
                        f.write('%s.%d.%d.%d.%d\t%d\t%s\n' % (num, n, v, c, s, t, txt.decode('latin-1').replace('\t', '\\t').replace('\r', '\\r').replace('\n', '\\n')))
