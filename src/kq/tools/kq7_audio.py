"""KQ7 の声（map 資源 → RESOURCE.AUD の audio36）を一覧にし、WAV に書き出す
使い方: python kq7_audio.py <ゲームフォルダ> list
        python kq7_audio.py <ゲームフォルダ> wav <出力フォルダ>
地図（SCI32 の後期形式）: 頭に u32 の位置、各項目は u32BE（noun verb cond seq、seq の 0x80 は口の動きつき）、
u24 の前からの差、口の動きつきなら u16 の大きさ。0xFF で終わり。
id は「モジュール.noun.verb.cond.seq」（メッセージと同じ形）"""
import os
import struct
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sci2resource as s2
from kq6_audio import decode


def entries(gdir):
    g = s2.Game(gdir)
    out = []
    for mod in g.numbers(16):
        if mod == 65535:
            continue
        m = g.read(16, mod)
        off = struct.unpack_from('<I', m, 0)[0]
        p = 4
        while p + 4 <= len(m):
            n = struct.unpack_from('>I', m, p)[0]; p += 4
            if (n & 0xFF) == 0xFF:
                break
            off += m[p] | (m[p + 1] << 8) | (m[p + 2] << 16); p += 3
            sync = 0
            if n & 0x80:
                sync = struct.unpack_from('<H', m, p)[0]; p += 2
            noun, verb, cond, seq = n >> 24, (n >> 16) & 0xFF, (n >> 8) & 0xFF, n & 0x3F
            out.append(('%d.%d.%d.%d.%d' % (mod, noun, verb, cond, seq), off + sync))
    return out


def read(v, off):
    v.seek(off)
    h = v.read(64)
    # SOL: 型 1 バイト, 頭の長さ 1 バイト, 'SOL\0', 速さ u16, 旗 u8, 大きさ u32
    if h[2:5] != b'SOL':
        return None
    hl = h[1]
    size = struct.unpack_from('<I', h, 9)[0]
    v.seek(off)
    return v.read(2 + hl + size)


if __name__ == '__main__':
    gdir = sys.argv[1]
    es = entries(gdir)
    v = open(os.path.join(gdir, 'RESOURCE.AUD'), 'rb')
    if sys.argv[2] == 'list':
        tot = 0; bad = 0
        for i, off in es:
            d = read(v, off)
            if d is None:
                bad += 1; continue
            rate = struct.unpack_from('<H', d, 6)[0]
            fl = d[8]
            n = struct.unpack_from('<I', d, 9)[0]
            smp = n * (2 if fl & 1 else 1) // (2 if fl & 4 else 1)
            tot += smp / rate
        print(len(es), 'entries', bad, 'bad', '%.1f min' % (tot / 60))
    else:
        od = sys.argv[3]
        os.makedirs(od, exist_ok=True)
        for i, off in es:
            d = read(v, off)
            if d is None:
                continue
            rate, b16, pcm = decode(d)
            with wave.open(os.path.join(od, i + '.wav'), 'wb') as w:
                w.setnchannels(1); w.setsampwidth(2 if b16 else 1); w.setframerate(rate)
                w.writeframes(pcm)
