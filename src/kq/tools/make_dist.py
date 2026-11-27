"""配布物を dist/ に組み立てる: python -I tools/make_dist.py kq1
dist/<game>/ と dist/KingsQuest<N>_JP.zip を作る（DLL は dll/out の配布版、訳は data/<game>.dat）
zip の一番上は scummvm フォルダと説明書なので、ゲームのフォルダにそのまま展開すればよい"""
import hashlib
import os
import shutil
import sys
import zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
README = '日本語化MOD_はじめにお読みください.txt'


def main(game):
    os.chdir(ROOT)
    out = os.path.join('dist', game)
    if game == 'kq8':     # KQ8 は ScummVM でなく Mask.exe と同じ所に dsound.dll を置く
        files = [
            ('kq8dll/out/dsound.dll', 'dsound.dll'),
            ('data/kq8/kq8.dat', 'KQJP/kq8.dat'),
            ('data/kq8/kq8chars.bin', 'KQJP/kq8chars.bin'),
        ]
    else:
        files = None
    files = files or [
        ('dll/out/winmm.dll', 'scummvm/winmm.dll'),
        ('data/%s.dat' % game, 'scummvm/KQJP/%s.dat' % game),
        ('data/font16.bin', 'scummvm/KQJP/font16.bin'),
    ]
    if game != 'kq8' and os.path.exists('data/%s_cmd.txt' % game):    # 命令の選択式の表
        files.append(('data/%s_cmd.txt' % game, 'scummvm/KQJP/%s_cmd.txt' % game))
    if os.path.exists(out):
        shutil.rmtree(out)
    for src, dst in files:
        d = os.path.join(out, dst)
        os.makedirs(os.path.dirname(d), exist_ok=True)
        shutil.copyfile(src, d)
    # 説明書（メモ帳で読めるよう BOM 付き UTF-8、改行は CRLF）
    txt = open('dist_src/%s.txt' % game, encoding='utf-8').read().replace('\r\n', '\n')
    with open(os.path.join(out, README), 'wb') as f:
        f.write(b'\xef\xbb\xbf' + txt.replace('\n', '\r\n').encode('utf-8'))
    zp = os.path.join('dist', 'KingsQuest%s_JP.zip' % game[2:])
    with zipfile.ZipFile(zp, 'w', zipfile.ZIP_DEFLATED) as z:
        for base, dirs, fs in os.walk(out):
            for fn in sorted(fs):
                p = os.path.join(base, fn)
                z.write(p, os.path.relpath(p, out).replace(os.sep, '/'))
    for i in zipfile.ZipFile(zp).infolist():
        print('%9d  %s' % (i.file_size, i.filename))
    print(zp, hashlib.sha256(open(zp, 'rb').read()).hexdigest())


if __name__ == '__main__':
    main(sys.argv[1])
