"""KQ7 の声の訳の組を作る・字幕の頁を組む
  python kq7_voice.py batches <組の数>   → translation/kq7/voice/batches/kq7v_NN.tsv（id<TAB>聞き取った英文<TAB>台本の英文）
  python kq7_voice.py subs [--en]       → translation/kq7/subs.tsv（build_subs.py と同じ形）
声: audio/kq7（audio36、id は A<モジュール>.<noun>.<verb>.<cond>.<seq>）
動画: audio/kq7r（ロボット R91 など）。動画は区切りごとに 1 行（id は AR91.NN）、字幕も区切りの時刻で出す
台本: ALTRES のメッセージ（声と同じ番号）。聞き取りが空なら台本を使う"""
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
GAME = os.path.join(os.path.dirname(os.path.dirname(WORK)), 'Kings Quest 7')
TDIR = os.path.join(WORK, 'translation', 'kq7')


def script_msgs():
    import sci2resource as s2
    import msg_extract as me
    m = open(os.path.join(GAME, 'ALTRES.MAP'), 'rb').read()
    v = open(os.path.join(GAME, 'ALTRES.000'), 'rb')
    end = struct.unpack_from('<H', m, 4)[0]
    out = {}
    for q in range(0x0a, end, 6):
        num, off = struct.unpack_from('<HI', m, q)
        v.seek(off)
        tt, nn, pk, up, cp = struct.unpack('<BHIIH', v.read(13))
        src = v.read(pk)
        d = bytearray(s2.LZS(src, up).run() if cp == 32 else src)
        d[0:4] = struct.pack('<I', 4000)
        for (a, b, c, e), talker, txt in me.messages(bytes(d)):
            t = me.process(txt).decode('latin-1').replace('\r', ' ').replace('\n', ' ').replace('\t', ' ')
            t = ' '.join(t.split()).strip()
            if t.startswith('"') and t.endswith('"') and len(t) >= 2:
                t = t[1:-1].strip()
            out['%d.%d.%d.%d.%d' % (num, a, b, c, e)] = t
    return out


def robot_segs():
    """{動画の id: [(開始秒, 終了秒, 英文)]}"""
    p = os.path.join(WORK, 'audio', 'kq7r', 'segments.json')
    return json.load(open(p, encoding='utf-8'))


def rows():
    from voice_common import load_transcripts
    msgs = script_msgs()
    out = []
    for k, r in load_transcripts('kq7').items():
        t = ' '.join(s['t'] for s in r['segs']).strip()
        sc = msgs.get(k, '')
        if not t and not sc.strip('". '):
            continue
        out.append(('A' + k, t or sc, sc))
    for rid, segs in robot_segs().items():
        for i, (a, b, t) in enumerate(segs):
            out.append(('A%s.%02d' % (rid, i), t, ''))
    out.sort()
    return out


def batches(n):
    rs = rows()
    bd = os.path.join(TDIR, 'voice', 'batches')
    os.makedirs(bd, exist_ok=True)
    os.makedirs(os.path.join(TDIR, 'voice', 'ja'), exist_ok=True)
    total = sum(len(t) for _, t, _ in rs)
    per = total / n
    k, acc, cur = 1, 0, []

    def flush(k, cur):
        with open(os.path.join(bd, 'kq7v_%02d.tsv' % k), 'w', encoding='utf-8', newline='\n') as f:
            for i, t, sc in cur:
                f.write('%s\t%s\t%s\n' % (i, t, sc if sc != t else ''))
    for x in rs:
        cur.append(x); acc += len(x[1])
        if acc >= per * k and k < n:
            flush(k, cur); k += 1; cur = []
    if cur:
        flush(k, cur)
    print(len(rs), 'lines', total, 'chars ->', k, 'batches')


def subs(use_en=False):
    from voice_common import load_transcripts
    from build_subs import load_ja, paginate, zen
    ja = load_ja('kq7')
    tr = load_transcripts('kq7')
    msgs = script_msgs() if use_en else {}
    out = []
    for k, r in sorted(tr.items()):
        key = 'A' + k
        segs = r['segs']
        if use_en:
            text = ' '.join(s['t'] for s in segs) or msgs.get(k, '')
            text = zen(text) if text else ''
        else:
            text = ja.get(key, '')
            if text.startswith('#SKIP'):
                text = ''
            text = zen(text) if text else ''
        if not text:
            continue
        pages = paginate(text)
        if not pages:
            continue
        if segs:
            s0, s1 = segs[0]['s'], segs[-1]['e']
        else:
            s0, s1 = 0, r.get('dur', 1)
        total = sum(len(''.join(p)) for p in pages)
        acc, row = 0, [key]
        for i, p in enumerate(pages):
            t = 0 if i == 0 else int((s0 + (s1 - s0) * acc / total) * 60)
            row += [str(t), '\\n'.join(p)]
            acc += len(''.join(p))
        out.append('\t'.join(row))
    # 動画: 区切りの開始で出し、次の区切りまで 1 秒以上空けば消す
    for rid, segs in sorted(robot_segs().items()):
        row = ['A' + rid]
        for i, (a, b, t) in enumerate(segs):
            key = 'A%s.%02d' % (rid, i)
            text = zen(t) if use_en else (zen(ja[key]) if ja.get(key) and not ja[key].startswith('#SKIP') else '')
            if not text:
                continue
            pages = paginate(text)
            for j, p in enumerate(pages):
                row += [str(int((a + (b - a) * j / len(pages)) * 60)), '\\n'.join(p)]
            nxt = segs[i + 1][0] if i + 1 < len(segs) else None
            if nxt is None or nxt - b > 1.0:
                row += [str(int((b + 0.5) * 60)), '']
        if len(row) > 1:
            out.append('\t'.join(row))
    p = os.path.join(TDIR, 'subs.tsv')
    with open(p, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    print(len(out), 'subtitles ->', p)


if __name__ == '__main__':
    if sys.argv[1] == 'batches':
        batches(int(sys.argv[2]))
    else:
        subs('--en' in sys.argv)
