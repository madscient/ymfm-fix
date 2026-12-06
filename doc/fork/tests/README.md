# doc/fork/tests — 比較の道具

ymfm と参照実装（模型）に同じ書き込み列を入れて、振る舞いを並べる道具。このフォークだけのもので、
上流へ出す枝には載せない（ルートの `CLAUDE.md` §3）。道具のライセンスは `doc/fork/LICENSE`（MIT）。
読者は開発者と AI。

参照実装（GPL・LGPL）はこのリポジトリに入れず、外のクローンから組む（`CLAUDE.md` §5）。
版は `doc/fork/README.md` の「参照実装と資料」。

## 組み方

```sh
python doc/fork/tests/build.py --list
python doc/fork/tests/build.py <道具> [--ymfm <ymfm の src>] [--out <出力先>] [--ref <名前>=<クローン>]
```

- `--ymfm` を省くと、このリポジトリの `src/` で組む。別の版の ymfm（上流の `81aec25` のクローンなど）の `src/` を渡すと、
  同じ道具で版どうしを比べられる
- 参照実装の場所は `--ref` か環境変数で渡す。名前は `NUKED_OPN2_DIR`（nukeykt/Nuked-OPN2）、`NUKED_OPM_DIR`
  （nukeykt/Nuked-OPM）、`NUKED_OPL2_DIR`（nukeykt/Nuked-OPL2-Lite）、`NUKED_OPLL_DIR`（nukeykt/Nuked-OPLL）、
  `YM2414_LLE_DIR`（nukeykt/YM2414-LLE）
- 出力先を省くと `<一時ディレクトリ>/ymfm-fork-tests/<道具>`。最後の行に実行ファイルのパスが出る
- Windows では vswhere で MSVC を探す（`VCVARS64` に vcvars64.bat を渡しても、開発者用のプロンプトから走らせてもよい）。
  ほかでは `c++` と `cc`
- C++ の翻訳単位には `common/nodialog.h` を強制で読み込み、`NDEBUG` を定義する。ymfm の `assert` やクラッシュで
  ダイアログが出て止まらないように、報告を標準エラーに回す

## 道具

