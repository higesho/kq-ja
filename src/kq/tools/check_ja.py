"""訳の検査
使い方: python check_ja.py <game> [組の名前 kq1_01 など]
- 組（batches）の id がすべて訳されているか、余分な id がないか
- % の記号（%w1 %v3 %m25 %s2 %g4 %0）が原文と同じか
- \\n の数が原文と同じか（違えば注意）
- EUC-JP にできるか
- 英字が混ざっていないか（キー名などは許す）
- 用語集の語が原文にあるのに、訳に用語集の訳がない（注意）"""
import sys, os, re, glob
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)

ALLOW = {'ENTER', 'ESC', 'TAB', 'Tab', 'Enter', 'Esc', 'Ctrl', 'Alt', 'HELP', 'ScummVM', 'F1', 'F2', 'F3', 'F4', 'F5',
         'F6', 'F7', 'F8', 'F9', 'F10', 'SIERRA', 'Sierra', 'On', 'Line', 'Inc', 'c', 'J', 'R', 'Z', 'IBM', 'PC',
         'BACKSPACE', 'SPACE', 'RETURN', 'Shift', 'KQ', 'QUEST', 'KING', 'S', 'II', 'III', 'IV', 'V', 'VI', 'VII'}

def read(path):
    d = {}
    order = []
    for ln, l in enumerate(open(path, encoding='utf-8'), 1):
        l = l.rstrip('\n')
        if not l or l.startswith('#'):
            continue
        p = l.split('\t')
        if len(p) != 2:
            print('%s:%d 列の数が %d' % (os.path.basename(path), ln, len(p)))
            continue
        d[p[0]] = p[1]; order.append(p[0])
    return d, order

def glossary():
    g = []
    for l in open(os.path.join(WORK, 'translation', 'common', 'glossary.tsv'), encoding='utf-8'):
        if l.startswith('#') or not l.strip():
            continue
        p = l.rstrip('\n').split('\t')
        if len(p) >= 2 and len(p[0]) > 3:
            g.append((p[0], p[1].split('（')[0]))
    g.sort(key=lambda x: -len(x[0]))
    return g

CODE = re.compile(r'%[a-z]?\d+|%[a-z]')

def check(game, name, gl, out):
    b = os.path.join(WORK, 'translation', game, 'batches', name + '.tsv')
    j = os.path.join(WORK, 'translation', game, 'ja', name + '.tsv')
    en, eo = read(b)
    if not os.path.exists(j):
        out.append('%s: 訳がない' % name); return
    ja, jo = read(j)
    for i in eo:
        if i not in ja:
            out.append('%s %s: 訳が欠けている' % (name, i)); continue
        e, t = en[i], ja[i]
        if sorted(CODE.findall(e)) != sorted(CODE.findall(t)):
            out.append('%s %s: 記号が違う %s / %s' % (name, i, CODE.findall(e), CODE.findall(t)))
        if e.count('\\n') != t.count('\\n'):
            out.append('%s %s: 注意 改行の数 %d→%d' % (name, i, e.count('\\n'), t.count('\\n')))
        try:
            t.replace('\\n', '\n').encode('euc_jp')
        except UnicodeEncodeError as ex:
            out.append('%s %s: EUC にできない字 %r' % (name, i, t[ex.start:ex.end]))
        tt = CODE.sub('', t.replace('\\n', ' '))
        for w in re.findall('[A-Za-z]+', tt):
            if w not in ALLOW and w.upper() not in ALLOW:
                out.append('%s %s: 英字 %r | %s' % (name, i, w, t[:50])); break
        if '～' in t:
            out.append('%s %s: ～ がある' % (name, i))
        for k, v in gl:
            if re.search(r'\b' + re.escape(k) + r'\b', e, re.I) and v not in t:
                out.append('%s %s: 用語 %s→%s がない | %s' % (name, i, k, v, t[:40]))
                break
    for i in jo:
        if i not in en:
            out.append('%s %s: 余分な id' % (name, i))

if __name__ == '__main__':
    game = sys.argv[1]
    gl = glossary()
    names = sys.argv[2:] or sorted(os.path.splitext(os.path.basename(p))[0]
                                   for p in glob.glob(os.path.join(WORK, 'translation', game, 'batches', '*.tsv')))
    out = []
    for n in names:
        check(game, n, gl, out)
    for l in out:
        print(l)
    hard = [l for l in out if '注意' not in l and '用語' not in l]
    print('---', len(out), '件（うち要修正', len(hard), '件）')
