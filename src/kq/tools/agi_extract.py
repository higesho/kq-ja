"""AGI v2 のゲームから文章を抜き出す: LOGIC のメッセージ, OBJECT の品物名
使い方: python agi_extract.py <ゲームフォルダ> <出力tsv>
tsv: id<TAB>英文（\\n は改行, \\\\ は逆斜線, \\t はタブ）"""
import sys, os
KEY = b"Avis Durgan"

def esc(b):
    s = b.decode('latin-1')
    return s.replace('\\', '\\\\').replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t')

def unesc(s):
    out = []; i = 0
    while i < len(s):
        c = s[i]
        if c == '\\' and i + 1 < len(s):
            n = s[i + 1]
            out.append({'n': '\n', 'r': '\r', 't': '\t', '\\': '\\'}.get(n, '\\' + n)); i += 2
        else:
            out.append(c); i += 1
    return ''.join(out)

def readdir(path):
    d = open(path, 'rb').read(); r = []
    for i in range(0, len(d) // 3):
        a, b, c = d[i * 3:i * 3 + 3]
        if a == 0xff and b == 0xff and c == 0xff:
            r.append(None); continue
        vol = a >> 4; off = ((a & 0xf) << 16) | (b << 8) | c
        r.append((vol, off))
    return r

def readres(gdir, vol, off):
    d = open(os.path.join(gdir, 'VOL.%d' % vol), 'rb').read()
    assert d[off] == 0x12 and d[off + 1] == 0x34, "bad sig"
    ln = d[off + 3] | (d[off + 4] << 8)
    return d[off + 5:off + 5 + ln]

def logic_msgs(res):
    codelen = res[0] | (res[1] << 8)
    p = codelen + 2
    n = res[p]; endoff = res[p + 1] | (res[p + 2] << 8)
    base = p + 1
    ptrs = [res[p + 3 + i * 2] | (res[p + 4 + i * 2] << 8) for i in range(n)]
    tstart = p + 3 + n * 2
    enc = bytearray(res[tstart:base + endoff])
    dec = bytes(enc[i] ^ KEY[i % len(KEY)] for i in range(len(enc)))
    out = []
    for i, pt in enumerate(ptrs):
        if pt == 0:
            out.append(None); continue
        o = base + pt - tstart
        e = dec.find(b'\0', o)
        out.append(dec[o:e])
    return out

def objects(gdir):
    d = bytearray(open(os.path.join(gdir, 'OBJECT'), 'rb').read())
    d = bytes(d[i] ^ KEY[i % len(KEY)] for i in range(len(d)))
    first = d[0] | (d[1] << 8)
    n = first // 3; r = []
    for i in range(n):
        p = d[i * 3] | (d[i * 3 + 1] << 8)
        p += 3
        e = d.find(b'\0', p)
        r.append(d[p:e])
    return r

def extract(gdir):
    rows = []
    for ln, ent in enumerate(readdir(os.path.join(gdir, 'LOGDIR'))):
        if not ent:
            continue
        try:
            msgs = logic_msgs(readres(gdir, *ent))
        except Exception as ex:
            print('logic', ln, 'error', ex); continue
        for mi, m in enumerate(msgs):
            if m:
                rows.append(('L%03d.%03d' % (ln, mi + 1), m))
    for oi, o in enumerate(objects(gdir)):
        if o and o != b'?':
            rows.append(('O%03d' % oi, o))
    return rows

if __name__ == '__main__':
    gdir, out = sys.argv[1], sys.argv[2]
    rows = extract(gdir)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        for i, m in rows:
            f.write(i + '\t' + esc(m) + '\n')
    print(len(rows), 'rows', sum(len(m) for _, m in rows), 'bytes', len(set(m for _, m in rows)), 'unique')
