"""KQ4 の始めの問い（説明書の語を答える）の答えを決め、選択肢の表を作る
  python kq4_protect.py  … translation/kq4/cmd/protect.tsv（問いの英文<TAB>選択肢|…）を作る
スクリプト 701 は問いごとに「答えの字を大文字にした文字コードの合計」を持っている（answer_sums）。
説明書 24 ページの表（manual_words.txt）から、問いの文のページ・段落・語の位置で答えを引き、合計で確かめる。"""
import os
import random
import re
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import sciresource as sr
import sci_said as ss

GAME = os.environ.get('KQ4_DIR') or os.path.join(os.path.dirname(os.path.dirname(WORK)), 'Kings Quest 4')
D = os.path.join(WORK, 'translation', 'kq4', 'cmd')
ORD = {w: i + 1 for i, w in enumerate('first second third fourth fifth sixth seventh eighth ninth tenth'.split())}
# 表にない問い（本文で確かめた語。ヒントの節は GOG の説明書にないので、合計が合う語）
EXTRA = {('3', '3pp', '7w'): 'HUMANKIND', ('6', '1pp', '5w'): 'BEAUTIFUL', ('T1', '-', 'lastw'): 'KEYPAD'}


def total(w):
    return sum(ord(c) & 95 for c in w)


def answer_sums():
    """問いの番号（1〜）→ 合計。スクリプト 701 の「ldi 番号 / eq / bnt / ldi 合計 / sal 2」の並びから"""
    d = sr.Game(GAME).read(2, 701)
    ins = []
    p = 0
    import struct
    while p + 4 <= len(d):
        t, sz = struct.unpack('<HH', d[p:p + 4])
        if t == 0:
            break
        if t == 2:
            ins += list(ss.decode(d, p + 4, p + sz))
        p += sz
    res = {}
    for i in range(len(ins) - 4):
        a, b, c, e, f = ins[i:i + 5]
        if a[1] == 0x1a and b[1] == 0x0d and c[1] == 0x18 and e[1] == 0x1a and f[1] == 0x51 and f[2] == [2]:
            res[a[2][0]] = e[2][0]
    return res


def key_of(q):
    """問いの英文 → (ページ or OV or T<n>, 段落, 語)"""
    ql = q.lower()
    m = re.search(r'tip #(\d)', ql)
    if 'verb list' in ql:
        return ('T6', 'verb', 'lastB')
    if m:
        page = 'T' + m.group(1)
    elif 'overview' in ql:
        page = 'OV'
    else:
        page = re.search(r'page (\d)', ql).group(1)
    pm = re.search(r'(\w+) (?:paragraph|sentence)', ql)
    para = '%dpp' % ORD[pm.group(1)] if pm else '-'
    if 'last word of the first sentence' in ql:
        return (page, '1pp', 'lwsen')
    if re.search(r'last word', ql):
        word = 'lastw'
    else:
        word = '%dw' % ORD[re.search(r'what is the (\w+) word', ql).group(1)]
    return (page, para, word)


def main():
    table = {}
    for l in open(os.path.join(D, 'manual_words.txt'), encoding='utf-8'):
        if l.strip() and not l.startswith('#'):
            a = l.split()
            table[(a[0], a[1], a[2])] = a[3]
    table.update(EXTRA)
    qs = [l.rstrip('\n').split('\t', 1)[1] for l in open(os.path.join(WORK, 'translation', 'kq4', 'en_all.tsv'), encoding='utf-8')
          if l.startswith('S701.')]
    sums = answer_sums()
    pool = sorted(set(table.values()))
    rnd = random.Random(4)
    out, bad = [], 0
    for n in sorted(sums):
        q = qs[n - 1]
        k = key_of(q)
        w = table.get(k)
        if w is None and k[1] != '-':
            w = table.get((k[0], '-', k[2]))       # ヒントは段落の欄がないことがある
        if w is None and k[0].startswith('T'):
            w = next((v for kk, v in table.items() if kk[0] == k[0] and kk[2] == k[2]), None)
        if not w or total(w) != sums[n]:
            bad += 1
            print('NG', n, k, w, sums[n], q)
            continue
        fakes = [x for x in pool if total(x) != sums[n]]
        rnd.shuffle(fakes)
        ch = fakes[:4] + [w]
        rnd.shuffle(ch)
        out.append((q, ch))
    with open(os.path.join(D, 'protect.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# 問いの英文\t選択肢（| 区切り、合計が合うのは 1 つだけ）\n')
        for q, ch in out:
            f.write('%s\t%s\n' % (q, '|'.join(ch)))
    print(len(out), 'questions,', bad, 'NG')


if __name__ == '__main__':
    main()
