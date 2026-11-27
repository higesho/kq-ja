"""SCI1.1 のゲームから文章を抜き出す（KQ6 など）
使い方: python msg_extract.py <ゲームフォルダ> <出力tsv>
- 会話・説明: MESSAGE.MAP / RESOURCE.MSG の message 資源（版 2〜4）
  id: M<資源>.<noun>.<verb>.<cond>.<seq>  文は ScummVM の processString と同じ処理（\\xx・\\c・舞台指示 (ABC) を除く）後
- TEXT 資源: T<資源>.<行>
- heap 資源（スクリプトの文字列）: H<資源>.<番号>（文らしいものだけ。フォルダの *.HEP を優先）"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sciresource as sr
from agi_extract import esc


def hexv(c):
    c = chr(c)
    if '0' <= c <= '9':
        return ord(c) - 48
    if 'A' <= c <= 'F':
        return ord(c) - 55
    if 'a' <= c <= 'f':
        return ord(c) - 87
    return -1


def process(s):
    """MessageState::processString（SCI1.1）"""
    out = bytearray()
    i = 0
    n = len(s)
    while i < n:
        c = s[i]
        if c == 0x5C and i + 2 < n and hexv(s[i + 1]) >= 0 and hexv(s[i + 2]) >= 0:
            out.append(hexv(s[i + 1]) * 16 + hexv(s[i + 2])); i += 3; continue
        if c == 0x5C and i + 1 < n:
            out.append(s[i + 1]); i += 2; continue
        if c == 0x28:
            j = i + 1
            ok = False
            while j < n:
                if s[j] == 0x29:
                    ok = True
                    break
                if 0x61 <= s[j] <= 0x7A or 0x30 <= s[j] <= 0x39:
                    break
                j += 1
            if ok:
                i = j + 1
                while i < n and s[i] in (0x0A, 0x0D, 0x20):
                    i += 1
                continue
        out.append(c); i += 1
    return bytes(out)


def messages(d):
    ver = struct.unpack_from('<I', d, 0)[0] // 1000
    if ver == 4:
        hs, rs = 10, 11
    elif ver == 3:
        hs, rs = 8, 10
    elif ver == 2:
        hs, rs = 6, 4
    else:
        raise ValueError('message version %d' % ver)
    cnt = struct.unpack_from('<H', d, hs - 2)[0]
    out = []
    for k in range(cnt):
        p = hs + k * rs
        if ver == 2:
            noun, verb = d[p], d[p + 1]; cond = seq = 0; talker = 0
            off = struct.unpack_from('<H', d, p + 2)[0]
        else:
            noun, verb, cond, seq, talker = d[p:p + 5]
            off = struct.unpack_from('<H', d, p + 5)[0]
        e = d.find(b'\0', off)
        out.append(((noun, verb, cond, seq), talker, d[off:e if e >= 0 else len(d)]))
    return out


class MsgMap(sr.Game):
    """MESSAGE.MAP → RESOURCE.MSG"""
    def __init__(self, gdir):
        self.dir = gdir
        self.map = open(os.path.join(gdir, 'MESSAGE.MAP'), 'rb').read()
        self.entries = {}
        self.kind = None
        self._read_map()

    def _vol(self, v):
        return os.path.join(self.dir, 'RESOURCE.MSG')


def heap_strings(d):
    out = []
    for m in re.finditer(rb'[\x20-\x7e\x0a\x0d]{4,}(?=\x00)', d):
        s = m.group(0)
        t = s.decode('latin-1')
        if not re.search(r'[A-Za-z]{2}', t):
            continue
        if ' ' not in t.strip() and not re.match(r'^[A-Z][a-z]+[!.?]?$', t.strip()):
            continue
        out.append(s)
    return out


def extract(gdir):
    rows = []
    mm = MsgMap(gdir)
    for n in mm.numbers(15):
        try:
            d = mm.read(15, n)
        except Exception as ex:
            print('msg', n, ex); continue
        for (nn, vb, cd, sq), talker, s in messages(d):
            t = process(s)
            if t and re.search(rb'[A-Za-z]{2}', t):
                rows.append(('M%03d.%d.%d.%d.%d' % (n, nn, vb, cd, sq), t, talker))
    g = sr.Game(gdir)
    for n in g.numbers(3):
        d = g.read(3, n)
        for i, s in enumerate(d.split(b'\0')):
            if s and re.search(rb'[A-Za-z]{2}', s):
                rows.append(('T%03d.%03d' % (n, i), s, 0))
    heaps = {}
    for n in g.numbers(17):
        try:
            heaps[n] = g.read(17, n)
        except Exception as ex:
            print('heap', n, ex)
    for f in os.listdir(gdir):
        m = re.match(r'^(\d+)\.HEP$', f, re.I)
        if m:
            d = open(os.path.join(gdir, f), 'rb').read()
            heaps[int(m.group(1))] = d[2:]   # 先頭 2 バイトは資源の種類と頭の大きさ
    for n in sorted(heaps):
        for i, s in enumerate(heap_strings(heaps[n])):
            rows.append(('H%03d.%03d' % (n, i), s, 0))
    return rows


if __name__ == '__main__':
    rows = extract(sys.argv[1])
    with open(sys.argv[2], 'w', encoding='utf-8', newline='\n') as f:
        for i, m, _ in rows:
            f.write(i + '\t' + esc(m) + '\n')
    tal = os.path.splitext(sys.argv[2])[0] + '_talker.tsv'
    with open(tal, 'w', encoding='utf-8', newline='\n') as f:
        for i, _, t in rows:
            if i.startswith('M'):
                f.write('%s\t%d\n' % (i, t))
    print(len(rows), 'rows', sum(len(m) for _, m, _ in rows), 'bytes', len(set(m for _, m, _ in rows)), 'unique')
