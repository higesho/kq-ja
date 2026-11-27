"""東雲 BDF（JIS X 0208）から 16x16 の字形表を作る
出力: 94 区 x 94 点 x 32 バイト（1 行 2 バイト, 上位ビットが左）
字形は枠の中央（14 ドットなら左上 1,1）に置く
使い方: python mkfont.py <bdf> <出力 bin>"""
import sys

def parse_bdf(path):
    glyphs = {}
    lines = open(path, encoding='latin-1').read().split('\n')
    i = 0
    fbb = None
    while i < len(lines):
        l = lines[i]
        if l.startswith('FONTBOUNDINGBOX'):
            fbb = list(map(int, l.split()[1:]))
        if l.startswith('STARTCHAR'):
            enc = None; bbx = None; bm = []
            i += 1
            while not lines[i].startswith('ENDCHAR'):
                t = lines[i]
                if t.startswith('ENCODING'):
                    enc = int(t.split()[1])
                elif t.startswith('BBX'):
                    bbx = list(map(int, t.split()[1:]))
                elif t == 'BITMAP':
                    i += 1
                    while not lines[i].startswith('ENDCHAR'):
                        bm.append(int(lines[i], 16)); i += 1
                    break
                i += 1
            glyphs[enc] = (bbx, bm)
        i += 1
    return fbb, glyphs

def main(src, out):
    fbb, glyphs = parse_bdf(src)
    fw, fh, fx, fy = fbb
    ox = (16 - fw) // 2
    oy = (16 - fh) // 2
    buf = bytearray(94 * 94 * 32)
    n = 0
    for code, (bbx, bm) in glyphs.items():
        r = (code >> 8) - 0x21; c = (code & 0xff) - 0x21
        if not (0 <= r < 94 and 0 <= c < 94):
            continue
        w, h, bx, by = bbx
        nbytes = (w + 7) // 8
        # 字形の左上の位置（フォントの基準線から）
        top = (fh + fy) - (h + by)
        base = (r * 94 + c) * 32
        for y, row in enumerate(bm):
            yy = oy + top + y
            if not (0 <= yy < 16):
                continue
            for x in range(w):
                if row & (1 << (nbytes * 8 - 1 - x)):
                    xx = ox + bx - fx + x
                    if 0 <= xx < 16:
                        buf[base + yy * 2 + (xx >> 3)] |= 0x80 >> (xx & 7)
        n += 1
    open(out, 'wb').write(buf)
    print(n, 'glyphs ->', out)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
