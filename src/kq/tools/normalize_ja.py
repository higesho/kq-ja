"""訳の表記をそろえる（全作の translation/kqN/ja/*.tsv と direct.tsv を書き換える）
- 作品名は「キングズ・クエスト」＋半角数字
- 「セーブする／セーブした」は「保存する／保存した」（「セーブデータ」はそのまま）"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TR = os.path.join(os.path.dirname(HERE), 'translation')
Z2H = str.maketrans('０１２３４５６７８９', '0123456789')


def norm(t):
    t = re.sub(r'キング[スズ]・?クエスト([０-９]?)', lambda m: 'キングズ・クエスト' + m.group(1).translate(Z2H), t)
    t = t.replace('セーブする', '保存する').replace('セーブした', '保存した').replace('セーブゲーム', 'セーブデータ')
    return t


sys.stdout.reconfigure(encoding='utf-8')
n = 0
for f in glob.glob(os.path.join(TR, 'kq*', 'ja', '*.tsv')) + glob.glob(os.path.join(TR, 'kq*', 'direct.tsv')):
    src = open(f, encoding='utf-8').read()
    lines = src.split('\n')
    out = []
    for l in lines:
        if '\t' in l and not l.startswith('#'):
            i, t = l.split('\t', 1)
            # direct.tsv は「英文<TAB>訳」なので英文側は触らない
            l = i + '\t' + norm(t)
        out.append(l)
    dst = '\n'.join(out)
    if dst != src:
        open(f, 'w', encoding='utf-8', newline='\n').write(dst)
        n += 1
        print('changed', os.path.relpath(f, TR))
print(n, 'files')
