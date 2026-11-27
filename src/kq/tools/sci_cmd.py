"""SCI0（KQ4）の命令の選択式の表を作る
  python sci_cmd.py en <game>     … translation/<game>/cmd/cmd_en.tsv（訳す元）を作る
  python sci_cmd.py build <game>  … cmd_en.tsv と cmd_ja.tsv から data/<game>_cmd.txt（EUC-JP）を作る

said の型（tools/sci_said.py）を、打てる英文に開く。
  - '>' で終わる型は、同じスクリプトの中でその後に確かめる型（子）とつなぐ
  - 子のない「give>」「show>」などは、持ち物の型（スクリプト 0 で直接は呼ばれない型）とつなぐ
  - ',' と '(…)' は別々の命令に、'|' の語の組は一番ふつうの語に、'[…]' は省く
  - '*'（どの語でも）が要る型は出さない
cmd_en.tsv: 番号<TAB>スクリプト<TAB>打つ英語<TAB>持ち物の語（見た後だけ出す）<TAB>元の型（参考）
cmd_src.tsv: 訳す元（英文ごとに 1 行）
cmd_ja.tsv: 打つ英語<TAB>動詞<TAB>物（動詞が空の行は出さない）"""
import os
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import sciresource as sr
import sci_said as ss

GDIR = {'kq4': os.environ.get('KQ4_DIR') or os.path.join(os.path.dirname(os.path.dirname(WORK)), 'Kings Quest 4')}

PREFER = ['look', 'get', 'take', 'open', 'close', 'talk', 'give', 'show', 'eat', 'drink', 'climb', 'read', 'push',
          'pull', 'kill', 'use', 'put', 'wear', 'throw', 'swim', 'jump', 'enter', 'leave', 'go', 'play', 'say',
          'pick', 'catch', 'cut', 'fill', 'drop', 'dig', 'knock', 'unlock', 'kiss', 'feed', 'search', 'move',
          'listen', 'ride', 'sit', 'stand', 'sleep', 'smell', 'wake', 'help', 'light', 'blow', 'rub', 'wish',
          'in', 'on', 'under', 'off', 'up', 'down', 'around', 'out', 'behind', 'through', 'over']
# 子のない「X>」のうち、持ち物とつなぐ動詞
ITEMVERBS = {'give', 'show', 'use', 'throw', 'put', 'drop', 'return', 'offer'}
GLOBAL_STOP = {'in', 'on', 'off', 'up', 'down', 'me', 'through', 'to', 'at', 'with', 'around', 'out', 'into', 'over', 'under'}
# 間接目的語の前に置く語（型に前置詞がないとき）
PREP2 = {'give': 'to', 'show': 'to', 'throw': 'at', 'put': 'on', 'feed': 'to', 'tie': 'to', 'play': 'for'}


def vocab_full(g):
    """組番号 → [語]、組番号 → 品詞の旗"""
    d = g.read(6, 0)
    groups, cls = {}, {}
    p = 52
    word = b''
    while p < len(d):
        keep = d[p]; p += 1
        w = bytearray(word[:keep])
        while True:
            c = d[p]; p += 1
            w.append(c & 0x7F)
            if c & 0x80:
                break
        word = bytes(w)
        info = (d[p] << 16) | (d[p + 1] << 8) | d[p + 2]; p += 3
        grp = info & 0xFFF
        groups.setdefault(grp, []).append(word.decode('latin-1'))
        cls[grp] = cls.get(grp, 0) | (info >> 12)
    return groups, cls


CLS = {}
ANY, NONE = 4095, 4094     # "*"（どの語でも）と "!*"（語なし）


def split_top(toks, sep):
    """深さ 0 の sep で切る（括弧の中は切らない）"""
    out, cur, dep = [], [], 0
    for t in toks:
        if t in ('(', '['):
            dep += 1
        elif t in (')', ']'):
            dep -= 1
        if t == sep and dep == 0:
            out.append(cur); cur = []
        else:
            cur.append(t)
    out.append(cur)
    return out


def alt_list(toks):
    """',' で分けた候補を開く。'examine<in,on' の 'on' のように前置詞・副詞だけの候補は、前の語の修飾語の候補にする"""
    alts, prev = [], None
    for a in split_top(toks, ','):
        if prev and a and isinstance(a[0], int) and CLS.get(a[0], 0) & 0x50 and not CLS.get(a[0], 0) & 0x900                 and '<' in prev:
            a = prev[:prev.index('<')] + ['<'] + a
        else:
            prev = a
        alts += expand_alt(a)
    return alts


