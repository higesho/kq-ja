"""KQ7 のロボット動画（AVI\\*.RBT）の音を WAV に書き出す（ScummVM 2.0.0 の robot_decoder.cpp を写したもの）
使い方: python kq7_robot.py <RBT> <出力 WAV>
音は 22050Hz 16 ビット。区切り（パケット）は DPCM16 で、位置の偶奇で 1 つおきの標本に入る"""
import struct
import sys
import wave

HERE = __import__('os').path.dirname(__import__('os').path.abspath(__file__))
sys.path.insert(0, HERE)
from kq6_audio import T16

RATE = 22050
ZERO = 2048


def dpcm16(src):
    s, out = 0, []
    for b in src:
        s = s - T16[b & 0x7f] if b & 0x80 else s + T16[b]
        s = max(-32768, min(32767, s))
        out.append(s)
    return out


def main(path, outp):
    d = open(path, 'rb').read()
    assert d[0:2] == b'\x16\x00' and d[2:6] == b'SOL\0'
    ver, blk, zflag, _, nframes, palsize, prres = struct.unpack_from('<HHhHHHH', d, 6)
    haspal, hasaudio = d[24], d[25]
    fps = struct.unpack_from('<h', d, 28)[0]
    p = 60
    out = {}

    def put(pos, data):
        smp = dpcm16(data)
        for k, v in enumerate(smp):
            out[pos + 2 * k] = v
    if hasaudio:
        total, comp, even, odd = struct.unpack_from('<ihii', d, p)
        prim = p + 14
        if even + odd != prres:
            p = p + prres
        else:
            p = prim
        if total:
            put(0, d[prim:prim + even])
            put(1, d[prim + even:prim + even + odd])
    p += palsize
    w = 2 if ver == 5 else 4
    fmt = '<%d%s' % (nframes, 'H' if ver == 5 else 'i')
    vsz = struct.unpack_from(fmt, d, p); p += nframes * w
    rsz = struct.unpack_from(fmt, d, p); p += nframes * w
    p += 256 * 4 + 256 * 2
    if p % 2048:
        p += 2048 - p % 2048
    pos = p
    exp = blk - 8
    for i in range(nframes):
        q = pos + vsz[i]
        if hasaudio and q + 8 <= len(d):
            apos, asz = struct.unpack_from('<ii', d, q)
            if apos:
                data = d[q + 8:q + 8 + asz]
                if asz != exp:
                    data = b'\0' * ZERO + data
                put(apos, data)
        pos += rsz[i]
    n = max(out) + 1 if out else 0
    pcm = bytearray(n * 2)
    for k, v in out.items():
        struct.pack_into('<h', pcm, k * 2, v)
    with wave.open(outp, 'wb') as f:
        f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE)
        f.writeframes(bytes(pcm))
    print(path, 'version', ver, 'frames', nframes, 'fps', fps, '%.1f s' % (n / RATE))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
