"""SCI のゲームから文章を抜き出す: TEXT リソースの全行と、スクリプトの文字列（識別子らしいものは除く）
使い方: python sci_extract.py <ゲームフォルダ> <出力tsv>
id: T<リソース>.<行> / S<スクリプト>.<番号> / M<メッセージ>... （SCI1.1 は msg_extract で別に）"""
import sys, os, re, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sciresource as sr
from agi_extract import esc

IDENT = re.compile(r'^([a-z][A-Za-z0-9_]*|[A-Z][a-z]+[A-Z0-9][A-Za-z0-9_]*|[A-Z]+[0-9]*|[A-Za-z]+\d+)$')

def script_strings(d, sci0=True):
    out = []
    p = 0
    while p + 4 <= len(d):
        t, sz = struct.unpack('<HH', d[p:p + 4])
        if t == 0 or sz < 4:
            break
        if t == 5:
            out += [x for x in d[p + 4:p + sz].split(b'\0') if x]
        p += sz
    return out

def is_text(s):
    if not re.search(rb'[A-Za-z]{2}', s):
        return False
    t = s.decode('latin-1')
    if ' ' not in t.strip() and IDENT.match(t.strip()):
        return False
    return True

def extract(gdir):
    g = sr.Game(gdir)
    rows = []
    for n in g.numbers(3):
        d = g.read(3, n)
        for i, s in enumerate(d.split(b'\0')):
            if s and re.search(rb'[A-Za-z]{2}', s):
                rows.append(('T%03d.%03d' % (n, i), s))
    if g.kind in ('sci0', 'sci1'):
        for n in g.numbers(2):
            try:
                d = g.read(2, n)
            except Exception as ex:
                print('script', n, ex); continue
            for i, s in enumerate(script_strings(d)):
                if is_text(s):
                    rows.append(('S%03d.%03d' % (n, i), s))
    return rows

if __name__ == '__main__':
    rows = extract(sys.argv[1])
    with open(sys.argv[2], 'w', encoding='utf-8', newline='\n') as f:
        for i, m in rows:
            f.write(i + '\t' + esc(m) + '\n')
    print(len(rows), 'rows', sum(len(m) for _, m in rows), 'bytes', len(set(m for _, m in rows)), 'unique')