def expand_alt(toks):
    """'/' を含まない並びを、括弧を開いた語と '<' の並びの候補に"""
    res = [[]]
    i = 0
    while i < len(toks):
        t = toks[i]
        if t == '[':
            dep = 1; i += 1
            while dep:
                if toks[i] == '[': dep += 1
                elif toks[i] == ']': dep -= 1
                i += 1
            continue
        if t == '(':
            dep = 1; j = i + 1
            while dep:
                if toks[j] == '(': dep += 1
                elif toks[j] == ')': dep -= 1
                j += 1
            inner = alt_list(toks[i + 1:j - 1])
            res = [r + x for r in res for x in inner]
            i = j
            continue
        res = [r + [t] for r in res]
        i += 1
    return res


def expand(toks):
    """型 → [部分0, 部分1, 部分2] の候補（各部分は語と '<' の並び）"""
    if any(t in ('&', '#') for t in toks):
        return []
    if toks and toks[-1] == '>':
        toks = toks[:-1]
    parts = split_top(toks, '/')
    choices = []
    for p in parts:
        choices.append(alt_list(p))
    res = [[]]
    for alts in choices:
        res = [r + [a] for r in res for a in alts]
    return res


def merge(a, b):
    n = max(len(a), len(b))
    a = a + [[]] * (n - len(a)); b = b + [[]] * (n - len(b))
    return [x + y for x, y in zip(a, b)]


class Eng:
    def __init__(self, groups, cls):
        self.g, self.c = groups, cls

    def word(self, grp):
        ws = self.g.get(grp, [])
        for p in PREFER:
            if p in ws:
                return p
        ws = [w for w in ws if ' ' not in w] or ws
        return min(ws, key=lambda w: (len(w), w)) if ws else None

    def sentence(self, parts):
        """英文と、使った名詞の組番号。出せないときは None"""
        words, nouns = [], []
        if not parts or not parts[0]:
            return None
        for k, part in enumerate(parts[:3]):
            heads, mods, mod = [], [], False
            for t in part:
                if t == '<':
                    mod = True; continue
                if t in (ANY,):
                    return None
                if t == NONE:
                    mod = False; continue
                w = self.word(t)
                if w is None:
                    return None
                (mods if mod else heads).append((t, w))
                mod = False
            if k == 0:
                if not heads:
                    return None
                words += [w for _, w in heads] + [w for _, w in mods]
            else:
                if not heads and not mods:
                    continue
                if k == 2:
                    preps = [w for t, w in mods if self.c.get(t, 0) & 0x10 and not self.c.get(t, 0) & 0x100]
                    if not preps:
                        words.append(PREP2.get(words[0], 'with'))
                adj = [w for t, w in mods]
                words += adj + [w for _, w in heads]
                nouns += [t for t, _ in heads]
        return ' '.join(words), nouns


def tokens(spec):
    return ['<' if t == '<' else t for t in ss.tokens(spec)]


