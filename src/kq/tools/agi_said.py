"""AGI v2 の LOGIC から said() の命令（受け付ける言葉の並び）を抜き出す（検討用）
使い方: python agi_said.py <ゲームフォルダ> [部屋番号 ...]"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from agi_extract import readdir, readres

TEST_ARGS = {1: 2, 2: 2, 3: 2, 4: 2, 5: 2, 6: 2, 7: 1, 8: 1, 9: 1, 10: 2, 11: 5, 12: 1, 13: 0,
             15: 2, 16: 5, 17: 5, 18: 5}


def words(gdir):
    d = open(os.path.join(gdir, 'WORDS.TOK'), 'rb').read()
    p = (d[0] << 8) | d[1]
    groups = {}
    prev = b''
    while p < len(d) - 1:
        keep = d[p]; p += 1
        w = bytearray(prev[:keep])
        while True:
            c = d[p]; p += 1
            w.append((c ^ 0x7F) & 0x7F)
            if c & 0x80:
                break
        if p + 1 >= len(d):
            break
        g = (d[p] << 8) | d[p + 1]; p += 2
        prev = bytes(w)
        groups.setdefault(g, []).append(prev.decode('latin-1'))
    return groups


def said_list(code):
    """if の条件の中の said(…) を拾う。if は 0xFF で始まり 0xFF で終わる"""
    out = []
    i = 0
    while i < len(code):
        if code[i] != 0xFF:
            i += 1; continue
        j = i + 1; found = []; ok = False
        while j < len(code):
            c = code[j]
            if c == 0xFF:
                ok = True; break
            if c in (0xFC, 0xFD):
                j += 1; continue
            if c == 14:
                n = code[j + 1]
                ws = [code[j + 2 + k * 2] | (code[j + 3 + k * 2] << 8) for k in range(n)]
                found.append(tuple(ws)); j += 2 + n * 2; continue
            if c in TEST_ARGS:
                j += 1 + TEST_ARGS[c]; continue
            break
        if ok and found:
            out += found
        i = j + 1 if ok else i + 1
    return out


def logic_code(gdir, n):
    ent = readdir(os.path.join(gdir, 'LOGDIR'))
    if n >= len(ent) or ent[n] is None:
        return None
    res = readres(gdir, *ent[n])
    ln = res[0] | (res[1] << 8)
    return res[2:2 + ln]


def phrase(ws, groups):
    r = []
    for w in ws:
        if w == 1:
            r.append('<何か>')
        elif w == 9999:
            r.append('<以下何でも>')
        else:
            r.append(groups.get(w, ['?%d' % w])[0])
    return ' '.join(r)


if __name__ == '__main__':
    gdir = sys.argv[1]
    groups = words(gdir)
    rooms = [int(x) for x in sys.argv[2:]]
    ent = readdir(os.path.join(gdir, 'LOGDIR'))
    tot = {}
    for n in range(len(ent)):
        c = logic_code(gdir, n)
        if c is None:
            continue
        s = said_list(c)
        tot[n] = len(set(s))
        if n in rooms:
            print('== logic %d: %d 通り' % (n, len(set(s))))
            seen = set()
            for ws in s:
                if ws in seen:
                    continue
                seen.add(ws)
                print('  ', phrase(ws, groups))
    print('語のグループ数', len(groups))
    print('logic ごとの said の数:', ' '.join('%d:%d' % kv for kv in tot.items() if kv[1]))