| 道具 | 見ること | 使った評価（`upstream-review.md`） |
|---|---|---|
| `opn2_port_cmp` | YM2612 に、アドレスとデータのポートの組を乱数で変えた書き込み列を入れ、ymfm と Nuked-OPN2 のレジスタの状態を比べる。引数は `<mode> <seeds> <ops>`（mode の意味はソースの冒頭） | #82 |
| `ssgeg_eg_cmp` | YM2612 の 4 オペレータの EG の状態・減衰量・反転を、ymfm と Nuked-OPN2 で 1 サンプルずつ並べる。入力は書き込みの列 | #9、#49、#50 |
| `opm_timer_cmp` | YM2151 のタイマーの周期と初回、`$14` の書き込みから IRQ とフラグが落ちるまで、ビジー。ymfm と Nuked-OPM | #52 |
| `opl_timer_cmp` | OPL のタイマー 1 と、AdLib の検出の列。ymfm（ym3812・ymf262）と Nuked-OPL2-Lite | #73 |
| `y8950_probe` | #76・#77 の手順（`$0F` の読み出し、`$08` の bit0・bit1 で読まれる番地とアクセス種別）と、EOS の解除 | #40、#76、#77 |
| `y8950_read_cmp` | Y8950 の `$0F`（ADPCM-DATA）を読んだ結果を、同じ手順の YM2608 の `$108` と比べる（返る値、BRDY・EOS、外部メモリの読み出しの番地）。メモリの読み出しのモードを 5 通りと、メモリに届かないモードを 3 通り。`-v` で両方の記録を出す。食い違いがあれば終了コード 1 | #77（`plan.md` §1.3 の F） |
| `outputs_check` | 全チップのクラス 25 個で、`output_data` が持つ値の数と `OUTPUTS` を並べ、食い違うものを数える。食い違いがあれば終了コード 1 | 上流の PR #69（`plan.md` §1.6 の O） |
| `fm_hash` | FM のチップ 15 種（OPM・OPN 系・OPL 系・YMF289B・OPZ・OPLL 系）に、決まった乱数の書き込み列を流し、出力全体のハッシュをチップごとに出す。共有のコードを変えたとき、ほかのチップが変わっていないことを、版どうしの出力の突き合わせで見る。出力は CRLF なので、行を比べる前に CR を落とす | K（`plan.md` §1.4） |
| `adpcmb_save_cmp` | Y8950 と YM2608 で、音の途中で状態を保存し、そのまま先を描いた結果と、保存した状態に戻して描き直した結果を比べる。FM だけの音と、外部メモリからの ADPCM-B の再生の 2 通り。食い違いがあれば終了コード 1 | `plan.md` §1.6 の P |
| `ym2608_eos` | YM2608 の ADPCM-B の 1 ブロックを再生し、EOS の時刻、外部の読み出し、出力に使われたニブルの数を数える | #40 |
| `rsopna_shim` | hyano/opna-analyze の装置の側（`basic/rsopna.bas`）の代わりに ymfm の ym2608 を動かす | #40 |
| `opz_pg_cmp` | YM2414 の 32 オペレータを同じ設定にして、YM2414-LLE の位相の増分（`pg_add`）と ymfm の位相の増分を整数で比べる。倍率のモード（KC・KF・MUL・FINE）と固定周波数のモード（FXR・FXF・FINE）を一通り。`kc`：全部の KC で、`$30` の bit1-0 を 0〜3、`$0A` を 00h と 04h にしたときの KC の動き。引数は `[ratio\|fixed\|kc\|all] [上位 N 件]`。`all` で 1 回に約 2 分 20 秒 | #81、#80 の 2（`plan.md` §1.2 の A・C） |
| `opz_out_cmp` | YM2414 の出力の選び方を、`$20` の bit7、`$0A` の bit2、`$30` の bit0、`$30` を書いたときの `$15` の bit0 の 16 通りで、YM2414-LLE の左右の足し込み（`ac_add_r`・`ac_add_l`）と ymfm の出力 1・0 に並べる（R を出力 1 とする）。食い違いがあれば終了コード 1。1 秒かからない | #80 の 1（`plan.md` §1.2 の B） |
| `opz_eg_cmp` | YM2414 のキーオンの後の EG を、YM2414-LLE の `eg_level_l`（12 ビットを 4 で割る）と ymfm の減衰量で並べる。無音からのキーオンと、リリースの途中の打ち直し。`reset`：AR 0 で 16 標本後の値、速さ 63 で 4 標本後の値、速さ 62 で 4 標本後にまだ 0 でないか。`attack`（参考）：AR 8〜30 で 0 に着くまでの標本数。`release`（参考）：RR 5〜15 で 0dB から 256 に着くまでの標本数。引数は `[-v]`。`reset` に食い違いがあれば終了コード 1。1 回に約 50 秒 | #80 の 3（`plan.md` §1.2 の E） |
| `opz_irq_cmp` | YM2414 の EG の割り込みを、YM2414-LLE の IRQ の足（`o_irq_pull`）と ymfm の `ymfm_update_irq()` で並べる。8 チャンネル × キーオフする 1 つのオペレータ（`$08` の bit3〜6）× `$15` の bit1-0 = 0・3 の 64 場面。4 つのオペレータを AR 31・D1R 0・RR 15 でキーオンし、割り込みを許してから 1 つだけキーオフして 10ms 待つ。キーオフの前に上がらないか、上がるか、許したまま `$14` の bit6 で解くと戻るか、許可を外して解くと解けたままか。ymfm のステータスの bit6-2 が ymfm の置き方（bit4-2 = チャンネル、bit6 = オペレータ 2）と合うかも見る（YM2414-LLE はこの欄の元のラッチを埋めないので、欄は比べない）。引数は `[-v]`。食い違いがあれば終了コード 1。1 回に約 7 秒 | #20、#54（`plan.md` §1.2 の D） |
| `opll_eg_cmp` | YM2413 の EG を ymfm と Nuked-OPLL で並べる。`ksr`：DP と固定のリリースレート（RR 7・RS 5）に KSR が掛かるかを、同じ速さを音色で与えた対照と比べる（KSR 0・1、block 0・7）。`mod`：キーオフの後にモジュレータの EG が止まるか（チャンネル 0・8 と、リズムの BD・HH・TOM）。`rhythm`：リズムの HH・TOM がキーオフの後に下がる速さ（SUS なし・あり）。`range`：EG の刻みと平均の速さ、解放の終わりの値、SL 14・15 で止まる深さ、アタックの値の並びと 0dB に着くまでの標本数。引数は `[ksr\|mod\|rhythm\|range\|all]`。食い違いがあれば終了コード 1（`range` は K を直すまで食い違う）。1 回に十数秒 | #78、#68（`plan.md` §1.4 の I・J・J2・K） |

`ssgeg/` の補助（Python）：

