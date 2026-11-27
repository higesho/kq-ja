"""KQ6 CD のサンプル音（65535.MAP / RESOURCE.SFX）を WAV に書き出す
使い方: python kq6_audio.py <ゲームフォルダ> <出力フォルダ>
地図は頭 2 バイトのあと 5 バイト（u16 番号, u24 前からの差）で 0xFFFF まで。
中身は SOL（頭: 型 1 バイト, 頭の長さ 1 バイト, 'SOL\\0', 速さ u16, 旗 u8, 大きさ u32）。
旗 1=DPCM 圧縮, 4=16 ビット, 8=符号つき"""
import os
import struct
import sys
import wave

T16 = [0x0000, 0x0008, 0x0010, 0x0020, 0x0030, 0x0040, 0x0050, 0x0060, 0x0070, 0x0080,
       0x0090, 0x00A0, 0x00B0, 0x00C0, 0x00D0, 0x00E0, 0x00F0, 0x0100, 0x0110, 0x0120,
       0x0130, 0x0140, 0x0150, 0x0160, 0x0170, 0x0180, 0x0190, 0x01A0, 0x01B0, 0x01C0,
       0x01D0, 0x01E0, 0x01F0, 0x0200, 0x0208, 0x0210, 0x0218, 0x0220, 0x0228, 0x0230,
       0x0238, 0x0240, 0x0248, 0x0250, 0x0258, 0x0260, 0x0268, 0x0270, 0x0278, 0x0280,
       0x0288, 0x0290, 0x0298, 0x02A0, 0x02A8, 0x02B0, 0x02B8, 0x02C0, 0x02C8, 0x02D0,
       0x02D8, 0x02E0, 0x02E8, 0x02F0, 0x02F8, 0x0300, 0x0308, 0x0310, 0x0318, 0x0320,
       0x0328, 0x0330, 0x0338, 0x0340, 0x0348, 0x0350, 0x0358, 0x0360, 0x0368, 0x0370,
       0x0378, 0x0380, 0x0388, 0x0390, 0x0398, 0x03A0, 0x03A8, 0x03B0, 0x03B8, 0x03C0,
       0x03C8, 0x03D0, 0x03D8, 0x03E0, 0x03E8, 0x03F0, 0x03F8, 0x0400, 0x0440, 0x0480,
       0x04C0, 0x0500, 0x0540, 0x0580, 0x05C0, 0x0600, 0x0640, 0x0680, 0x06C0, 0x0700,
       0x0740, 0x0780, 0x07C0, 0x0800, 0x0900, 0x0A00, 0x0B00, 0x0C00, 0x0D00, 0x0E00,
       0x0F00, 0x1000, 0x1400, 0x1800, 0x1C00, 0x2000, 0x3000, 0x4000]
T8 = [0, 1, 2, 3, 6, 10, 15, 21]


def entries(gdir):
    m = open(os.path.join(gdir, '65535.MAP'), 'rb').read()[2:]
    out, off = [], 0
    for i in range(0, len(m) - 4, 5):
        n = struct.unpack_from('<H', m, i)[0]
        if n == 0xFFFF:
            break
        off += m[i + 2] | (m[i + 3] << 8) | (m[i + 4] << 16)
        out.append((n, off))
    return out


def decode(d):
    """→ (速さ, 16 ビットか, PCM のバイト列)"""
    hs = d[1]
    assert d[2:6] == b'SOL\0', d[:8]
    rate, flags = struct.unpack_from('<HB', d, 6)
    size = struct.unpack_from('<I', d, 9)[0]
    src = d[2 + hs:2 + hs + size]
    if flags & 1:
        if flags & 4:
            s, out = 0, bytearray()
            for b in src:
                s = s - T16[b & 0x7f] if b & 0x80 else s + T16[b]
                s = max(-32768, min(32767, s))
                out += struct.pack('<h', s)
            return rate, True, bytes(out)
        s, out = 0x80, bytearray()
        for b in src:
            for nb in (b >> 4, b & 15):
                s = s - T8[7 - (nb & 7)] if nb & 8 else s + T8[nb & 7]
                s = max(0, min(255, s))
                out.append(s)
        return rate, False, bytes(out)
    if flags & 4:
        return rate, True, bytes(src)
    if flags & 8:
        src = bytes((b + 128) & 255 for b in src)
    return rate, False, bytes(src)


def main(gdir, odir):
    os.makedirs(odir, exist_ok=True)
    v = open(os.path.join(gdir, 'RESOURCE.SFX'), 'rb')
    tot = 0
    for n, off in entries(gdir):
        v.seek(off)
        head = v.read(16)
        size = struct.unpack_from('<I', head, 9)[0]
        v.seek(off)
        d = v.read(2 + head[1] + size)
        rate, w16, pcm = decode(d)
        with wave.open(os.path.join(odir, '%05d.wav' % n), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2 if w16 else 1)
            w.setframerate(rate)
            w.writeframes(pcm)
        sec = len(pcm) / (2 if w16 else 1) / rate
        tot += sec
        print(n, rate, '16' if w16 else '8', '%.1fs' % sec)
    print('total %.1f min' % (tot / 60))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
