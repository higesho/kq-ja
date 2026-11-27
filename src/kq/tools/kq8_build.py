"""KQ8 の訳から KQJP の中身を作る
  python kq8_build.py [出力フォルダ]   （既定は data/kq8）
入力: translation/kq8/ja/*.tsv（id<TAB>訳。id は kq8_msg.py dump と同じ）
出力: kq8.dat（訳だけ。DLL が英語の MSG に当てる）と kq8chars.bin（使う字の区点、u16 の並び）
  --msg を付けると確かめ用に NNNN.MSG（訳を当てた MSG）も書く
日本語の字のあとには折り返し用の空白を入れる（行頭に来てはいけない字の前・行末に来てはいけない字の後には入れない）。
空白は DLL が幅 1 の透明な字にする"""
import glob, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import kq8_msg as M

NO_HEAD = set('、。，．・：；？！ー～…‥」』）］｝〉》】ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ々')
NO_TAIL = set('「『（［｛〈《【')
PREFIX = re.compile(rb'^(?:\([^)]*\) *)+')

def is_ja(ch):
    return ord(ch) >= 0x3000 or ch in '　'

def breakable(s):
    out = []
    for i, ch in enumerate(s):
        out.append(ch)
        if not is_ja(ch) or i + 1 >= len(s):
            continue
        nx = s[i + 1]
        if not is_ja(nx) or nx in NO_HEAD or ch in NO_TAIL:
            continue
        out.append(' ')
    return ''.join(out)

def load_ja():
    ja = {}
    for p in sorted(glob.glob(os.path.join(WORK, 'translation', 'kq8', 'ja', '*.tsv'))):
        for line in open(p, encoding='utf-8'):
            line = line.rstrip('\n')
            if not line or line.startswith('#') or '\t' not in line:
                continue
            k, v = line.split('\t', 1)
            if '\t' in v:
                v = v.split('\t')[-1]
            ja[k] = v.replace('\\r', '\r').replace('\\n', '\n')
    return ja

def encode(t):
    return breakable(t).encode('euc_jp')

def main(out, write_msg=False):
    os.makedirs(out, exist_ok=True)
    dat = []
    ja = load_ja()
    used = set()
    nmsg = 0; nrep = 0
    for num, hs in M.unique().items():
        (h, ps), = hs.items()
        head, recs, tr = M.parse(open(ps[0], 'rb').read())
        new = []; changed = False
        for n, v, c, s, t, rest, txt in recs:
            k = '%s.%d.%d.%d.%d' % (num, n, v, c, s)
            if k in ja and ja[k] != '':
                # 頭の演技の指示（"([#])(FRUSTRATED) " など）はゲームが読むので英文のまま残す
                m = PREFIX.match(txt)
                e = encode(ja[k])
                dat.append(struct.pack('<H4BH', int(num), n, v, c, s, len(e)) + e)
                b = (m.group(0) if m else b'') + e
                new.append((n, v, c, s, t, rest, b)); changed = True; nrep += 1
                i = 0
                while i < len(b):
                    if b[i] >= 0xA1:
                        used.add((b[i] - 0xA1) * 94 + (b[i + 1] - 0xA1)); i += 2
                    else:
                        i += 1
            else:
                new.append((n, v, c, s, t, rest, txt))
        if changed and write_msg:
            open(os.path.join(out, '%s.MSG' % num), 'wb').write(M.build(head, new, tr))
            nmsg += 1
    with open(os.path.join(out, 'kq8.dat'), 'wb') as f:
        f.write(b'KQ8J' + struct.pack('<I', len(dat)) + b''.join(dat))
    # 「？」は字がない時の代わりにも使う
    used.add((0xA1 - 0xA1) * 94 + (0xA9 - 0xA1))
    with open(os.path.join(out, 'kq8chars.bin'), 'wb') as f:
        for u in sorted(used):
            f.write(struct.pack('<H', u))
    print(nrep, 'lines in', nmsg, 'MSG,', len(used), 'chars ->', out)

if __name__ == '__main__':
    a = [x for x in sys.argv[1:] if x != '--msg']
    main(a[0] if a else os.path.join(WORK, 'data', 'kq8'), '--msg' in sys.argv)
