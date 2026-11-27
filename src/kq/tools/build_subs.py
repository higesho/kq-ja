"""声の字幕の頁を組む
使い方: python build_subs.py <game> [--en] [--audio <音の組（既定は game）>] [--prefix <A か S>]
      KQ6 のオープニング（サンプル音）は: python build_subs.py kq6 --audio kq6s --prefix S
入力: audio/<game>/transcript.jsonl（Whisper の区切りと時刻）
      translation/<game>/voice/ja/*.tsv（id<TAB>訳、id は A<番号5桁>）
      --en なら訳の代わりに英文を全角にして使う（表示の試験用）
出力: translation/<game>/subs.tsv（A番号<TAB>tick<TAB>文<TAB>tick<TAB>文…、文の改行は \\n）
頁: 1 行 36 字まで・2 行で 1 頁。行頭禁則あり。頁の出る時刻は話している間を字数で按分"""
import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
LINE = 36
LINES = 2
NOHEAD = set('、。，．・：；？！ー―…‥っゃゅょァィゥェォッャュョぁぃぅぇぉ）」』】〕〉》’”〜')
NOTAIL = set('（「『【〔〈《‘“')


def _enc_ok(c):
    try:
        c.encode('shift_jis')
        return True
    except UnicodeEncodeError:
        return c in '〜−'


def zen(s):
    import unicodedata
    # 欧文の字のアクセントだけ外す（仮名の濁点を落とさないよう、U+0250 未満の字だけ）
    s = ''.join((''.join(x for x in unicodedata.normalize('NFKD', c) if not unicodedata.combining(x)) if 0x80 <= ord(c) < 0x250 else c) for c in s)
    out = []
    for ch in s:
        o = ord(ch)
        if ch == ' ':
            out.append('　')
        elif 0x21 <= o <= 0x7e:
            out.append(chr(o + 0xFEE0))
        else:
            out.append(ch)
    out = [c if _enc_ok(c) else '？' for c in out]
    return ''.join(out).replace('＂', '”').replace('＇', '’').replace('～', '〜').replace('－', '−')


def wrap(t):
    """行の長さをそろえて折る。読点・句点の後で折れるならそこで。行頭禁則あり"""
    import math
    lines = []
    for para in t.split(chr(10)):
        rest = para.strip('　')
        while rest:
            if len(rest) <= LINE:
                lines.append(rest); break
            need = math.ceil(len(rest) / LINE)
            target = math.ceil(len(rest) / need)
            def hira(c):
                return 'ぁ' <= c <= 'ゟ'

            def pick(ok):
                b = None
                for k in range(min(LINE, len(rest) - 1), max(target - 8, 4), -1):
                    if ok(k) and rest[k] not in NOHEAD:
                        if b is None or abs(k - target) < abs(b - target):
                            b = k
                return b
            # 句読点の後 → 助詞の後で次が漢字・カナ → ひらがなから漢字・カナに変わる所 → 字数どおり
            best = pick(lambda k: rest[k - 1] in '、。！？」』）…')
            if best is None:
                best = pick(lambda k: rest[k - 1] in 'をにはがでとへもの' and not hira(rest[k]))
            if best is None:
                best = pick(lambda k: hira(rest[k - 1]) and not hira(rest[k]))
            k = best if best is not None else target
            while k < len(rest) and k < LINE and rest[k] in NOHEAD:
                k += 1
            while k > 1 and rest[k - 1] in NOTAIL:
                k -= 1
            lines.append(rest[:k]); rest = rest[k:].lstrip('　')
    return [l for l in lines if l]


def paginate(t):
    ls = wrap(t)
    # 短い最終行を作らないよう、行数から均等に割る
    pages = []
    for i in range(0, len(ls), LINES):
        pages.append(ls[i:i + LINES])
    return pages


def load_ja(game):
    d = {}
    for f in sorted(glob.glob(os.path.join(WORK, 'translation', game, 'voice', 'ja', '*.tsv'))):
        for l in open(f, encoding='utf-8'):
            l = l.rstrip('\n')
            if '\t' in l and not l.startswith('#'):
                i, t = l.split('\t', 1)
                d[i] = t.replace('\\n', '\n')
    return d


def norm_en(t):
    import re
    return re.sub(r'[^a-z0-9]+', ' ', t.lower().replace('\n', ' ')).strip()


def screen_texts(game):
    """画面に文字で出る英文（声と同じ文なら字幕は要らない）"""
    p = os.path.join(WORK, 'translation', game, 'en_all.tsv')
    out = []
    if os.path.exists(p):
        for l in open(p, encoding='utf-8'):
            if '	' in l:
                t = norm_en(l.split('	', 1)[1])
                if len(t) >= 12:
                    out.append(t)
    return out


def dup_of_screen(t, texts):
    import difflib
    n = norm_en(t)
    for s in texts:
        if abs(len(s) - len(n)) > max(8, len(n) // 4):
            continue
        if difflib.SequenceMatcher(None, n, s).ratio() > 0.85:
            return True
    return False


def main(game, use_en=False, audio=None, prefix='A'):
    ja = {} if use_en else load_ja(game)
    texts = screen_texts(game)
    out = []
    ndup = 0
    from voice_common import load_transcripts
    for k, r in sorted(load_transcripts(audio or game).items()):
        segs = r['segs']
        if not segs:
            continue
        key = prefix + k
        if prefix == 'A' and dup_of_screen(' '.join(s['t'] for s in segs), texts):  # S（オープニング）は画面に文字が出ない
            ndup += 1
            continue
        if use_en:
            text = zen(' '.join(s['t'] for s in segs))
        else:
            if key not in ja or not ja[key].strip() or ja[key].startswith('#SKIP'):
                continue
            text = zen(ja[key])
        pages = paginate(text)
        if not pages:
            continue
        s0, s1 = segs[0]['s'], segs[-1]['e']
        total = sum(len(''.join(p)) for p in pages)
        acc = 0
        row = [key]
        for i, p in enumerate(pages):
            t = 0 if i == 0 else int((s0 + (s1 - s0) * acc / total) * 60)
            row += [str(t), '\\n'.join(p)]
            acc += len(''.join(p))
        out.append('\t'.join(row))
    p = os.path.join(WORK, 'translation', game, 'subs.tsv')
    with open(p, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    print(game, len(out), 'subtitles ->', p, '(画面の文字と同じで省いた声', ndup, ')')


if __name__ == '__main__':
    a = sys.argv
    opt = lambda n, d: a[a.index(n) + 1] if n in a else d
    main(a[1], '--en' in a, opt('--audio', None), opt('--prefix', 'A'))