| ファイル | 役割 |
|---|---|
| `vgm2writes.py` | vgm の YM2612 の書き込みを `ssgeg_eg_cmp` の入力に直す |
| `gen9.py`・`gen50.py` | #9・#50 の合成の書き込み列を作る |
| `events.py` | `ssgeg_eg_cmp` の記録から、オペレータごとのキーオンと、アタックが 0x200 のどちら側から始まったかを数える |
| `sweep9.py` | #9 の合成の列で、キーオフからキーオンまでの間隔と開始のずれを掃引する |
| `sweep_events.py` | 1 本の書き込み列を開始のずれを変えて走らせ、`events.py` の要約を並べる（#49） |
| `inv50.py` | #50 の記録で、書き換えの前後に反転が食い違うサンプルの割合を出す |
| `gen_modes.py` | SSG-EG の 1 つのモード（と、鳴っている途中の書き換え）を CH1 の S4 で鳴らす書き込み列を作る。`ssgeg_eg_cmp` の S4 の行で、ymfm と Nuked-OPN2 の実効の減衰量が食い違う標本を数える（L・Q、`plan.md` §1.6） |
| `tl2writes.py` | FMEngineTest の実チップの試験のパッチの時刻表（`dev/hwtest/opzref/timeline.py` の出力）を `ssgeg_eg_cmp` の入力に直す。`ssgeg_eg_cmp` の WAV（`_ymfm.wav`・`_nuked.wav`）で、FMEngineTest の判定の道具の判別力を見る。書き込みの間隔は 32 周期（2 周期では Nuked-OPN2 が鳴らなかった） |

`adpcmb/` の補助（Python）：

| ファイル | 役割 |
|---|---|
| `run_hyano.py` | hyano の試験を、シリアルの代わりに `rsopna_shim` へ繋いで走らせる（hyano の `RsOPNA.py` と試験は変えない） |
| `run_all_hyano.py` | `test/mem_rw*.py` を全部走らせ、`log/` の実機の記録と比べる。`rsopna_shim` を版ごとに組んで並べられる |
| `classify_diff.py` | 2 つの記録を語ごとに比べ、ステータスの bit6 だけの違いを分けて数える |

ほか：

| ファイル | 役割 |
|---|---|
| `gcc_warnings.sh` | ymfm の翻訳単位を 1 つずつ（ホストのコード無しで）`-Wall` で組み、範囲外の警告と C++17 の拡張の警告を並べる。`CXX` で GCC・Clang を選ぶ（#60、#72） |

## 移したときに確かめたこと

2026-12-01、評価のときの道具をここへ移したときに、評価と同じ結果が出ることを見た（**確認済み**：Visual Studio 18 の MSVC で
`build.py` を使い、このリポジトリの `src/`（main、上流の PR #40・#82 を取り込み済み）と上流の `81aec25` の 2 通りで組んだ）。

| 道具 | `81aec25` | main |
|---|---|---|
| `opn2_port_cmp 2 200 300` | 200/200 が不一致（3630 欄） | 0/200 |
| `opm_timer_cmp`・`opl_timer_cmp` | 評価の出力とバイト単位で同じ | 同じ（タイマーは取り込んだ PR に関わらない） |
| `y8950_probe` | 評価の 81aec25 の出力と同じ | 評価の「81aec25 + PR #40」の出力と同じ |
| `ym2608_eos 0 0 512 11` | 使われたニブル 63 | 61 |
| `vgm2writes.py`（#49 の vgm） | 評価の書き込みの列と同じ（997 件） | — |
| `sweep_events.py`（#49、開始のずれ 6 通り） | S3 の保持のうち Nuked-OPN2 が 0x204 になる回が 24・24・26・27・28・29、ymfm は 0 | — |
| `sweep9.py`（間隔 10〜16、ずれ 0・24・48） | 126 回中 33 回が食い違う | — |
| `run_all_hyano.py` | 21 本中 0 本が実機の記録と一致 | 13 本 |
| `gcc_warnings.sh`（GCC 15.2、WSL） | `ymfm_fm.ipp:1525` に -Warray-bounds（OPL・OPQ） | 同じ。ほかに `ymfm_adpcm.cpp:688` に -Wsign-compare が 1 件（PR #40 から） |

## 使い方の例

```sh
# YM2612 のポートの組。このリポジトリと上流の 81aec25 で比べる
python doc/fork/tests/build.py opn2_port_cmp --ref NUKED_OPN2_DIR=<Nuked-OPN2> --out <a>
python doc/fork/tests/build.py opn2_port_cmp --ref NUKED_OPN2_DIR=<Nuked-OPN2> --ymfm <81aec25 の src> --out <b>
<a>/opn2_port_cmp 2 200 300
<b>/opn2_port_cmp 2 200 300

# #49：vgm を書き込みの列に直し、開始のずれを 6 通り
python doc/fork/tests/ssgeg/vgm2writes.py <bug.vgm> w49.txt
python doc/fork/tests/ssgeg/sweep_events.py <ssgeg_eg_cmp> w49.txt 32 2 0 8 16 24 48 72

# #9：合成の列で間隔 10〜16 サンプル、開始のずれ 0・24・48 周期
python doc/fork/tests/ssgeg/sweep9.py <ssgeg_eg_cmp> 0x0c 24 11 118 10 16 6 4000 32 0,24,48

# hyano の試験（hyano/opna-analyze のクローンが要る）
python doc/fork/tests/adpcmb/run_all_hyano.py <opna-analyze> <出力先> fork=<rsopna_shim> upstream=<81aec25 で組んだ rsopna_shim>
```
