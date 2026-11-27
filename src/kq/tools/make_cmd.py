"""命令の選択式の表を作る（AGI: KQ1〜3）
  python make_cmd.py en <game>    … translation/<game>/cmd/cmd_en.tsv（訳す元）を作る
  python make_cmd.py build <game> … cmd_en.tsv と cmd_ja.tsv から data/<game>_cmd.txt（EUC-JP）を作る

cmd_en.tsv: 語番号（空白区切り）<TAB>打つ英語<TAB>使う部屋（参考）<TAB>同じ組の語（参考）
cmd_ja.tsv: 語番号<TAB>動詞<TAB>物（空なら動詞だけ）   … 動詞が空の行は選択肢に出さない
quiz.tsv:   語番号<TAB>動詞<TAB>物<TAB>選択肢1|選択肢2|…  … 答えを選ばせる問い（その語番号の並びの代わりに出す）
secret.txt: 選択肢に出さない語番号（1 行 1 つ、# 以降は注）"""
import sys, os
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from agi_said import words, said_list, logic_code
from agi_extract import readdir

GDIR = {'kq1': 'Kings Quest', 'kq2': 'Kings Quest 2', 'kq3': 'Kings Quest 3'}
ROOT = os.path.dirname(WORK)
ROOT = os.path.dirname(ROOT)   # L:\Games\GOG\TocaRaceDriver3

# 打つ英語に使いたい語（組の中にあればこれを使う）
PREFER = ['look', 'get', 'open', 'close', 'talk', 'give', 'eat', 'drink', 'climb', 'read', 'push', 'pull',
          'kill', 'use', 'put', 'wear', 'throw', 'swim', 'jump', 'duck', 'enter', 'leave', 'go', 'show',
          'play', 'say', 'pick', 'take', 'catch', 'cut', 'fill', 'drop', 'dig', 'pray', 'knock', 'unlock',
          'kiss', 'feed', 'search', 'move', 'listen', 'ride', 'sit', 'stand', 'sleep', 'smell', 'bow',
          'man', 'castle', 'flower', 'tree', 'door', 'rock', 'water', 'room', 'bridge', 'moat']


def gdir(game):
    return os.path.join(ROOT, GDIR[game])


FREQ = {}


def load_freq(game):
    import re
    FREQ.clear()
    p = os.path.join(WORK, 'translation', game, 'en_all.tsv')
    for l in open(p, encoding='utf-8'):
        for w in re.findall(r"[a-z]+(?: [a-z]+)?", l.lower()):
            FREQ[w] = FREQ.get(w, 0) + 1
            for x in w.split():
                FREQ[x] = FREQ.get(x, 0) + 1


def best_word(ws):
    for p in PREFER:
        if p in ws:
            return p
    return max(ws, key=lambda w: (FREQ.get(w, 0), -len(w)))


def gen_en(game):
    g = gdir(game)
    load_freq(game)
    groups = words(g)
    ent = readdir(os.path.join(g, 'LOGDIR'))
    seqs = {}
    order = []
    for n in range(len(ent)):
        c = logic_code(g, n)
        if c is None:
            continue
        for ws in said_list(c):
            if ws not in seqs:
                seqs[ws] = set(); order.append(ws)
            seqs[ws].add(n)
    out = os.path.join(WORK, 'translation', game, 'cmd')
    os.makedirs(out, exist_ok=True)
    rows = []
    for ws in order:
        if 1 in ws or 9999 in ws or 0 in ws:
            continue          # 何でもよい語を含む並びは出さない
        if any(w not in groups for w in ws):
            continue
        eng = ' '.join(best_word(groups[w]) for w in ws)
        ref = ' / '.join(','.join(groups[w][:4]) for w in ws)
        rows.append('%s\t%s\t%s\t%s' % (' '.join(map(str, ws)), eng, ','.join(map(str, sorted(seqs[ws])[:6])), ref))
    p = os.path.join(out, 'cmd_en.tsv')
    open(p, 'w', encoding='utf-8', newline='\n').write('# 語番号\t打つ英語\t使う LOGIC\t組の語\n' + '\n'.join(rows) + '\n')
    print(p, len(rows))


def read_tsv(p):
    r = []
    if not os.path.exists(p):
        return r
    for l in open(p, encoding='utf-8'):
        l = l.rstrip('\n')
        if not l or l.startswith('#'):
            continue
        r.append(l.split('\t'))
    return r


def build(game):
    d = os.path.join(WORK, 'translation', game, 'cmd')
    en = {r[0]: r[1] for r in read_tsv(os.path.join(d, 'cmd_en.tsv'))}
    ja = {r[0]: r for r in read_tsv(os.path.join(d, 'cmd_ja.tsv'))}
    secret = set()
    sp = os.path.join(d, 'secret.txt')
    if os.path.exists(sp):
        for l in open(sp, encoding='utf-8'):
            l = l.split('#')[0].strip()
            if l:
                secret.add(int(l))
    # known.tsv: 語番号<TAB>この英文を一度見たら出す
    ktext, need = [], {}
    for r in read_tsv(os.path.join(d, 'known.tsv')):
        if r[1] not in ktext:
            ktext.append(r[1])
        need[r[0]] = str(ktext.index(r[1]))
    lines = []
    # 動詞の並び順: cmd_ja.tsv に最初に出た順。見る・取るを先に
    for k, e in en.items():
        if k not in ja:
            continue
        r = ja[k] + ['', '']
        verb, obj = r[1].strip(), r[2].strip()
        if not verb:
            continue
        if secret & set(int(x) for x in k.split()):
            continue
        lines.append(('P', k, verb, obj, e, need.get(k, '')))
    for r in read_tsv(os.path.join(d, 'quiz.tsv')):
        lines.append(('Q', r[0], r[1], r[2], r[3], need.get(r[0], '')))
    verbs = []
    for l in lines:
        if l[2] not in verbs:
            verbs.append(l[2])
    first = ['見る', '調べる', '取る', '話す', '使う', '渡す', '開ける']
    rank = {v: (first.index(v) if v in first else 100 + verbs.index(v)) for v in verbs}
    lines.sort(key=lambda l: (rank[l[2]], l[3] != 'あたり'))
    out = os.path.join(WORK, 'data', game + '_cmd.txt')
    with open(out, 'wb') as f:
        for t in ktext:
            f.write(('K\t' + t + '\n').encode('latin-1'))
        # rooms.tsv: 部屋,部屋…<TAB>語番号<TAB>元の呼び方<TAB>この部屋の呼び方<TAB>打つ英語
        for r in read_tsv(os.path.join(d, 'rooms.tsv')):
            f.write(('R\t' + '\t'.join((r + [''] * 5)[:5]) + '\n').encode('euc_jp'))
        for l in lines:
            f.write(('\t'.join(l) + '\n').encode('euc_jp'))
    print(out, len(lines), 'lines,', len(verbs), 'verbs')


if __name__ == '__main__':
    {'en': gen_en, 'build': build}[sys.argv[1]](sys.argv[2])