def gen_en(game):
    g = sr.Game(GDIR[game])
    groups, cls = vocab_full(g)
    CLS.update(cls)
    E = Eng(groups, cls)
    # 持ち物の型（スクリプト 0 で直接は呼ばれない型）
    d0 = g.read(2, 0)
    used0 = {c[1] for c in ss.said_calls(d0)}
    items = [s for o, s in ss.said_specs(d0) if o not in used0 and s and s[0] == 0xF2]
    item_groups = set()
    for s in items:
        for t in ss.tokens(s):
            if isinstance(t, int):
                item_groups.add(t)
    rows, seen = [], set()

    def emit(n, chain, from_items):
        alts = [[]]
        for sp in chain:
            alts = [merge(a, b) for a in alts for b in expand(tokens(sp))]
        for parts in alts:
            r = E.sentence(parts)
            if not r:
                continue
            eng, nouns = r
            key = (n, eng)
            if key in seen:
                continue
            seen.add(key)
            need = ''
            hit = [t for t in nouns if t in item_groups]
            if hit and (n == 0 or n >= 500 or from_items):
                need = E.word(hit[0])
            ref = ' + '.join(ss.text(sp, groups) for sp in chain)
            rows.append((n, eng, need, ref))

    for n in g.numbers(2):
        d = g.read(2, n)
        if not ss.said_specs(d):
            continue
        top, kids = ss.tree(d)

        def walk(o, chain):
            sp = ss.spec_at(d, o)
            chain = chain + [sp]
            if sp and sp[-1] == 0xF9:
                ks = kids.get(o, [])
                if ks:
                    for k in ks:
                        walk(k, chain)
                elif any(w in ITEMVERBS for t in ss.tokens(sp) if isinstance(t, int) for w in groups.get(t, [])):
                    for it in items:
                        emit(n, chain + [it], True)
                else:
                    emit(n, chain, False)
            else:
                emit(n, chain, False)
        for t in top:
            walk(t, [])
    out = os.path.join(WORK, 'translation', game, 'cmd')
    os.makedirs(out, exist_ok=True)
    p = os.path.join(out, 'cmd_en.tsv')
    with open(p, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# 番号\tスクリプト\t打つ英語\t持ち物の語\t元の型\n')
        for i, (n, eng, need, ref) in enumerate(rows):
            f.write('%d\t%d\t%s\t%s\t%s\n' % (i + 1, n, eng, need, ref))
    # 訳す元: 英文ごとに 1 行（スクリプトと元の型は参考）
    q = os.path.join(out, 'cmd_src.tsv')
    done = {}
    for n, eng, need, ref in rows:
        if eng not in done:
            done[eng] = (n, ref)
    with open(q, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# 打つ英語\t使うスクリプト（例）\t元の型（参考）\n')
        for eng, (n, ref) in done.items():
            f.write('%s\t%d\t%s\n' % (eng, n, ref))
    print(p, len(rows), 'rows,', len(done), 'distinct ->', q)


def read_tsv(p):
    r = []
    if not os.path.exists(p):
        return r
    for l in open(p, encoding='utf-8'):
        l = l.rstrip('\n')
        if l and not l.startswith('#'):
            r.append(l.split('\t'))
    return r


def build(game):
    d = os.path.join(WORK, 'translation', game, 'cmd')
    en = read_tsv(os.path.join(d, 'cmd_en.tsv'))
    ja = {r[0]: r for r in read_tsv(os.path.join(d, 'cmd_ja.tsv'))}     # 打つ英語 → 動詞・物
    ktext = []
    lines = []
    for r in en:
        idx, scr, eng, need = r[0], r[1], r[2], r[3]
        j = ja.get(eng, [eng, '', '']) + ['', '']
        verb, obj = j[1].strip(), j[2].strip()
        if not verb:
            continue
        k = ''
        if not need and scr == '0':
            # 全体のスクリプトの命令はいつでも確かめられているので、物の語を一度見てから出す
            ws = [w for w in eng.split()[1:] if w not in GLOBAL_STOP]
            if ws:
                need = ws[-1]
        if need:
            if need not in ktext:
                ktext.append(need)
            k = str(ktext.index(need))
        lines.append(('S', scr, verb, obj, eng, k))
    if os.path.exists(os.path.join(d, 'quiz.tsv')):
        for r in read_tsv(os.path.join(d, 'quiz.tsv')):      # 番号<TAB>スクリプト<TAB>動詞<TAB>物<TAB>選択肢|…
            lines.append(('T', r[1], r[2], r[3], r[4], ''))
    protect = []
    if os.path.exists(os.path.join(d, 'protect.tsv')):    # 始めの問い（スクリプト 701）
        protect = read_tsv(os.path.join(d, 'protect.tsv'))
    verbs = []
    for l in lines:
        if l[2] not in verbs:
            verbs.append(l[2])
    first = ['見る', '調べる', '取る', '話す', '話しかける', '使う', '渡す', '開ける']
    rank = {v: (first.index(v) if v in first else 100 + verbs.index(v)) for v in verbs}
    lines.sort(key=lambda l: (rank[l[2]], l[3] != 'あたり'))
    out = os.path.join(WORK, 'data', game + '_cmd.txt')
    with open(out, 'wb') as f:
        for t in ktext:
            f.write(('K\t' + t + '\n').encode('latin-1'))
        for q in protect:
            f.write(('C\t701\t%s\t%s\n' % (q[0], q[1])).encode('latin-1'))
        for l in lines:
            f.write(('\t'.join(l) + '\n').encode('euc_jp'))
    print(out, len(lines), 'lines,', len(verbs), 'verbs,', len(ktext), 'item words')


if __name__ == '__main__':
    {'en': gen_en, 'build': build}[sys.argv[1]](sys.argv[2])
