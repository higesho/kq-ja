"""SCI0 の said（受け付ける命令の型）を読む
  python sci_said.py <ゲームフォルダ> [スクリプト番号]   … スクリプトごとの said を文字にして出す
vocab.000: 語→組番号。スクリプトの区画 4 が said の型の並び（F0〜F9 が記号、FF が終わり、他は 2 バイトの組番号）"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sciresource as sr

OPS = {0xF0: ',', 0xF1: '&', 0xF2: '/', 0xF3: '(', 0xF4: ')', 0xF5: '[', 0xF6: ']', 0xF7: '#', 0xF8: '<', 0xF9: '>'}


def vocab(g):
    """組番号 → [語]（SCI0 の vocab.000）"""
    d = g.read(6, 0)
    groups = {}
    p = 26 * 2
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
    return groups


def said_specs(d):
    """スクリプト本体から said の型を（区画内の位置, バイト列）で返す"""
    out = []
    p = 0
    while p + 4 <= len(d):
        t, sz = struct.unpack('<HH', d[p:p + 4])
        if t == 0 or sz < 4:
            break
        if t == 4:
            q = p + 4; e = p + sz
            while q < e:
                s = q
                while q < e and d[q] != 0xFF:
                    q += 1 if d[q] >= 0xF0 else 2
                out.append((s, d[s:q]))
                q += 1
        p += sz
    return out


def tokens(spec):
    r = []
    q = 0
    while q < len(spec):
        b = spec[q]
        if b >= 0xF0:
            r.append(OPS[b]); q += 1
        else:
            r.append((b << 8) | spec[q + 1]); q += 2
    return r


def text(spec, groups):
    out = ''
    for t in tokens(spec):
        if isinstance(t, str):
            out += t
        else:
            ws = groups.get(t, ['?%x' % t])
            out += ws[0] if len(ws) == 1 else ws[0] + '|' + ws[1] + ('…' if len(ws) > 2 else '')
    return out


if __name__ == '__main__':
    g = sr.Game(sys.argv[1])
    groups = vocab(g)
    nums = [int(sys.argv[2])] if len(sys.argv) > 2 else g.numbers(2)
    for n in nums:
        try:
            d = g.read(2, n)
        except Exception as e:
            print(n, 'ERR', e); continue
        sp = said_specs(d)
        if sp:
            print('== script %d (%d)' % (n, len(sp)))
            for off, s in sp:
                print('  %04x %s' % (off, text(s, groups)))


# ---- SCI0 のコードから Said の呼び出しと入れ子を読む ----
# 命令の後ろの値の形（ScummVM の opcode_formats）: N=なし R=相対 V=値 B=1バイト E=終わり
_F = ['N'] * 23 + ['R', 'R', 'R', 'V', 'N', 'V', 'N', 'N', 'V',   # 17 bt 18 bnt 19 jmp 1a ldi 1b push 1c pushi 1d toss 1e dup 1f link
      'RB', 'VB', 'VB', 'VVB', 'E', 'B', '', '',                    # 20 call 21 callk 22 callb 23 calle 24 ret 25 send
      'V', '', 'B', 'VB', 'V', 'VV', 'N', '',                       # 28 class 2a self 2b super 2c rest 2d lea 2e selfID
      'N', 'V', 'V', 'V', 'V', 'V', 'V', 'V',                       # 30 pprev 31-37 property
      'V', 'R', 'R', 'N', 'N', 'N', 'N', ''] + ['V'] * 64            # 38 dpTos 39 lofsa 3a lofss 3b-3e push0/1/2/self


def decode(d, start, end):
    """(位置, 命令番号, [値]) を順に返す"""
    p = start
    while p < end:
        b = d[p]; op = b >> 1; small = b & 1; q = p + 1
        vals = []
        for f in _F[op]:
            if f == 'B':
                vals.append(d[q]); q += 1
            elif f in 'RV':
                if small:
                    v = d[q]; q += 1
                    if f == 'R' and v >= 0x80:
                        v -= 0x100
                else:
                    v = d[q] | (d[q + 1] << 8); q += 2
                    if f == 'R' and v >= 0x8000:
                        v -= 0x10000
                vals.append(v)
        yield p, op, vals, q
        if _F[op] == '':
            return
        p = q


def said_calls(d, said_kernel=37):
    """[(呼ぶ位置, 型の位置, 成り立つときに走る範囲の終わり or None)]"""
    out = []
    p = 0
    while p + 4 <= len(d):
        t, sz = struct.unpack('<HH', d[p:p + 4])
        if t == 0 or sz < 4:
            break
        if t == 2:
            last = None
            ins = list(decode(d, p + 4, p + sz))
            for i, (pc, op, v, nx) in enumerate(ins):
                if op in (0x39, 0x3a):
                    last = nx + v[0]
                elif op == 0x21 and v[0] == said_kernel and last is not None:
                    end = None
                    if i + 1 < len(ins) and ins[i + 1][1] == 0x18:
                        end = ins[i + 1][3] + ins[i + 1][2][0]
                    out.append((pc, last, end))
                    last = None
        p += sz
    return out


def spec_at(d, off):
    """位置 off から said の型のバイト列（FF の手前まで、語の 2 バイトは飛ばす）"""
    q = off
    while q < len(d) and d[q] != 0xFF:
        q += 1 if d[q] >= 0xF0 else 2
    return d[off:q]


def tree(d):
    """型の位置 → 子の型の位置の並び（'>' で終わる型の中で呼ばれる Said）と、一番上の型の位置"""
    calls = said_calls(d)
    kids = {}
    top = []
    stack = []
    for pc, spec, end in calls:
        while stack and not (stack[-1][0] < pc < stack[-1][1]):
            stack.pop()
        if stack:
            kids.setdefault(stack[-1][2], []).append(spec)
        else:
            top.append(spec)
        sp = spec_at(d, spec)
        if end and sp and sp[-1] == 0xF9:
            stack.append((pc, end, spec))
    return top, kids
