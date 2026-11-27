"""訳の表から KQJP の辞書（.dat）を作る
使い方: python build_dat.py <ゲーム名 kq1 など> [出力]
読むもの: translation/<game>/en_all.tsv（id, 英文）
          translation/<game>/ja/*.tsv（id, 訳）  … 後に読んだものが上書き（fix*.tsv は最後）
          translation/common/sys_agi.tsv など（英文, 訳） … 英文で直接引く表
訳は EUC-JP にする。表せない字があれば止まる"""
import sys, os, glob, struct
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from agi_extract import unesc

def read_tsv(path):
    rows = []
    for ln, l in enumerate(open(path, encoding='utf-8'), 1):
        l = l.rstrip('\n')
        if not l or l.startswith('#'):
            continue
        p = l.split('\t')
        if len(p) < 2:
            continue
        rows.append((ln, p))
    return rows

def ja_files(d):
    fs = sorted(glob.glob(os.path.join(d, '*.tsv')))
    return [f for f in fs if not os.path.basename(f).startswith('fix')] + \
           [f for f in fs if os.path.basename(f).startswith('fix')]

SJIS_GAMES = ('kq4', 'kq5', 'kq6')
ENC = 'euc_jp'

def HANKANA(b):
    i = 0
    while i < len(b):
        c = b[i]
        if (0x81 <= c <= 0x9F) or (0xE0 <= c <= 0xEF):
            i += 2; continue
        if 0xA1 <= c <= 0xDF:
            return True
        i += 1
    return False

PADDED = set()   # 英文と同じ桁に収める必要がある文（メニュー・品物名）

def load_pairs(game):
    tdir = os.path.join(WORK, 'translation', game)
    en = {}
    for _, p in read_tsv(os.path.join(tdir, 'en_all.tsv')):
        en[p[0]] = unesc(p[1])
    ja = {}
    for f in ja_files(os.path.join(tdir, 'ja')):
        for ln, p in read_tsv(f):
            if p[0] not in en:
                print('unknown id', p[0], f, ln); continue
            ja[p[0]] = unesc(p[1])
            if os.path.basename(f) == 'menu.tsv' or p[0].startswith('O'):
                PADDED.add(en[p[0]])
    pairs = {}
    order = []
    for i in en:
        if i in ja and ja[i] != '':
            k = en[i]
            if k not in pairs:
                order.append(k)
            pairs.setdefault(k, ja[i])
    # 英文で直接引く表
    for name in ('sys_agi.tsv',):
        f = os.path.join(WORK, 'translation', 'common', name)
        if os.path.exists(f) and game in ('kq1', 'kq2', 'kq3'):
            for _, p in read_tsv(f):
                k = unesc(p[0])
                if k not in pairs:
                    order.append(k)
                pairs[k] = unesc(p[1])
    extra = os.path.join(tdir, 'direct.tsv')
    if os.path.exists(extra):
        for _, p in read_tsv(extra):
            k = unesc(p[0])
            if k not in pairs:
                order.append(k)
            pairs[k] = unesc(p[1])
    return [(k, pairs[k]) for k in order], len(en), len(ja)

def cells(s):
    """画面の桁数（全角も半角も 1 桁）"""
    return len(s)

def expand_pad(k, v):
    if v.startswith('{c}'):
        v = v[3:]
        n = cells(k) - cells(v)
        if n > 0:
            v = ' ' * (n // 2) + v + ' ' * (n - n // 2)
        return v
    if '{pad}' in v:
        n = cells(k) - cells(v.replace('{pad}', ''))
        v = v.replace('{pad}', ' ' * max(1, n))
    return v

def build(game, out):
    global ENC
    ENC = "shift_jis" if game in SJIS_GAMES else "euc_jp"
    pairs, nen, nja = load_pairs(game)
    # 声の字幕（build_subs.py の出力）。鍵は「\x01A番号」、訳は頁を \x1e、時刻と文を \x1f で区切る
    sp = os.path.join(WORK, 'translation', game, 'subs.tsv')
    nsub = 0
    if os.path.exists(sp):
        for l in open(sp, encoding='utf-8'):
            p = l.rstrip('\n').split('\t')
            if len(p) < 3:
                continue
            pages = [p[i] + '\x1f' + p[i + 1].replace('\\n', '\n') for i in range(1, len(p) - 1, 2)]
            pairs.append(('\x01' + p[0], '\x1e'.join(pages)))
            nsub += 1
        print('subtitles', nsub)
    body = bytearray()
    bad = 0
    for k, v in pairs:
        v = expand_pad(k, v)
        if '{pad}' not in v and cells(v) > cells(k) and k in PADDED:
            print('桁あふれ', repr(k), repr(v)); bad += 1

        kb = k.encode('latin-1')
        try:
            vb = bytes([0xFF]).join(x.encode(ENC) for x in v.split(chr(0xFF)))   # 0xFF はそのまま（空白扱い）
        except UnicodeEncodeError as ex:
            print('EUC にできない字:', repr(v[ex.start:ex.end]), '|', v[:40]); bad += 1; continue
        if (ENC == "euc_jp" and (bytes([0x8E]) in vb or bytes([0x8F]) in vb)) or (ENC == "shift_jis" and HANKANA(vb)):
            print('半角カナか補助漢字がある:', v[:40]); bad += 1; continue
        body += struct.pack('<HH', len(kb), len(vb)) + kb + b'\0' + vb + b'\0'
    if bad:
        sys.exit(1)
    open(out, 'wb').write(b'KQJD' + struct.pack('<I', len(pairs)) + body)
    print('%s: %d/%d ids translated, %d entries -> %s' % (game, nja, nen, len(pairs), out))

if __name__ == '__main__':
    g = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(WORK, 'data', g + '.dat')
    build(g, out)
