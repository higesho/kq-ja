# キングズ・クエスト 日本語化の組み立て

GOG 版キングズ・クエスト（ScummVM 2.0.0 同梱）を日本語にするための道具です。ゲームのファイルは書き換えず、`scummvm` フォルダに置く代理の `winmm.dll` が ScummVM の文字の描画と文の取り出しを横取りし、英文を訳に置き換えて日本語の字を描きます。

## DLL（dll/）

- `main.c` … 起動した作品を見分け、`KQJP\` の訳とフォントを読む
- `proxy.c`・`winmm.def` … 本物の winmm.dll の関数をすべて転送する
- `dict.c` … 訳の表（`<作品>.dat`）を引く
- `agi.c` … AGI の作品（第1〜3作）の文・メニュー・状態行
- `sci.c` … SCI の作品（第4作から）の文・メニュー・状態行
- `sub.c` … 声だけで文字の出ない台詞の字幕
- `menu.c` … 命令を日本語の一覧から選ぶ窓（第1〜3作）。ゲームがその場で確かめている命令を集めて並べる
- `build.bat` … Visual Studio の C コンパイラで `out\winmm.dll` を作る（`build.bat test` は試験用）

## 道具（tools/）

- `agi_extract.py`・`sci_extract.py`・`msg_extract.py`・`sciresource.py` … ゲームのファイルから訳す英文を抜き出す
- `make_batches.py` … 英文を組に分ける
- `check_ja.py`・`normalize_ja.py` … 訳の検査と表記の統一
- `build_dat.py <作品>` … 訳の表 `<作品>.dat` を作る
- `mkfont.py <BDF> <出力>` … 東雲フォントの BDF から 16 ドットの字形表 `font16.bin` を作る
- `agi_said.py`・`sci_said.py`・`make_cmd.py <en|build> <作品>` … 命令を選ぶ窓の一覧（`<作品>_cmd.txt`）を作る（`sci_said.py` は SCI0 の said の型とその入れ子を読む）
- `make_dist.py <作品>` … 配布用の zip をまとめる

必要なもの: Python 3、Visual Studio（C コンパイラ）、GOG 版のゲームのファイル、訳の表、東雲フォント。ゲームのファイルと訳の表はここには入っていないので各自用意してください。
