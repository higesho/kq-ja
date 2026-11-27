"""訳す文を重複なしで組に分ける
使い方: python make_batches.py <game> <組の数>
出力: translation/<game>/batches/<game>_NN.tsv（id<TAB>英文）
訳さないもの: translation/<game>/skip.txt の id の頭（1 行 1 つ, 例 L098.）と、英字を含まない文"""
import sys, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)

def main(game, n):
    tdir = os.path.join(WORK, 'translation', game)
    skip = []
    sp = os.path.join(tdir, 'skip.txt')
    if os.path.exists(sp):
        skip = [l.strip() for l in open(sp, encoding='utf-8') if l.strip() and not l.startswith('#')]
    seen = set(); rows = []
    for l in open(os.path.join(tdir, 'en_all.tsv'), encoding='utf-8'):
        i, t = l.rstrip('\n').split('\t', 1)
        if any(i == s or (s.endswith('.') and i.startswith(s)) for s in skip):
            continue
        if not re.search('[A-Za-z]{2}', t):
            continue
        if t in seen:
            continue
        seen.add(t); rows.append((i, t))
    bd = os.path.join(tdir, 'batches')
    os.makedirs(bd, exist_ok=True)
    total = sum(len(t) for _, t in rows)
    per = total / n
    k = 1; acc = 0; cur = []
    def flush(k, cur):
        with open(os.path.join(bd, '%s_%02d.tsv' % (game, k)), 'w', encoding='utf-8', newline='\n') as f:
            for i, t in cur:
                f.write(i + '\t' + t + '\n')
    for i, t in rows:
        cur.append((i, t)); acc += len(t)
        if acc >= per * k and k < n:
            flush(k, cur); k += 1; cur = []
    if cur:
        flush(k, cur)
    print(len(rows), 'strings', total, 'chars ->', k, 'batches')

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2]))
