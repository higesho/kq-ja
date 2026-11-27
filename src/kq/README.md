# キングズ・クエスト 日本語化の組み立て

GOG 版キングズ・クエスト（第1〜7作は ScummVM 2.0.0 同梱）を日本語にするための道具です。ゲームのファイルは書き換えず、`scummvm` フォルダに置く代理の `winmm.dll` が ScummVM の文字の描画と文の取り出しを横取りし、英文を訳に置き換えて日本語の字を描きます。

## DLL（dll/）

- `main.c` … 起動した作品を見分け、`KQJP\` の訳とフォントを読む
- `proxy.c`・`winmm.def` … 本物の winmm.dll の関数をすべて転送する
- `dict.c` … 訳の表（`<作品>.dat`）を引く
- `agi.c` … AGI の作品（第1〜3作）の文・メニュー・状態行
- `sci.c` … SCI の作品（第4作から）の文・メニュー・状態行
- `sub.c` … 声だけで文字の出ない台詞の字幕（画面の更新の直前に字幕の箱を描く）
- `sci32.c` … 第7作（SCI32）。声（audio36）と動画（ロボット）が鳴り始めたら、その番号の字幕を出す
- `menu.c` … 命令を日本語の一覧から選ぶ窓（第1〜4作）。第1〜3作はゲームがその場で確かめている命令を集め、第4作は今読み込まれているスクリプトの命令を並べる
- `build.bat` … Visual Studio の C コンパイラで `out\winmm.dll` を作る（`build.bat test` は試験用）

## 第8作の DLL（kq8dll/）

第8作（Mask of Eternity）は ScummVM でなく `Mask.exe` で動くので、`Mask.exe` と同じフォルダに置く代理の `dsound.dll` を使います。

- `main.c` … CD の確かめを通す、描画の設定（Options.cs）を 3Dfx に読み替える、「ハードディスクにコピー中」でフォルダの場所が長いとスタックがあふれる所を直す
- `msg.c` … ゲームの英語の文（`*\English\NNNN.MSG`）に `KQJP\kq8.dat` の訳を当てた MSG を作って読ませる
- `text.c` … 文字の字形を取り出す関数を横取りし、EUC-JP の 2 バイトを日本語の字にする。字形は Windows のフォントで描き、元のフォントの「H」の色・高さ・太さに合わせる
- `proxy.c`・`dsound.def` … 本物の dsound.dll の関数をすべて転送する
- `testcmd.c` … 試験用（`build.bat test` の時だけ）。`KQJP\cmd.txt` の命令でクリックやキーを送る
- `build.bat` … `out\dsound.dll` を作る（`build.bat test` は試験用）

道具は `kq8_msg.py`（MSG を読み書きする・英文を書き出す）、`kq8_build.py`（訳から `kq8.dat` と使う字の一覧 `kq8chars.bin` を作る）、`mask.py`（`Mask.exe` を逆アセンブルして調べる）。

## 道具（tools/）

- `agi_extract.py`・`sci_extract.py`・`msg_extract.py`・`sciresource.py` … ゲームのファイルから訳す英文を抜き出す
- `make_batches.py` … 英文を組に分ける
- `check_ja.py`・`normalize_ja.py` … 訳の検査と表記の統一
- `build_dat.py <作品>` … 訳の表 `<作品>.dat` を作る
- `mkfont.py <BDF> <出力>` … 東雲フォントの BDF から 16 ドットの字形表 `font16.bin` を作る
- `agi_said.py`・`make_cmd.py <en|build> <作品>` … 第1〜3作の命令を選ぶ窓の一覧（`<作品>_cmd.txt`）を作る
- `sci_said.py`・`sci_cmd.py <en|build> kq4` … 第4作の一覧を作る（`sci_said.py` は SCI0 の said の型とその入れ子を読み、`sci_cmd.py` が打てる英文に開く）
- `kq4_protect.py` … 第4作の始めの質問の選択肢を作る（説明書の語の表は各自用意）
- `make_dist.py <作品>` … 配布用の zip をまとめる（kq8 は kq8dll の dsound.dll と kq8.dat）
- `kq6_audio.py`・`kq7_audio.py`・`kq7_robot.py` … 声や動画の音を WAV に書き出す（`sci2resource.py` は SCI2.1 のリソースを読む）
- `transcribe.py`・`transcribe_retry.py`・`voice_common.py` … 声を英文に書き起こす（faster-whisper）
- `build_subs.py`・`kq7_voice.py` … 書き起こしの時刻と訳から字幕の頁を組む（第7作は台本のメッセージも参考の列に並べる）

必要なもの: Python 3、Visual Studio（C コンパイラ）、GOG 版のゲームのファイル、訳の表、東雲フォント。ゲームのファイルと訳の表はここには入っていないので各自用意してください。
