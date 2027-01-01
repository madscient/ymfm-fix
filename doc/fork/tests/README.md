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
  （nukeykt/Nuked-OPM）、`NUKED_OPL2_DIR`（nukeykt/Nuked-OPL2-Lite）、`NUKED_OPL3_DIR`（nukeykt/Nuked-OPL3）、
  `NUKED_OPLL_DIR`（nukeykt/Nuked-OPLL）、
  `YM2414_LLE_DIR`（nukeykt/YM2414-LLE）、`YM3812_LLE_DIR`（nukeykt/YM3812-LLE）、`YMF262_LLE_DIR`（nukeykt/YMF262-LLE）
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
| `opz_timer_cmp` | YM2414 のタイマー A・B のあふれの間隔を、YM2414-LLE と並べる。タイマー A は `$11` の 2 ビットだけで周期を作る（模型が `$10` の書き込みを拾わないため）。違えば終了コード 1 | `plan.md` §1.2 の E7 |
| `opp_cmp` | YM2164 が YM2151 と違う所を、実チップの測定値と Nuked-OPM に並べる。`timer`：タイマー A・B の 1 カウント。`test`：01h と 09h のどちらの bit1 で LFO が止まるか。`ramp`：TL を bit7 = 1 で書いたときの速さと、止まる位置。乱数の書き込みで TL の今の値を Nuked-OPM と標本ごとに比べ、動いている途中の状態の保存も見る。`fill`：09h の bit4 で塗られた後の音の高さ（Nuked-OPM は実チップと違う値で塗るので、判定に使わない）。`keycode`：DT2 を使うときの位相の増分と KSR（YM2151 も同じ）。`common`：上の働きを使わない書き込みで、ymfm の `ym2164` と `ym2151` の音が同じか。引数は `[timer\|test\|ramp\|fill\|keycode\|common\|all]`。食い違いがあれば終了コード 1（上流の `7c14828` は 20 項目。`common` は通る）。約 10 秒 | `plan.md` §1.8 |
| `opl_timer_cmp` | OPL のタイマー 1 と、AdLib の検出の列。ymfm（ym3812・ymf262）と Nuked-OPL2-Lite | #73 |
| `eg_decay_cmp` | いちばん遅い速さの EG と、減衰の終わり方を、7 系統（YM2151・YM2164・YM2414・YM2612・YM3812・YMF262・YM2413）で参照実装と並べる。`decay`：速さ 2〜9（OPL 系と OPLL は 4〜11）で、模様がちょうど何周かする間に下がった段の数。`attack`：同じ速さのアタックで動いた回数。`sustain`：減衰を DR 0 で止めておいて SL を 9 dB に書き換え、DR を戻したとき、どの大きさから先が止まらずに下がり続けるか。引数は系統の名前（`opm opp opz opn opl2 opl3 opll`、省くと全部）。OPN だけは段の数の差を 1 まで許す（時計の一巡が 4095 のため）。食い違いがあれば終了コード 1。`opz` が約 40 秒、ほかは 1〜10 秒 | `plan.md` §1.12 の Q1・Q2 |
| `csm_cmp` | CSM のキーオンを、YM2612・YM2151・YM3812 で、Nuked-OPN2・Nuked-OPM・Nuked-OPL2-Lite と並べる。設定を書いた後は何も書かず、タイマーのあふれだけで鳴らす。`pulse`：AR が最大の 24 設定で、アタックの回数、リリースでない標本の数、レベル。`held`：レジスタのキーオンの間は、あふれで変わらないこと。`period1`：毎標本のあふれでは鳴り続けること。`state`：あふれの直後に保存した状態から続けて、同じ音になること。`slow`：AR が最大でない設定。`start`：タイマーの始動の直後もキーオンすること。`late`：動いているタイマーに CSM のビットだけを足しても、次のあふれまでキーオンしないこと。参照実装が実チップと違う所（YM2151 の `slow` と YM3812 の `start`）は、実チップの答えで判定する。`-v` で全部の設定を出す。食い違いがあれば終了コード 1。約 3 秒 | #97、#100、AD・AE（`plan.md` §1.6） |
| `y8950_probe` | #76・#77 の手順（`$0F` の読み出し、`$08` の bit0・bit1 で読まれる番地とアクセス種別）と、EOS の解除 | #40、#76、#77 |
| `y8950_read_cmp` | Y8950 の `$0F`（ADPCM-DATA）を読んだ結果を、同じ手順の YM2608 の `$108` と比べる（返る値、BRDY・EOS、外部メモリの読み出しの番地）。メモリの読み出しのモードを 5 通りと、メモリに届かないモードを 3 通り。`-v` で両方の記録を出す。食い違いがあれば終了コード 1 | #77（`plan.md` §1.3 の F） |
| `outputs_check` | 全チップのクラス 25 個で、`output_data` が持つ値の数と `OUTPUTS` を並べ、食い違うものを数える。食い違いがあれば終了コード 1 | 上流の PR #69（`plan.md` §1.6 の O） |
| `awm_probe` | YMF278B の AWM の EG・ビブラート・LFO のリセットを、実チップの録音から読んだ値と比べる。`damp`：DAMP を EG の段ごとに書いて、落ちる速さ（D1R の段は、マニュアルの値の 256・352 サンプルとも比べる。openMSX の注記が引くもの）。`reverb`：疑似リバーブの速さ。`vibrato`：LFO の段ごとに F-number に足される値（表は `awm/awm_measured.inc`）と、Octave ごとの振れ。`lfo`：68h の bit5 を立てる・下ろす・触らずに鳴らし直す（1 サンプルの間に立てて下ろす項目だけは、実チップで測っていない）。`decay`（参考）：D2R 3〜13 の dB/s、アタック・リリースのサンプル数。引数は `[damp\|reverb\|decay\|vibrato\|lfo\|all]`。`decay` のほかで違えば終了コード 1。参照実装は要らない。数秒 | `plan.md` §1.7 |
| `fm_hash` | FM のチップ 15 種（OPM・OPN 系・OPL 系・YMF289B・OPZ・OPLL 系）に、決まった乱数の書き込み列を流し、出力全体のハッシュをチップごとに出す。共有のコードを変えたとき、ほかのチップが変わっていないことを、版どうしの出力の突き合わせで見る。`nohold` を付けると、テストレジスタの位相を 0 に戻し続けるビットだけを書かない（そのビットを持つ版と持たない版を比べるとき）。`notest` を付けると、テストレジスタのビットを、bit5（YM3812 の波形の許可）のほかは書かない。`nocsm` を付けると、CSM のビットを書かない（CSM の動きが違う版どうしで、ほかの音が変わらないことを見るとき）。出力は CRLF なので、行を比べる前に CR を落とす | K（`plan.md` §1.4） |
| `state_hash` | FM のチップ 19 種に、決まった乱数の書き込み列を流し、5003 標本ごとに状態を保存して、別の個体に戻す。戻した個体に同じ書き込みを続け、音が元の個体と同じかを数える。違えば終了コード 1。音と、保存した状態の大きさとハッシュも出すので、共有のコードを変えたとき、ほかのチップの保存した状態が変わっていないことを、版どうしの出力の突き合わせで見る。OPM・OPP・OPZ は、TL と TL の動く速さに偏らせた列も流す。上流（`b174cf4`）では YM2608 と YM2610 が違い、`main` では 19 種とも同じ（`plan.md` §1.6 の AP） | `plan.md` §7 の 2026-12-31 |
| `keyon_bits_check` | `$08` の bit3〜6 が、どの番地のオペレータを鳴らすかを、YM2151・YM2164・YM2414 の全チャンネルで見る。YM2164 と YM2414 の答えは実チップで測ったもの、YM2151 は Nuked-OPM と YM2151-LLE のもの。違えば終了コード 1。参照実装は要らない | `plan.md` §1.2 の E8 |
| `phase_reset_check` | テストレジスタの、位相を 0 に戻し続けるビットを、FM のチップ 21 種で見る。立てている間、出力と位相が動かないこと、戻した後が 0 から始まること、エンベロープが止まらないこと、同じレジスタのほかのビットでは変わらないこと（音を変える働きのあるビットは外す）。食い違いがあれば終了コード 1。参照実装は要らない | `plan.md` §1.9 の AB |
| `adpcmb_save_cmp` | Y8950 と YM2608 で、音の途中で状態を保存し、そのまま先を描いた結果と、保存した状態に戻して描き直した結果を比べる。FM だけの音と、外部メモリからの ADPCM-B の再生の 2 通り。食い違いがあれば終了コード 1 | `plan.md` §1.6 の P |
| `adpcmb_rom_ram_check` | YM2608（RAM・ROM）と Y8950（RAM・ROM・64K）で、外部メモリからの再生と CPU からの書き込みを行い、`ymfm_external_read()`・`ymfm_external_write()` の中で呼んだ `adpcm_b_rom_ram()` がレジスタの ROM/RAM のビットのとおりかと、読まれた番地の範囲を出す。食い違いがあれば終了コード 1。`adpcm_b_rom_ram()` の無い ymfm では組めない | #76 の 1（`plan.md` §1.3 の H） |
| `y8950_64k_check` | Y8950 を `$08` = 02（64Kbit DRAM）で外部メモリから鳴らし、ymfm が読む番地の並びを、実チップで測った数え方（開始番地はマニュアルの表のとおり RAS・CAS に入り、RAS は 9 ビットで数え、CAS は RAS A0〜A7 が一周するたびに進む）から作った 64Kbit DRAM の番地と比べる。4 つの場面のうち、CAS A7 から次の DRAM へ進む場面は測っていないので、判定から外して出す。読むバイト数は ymfm の終わりの判定による（測っていない）。食い違いがあれば終了コード 1 | #76 の 2（`plan.md` §1.3 の G） |
| `ym2608_eos` | YM2608 の ADPCM-B の 1 ブロックを再生し、EOS の時刻、外部の読み出し、出力に使われたニブルの数を数える | #40 |
| `rsopna_shim` | hyano/opna-analyze の装置の側（`basic/rsopna.bas`）の代わりに ymfm の ym2608 を動かす | #40 |
| `opz_pg_cmp` | YM2414 の 32 オペレータを同じ設定にして、YM2414-LLE の位相の増分（`pg_add`）と ymfm の位相の増分を整数で比べる。倍率のモード（KC・KF・MUL・FINE）と固定周波数のモード（FXR・FXF・FINE）を一通り。`kc`：全部の KC で、`$30` の bit1-0 を 0〜3、`$0A` を 00h と 04h にしたときの KC の動き。`dt`：全部の KC × KF 0・63 × DT1 × DT2 で、位相の増分と、KSR を足した速さ（`eg_rateks`）を比べる（固定周波数のモードも。食い違いがあれば終了コード 1）。引数は `[ratio\|fixed\|kc\|dt\|all] [上位 N 件]`。`all` で 1 回に約 2 分 20 秒 | #81、#80 の 2（`plan.md` §1.2 の A・C）、§1.8 の AC |
| `opz_out_cmp` | YM2414 の出力の選び方を、`$20` の bit7、`$0A` の bit2、`$30` の bit0、`$30` を書いたときの `$15` の bit0 の 16 通りで、YM2414-LLE の左右の足し込み（`ac_add_r`・`ac_add_l`）と ymfm の出力 1・0 に並べる（R を出力 1 とする）。食い違いがあれば終了コード 1。1 秒かからない | #80 の 1（`plan.md` §1.2 の B） |
| `opz_eg_cmp` | YM2414 のキーオンの後の EG を、YM2414-LLE の `eg_level_l`（12 ビットを 4 で割る）と ymfm の減衰量で並べる。無音からのキーオンと、リリースの途中の打ち直し。`reset`：AR 0 で 16 標本後の値、速さ 63 で 4 標本後の値、速さ 62 で 4 標本後にまだ 0 でないか。`attack`（参考）：AR 8〜30 で 0 に着くまでの標本数。`release`（参考）：RR 5〜15 で 0dB から 256 に着くまでの標本数。`reverb`：RR 0、`$15`、リバーブの組み合わせの 24 場面と、リバーブの途中で一部のオペレータを鳴らし直すかレジスタを書き換える 15 場面で、4 つのオペレータの 10・40・110 ms 後の値（0.75 dB まで許す）。引数は `[-v] [reverb]` で、`reverb` を付けるとこの節だけを約 18 秒で走らせる。`reset` か `reverb` に食い違いがあれば終了コード 1。全部で約 60 秒 | #80 の 3（`plan.md` §1.2 の E）、§1.2 の E3・E4 |
| `opz_csm_cmp` | YM2414 の `$14` の bit7（YM2151 では CSM）を、YM2414-LLE と ymfm で並べる。タイマー A だけを動かして 5200 標本のあいだ何も書かず、`$14` の 8 通りの値で、あふれの回数、アタックの回数、いちばん低い減衰量を出す。`$08` のキーオンを同じ読み方で見る対照を付ける。食い違いがあれば終了コード 1。約 10 秒 | `plan.md` §1.6 の AF |
| `opz_ramp_cmp` | YM2414 の TL を bit7 = 1 で書いたときの動きを、YM2414-LLE の TL の今の値（`ramp_tl_out`）と ymfm の値で並べる。`speed`：`$00` の値・上下・`$15` を変えた 16 通りで、1/8 段あたりの標本数と止まる位置。`wrap`：`$00` を FF から 00 に書き換えて、数えが一周するまで待つこと。`random`：32 個のオペレータに乱数の速さと目標を与え、途中で目標を変え、標本ごとに比べる。`state`（ymfm だけ）：動いている途中で状態を保存して戻しても、続きの音が同じこと。止まる位置だけは、実チップの測定値（目標ちょうど）で判定する。YM2414-LLE は目標の 1/8 段下と行き来し、目標が 00h だと無音に落ちるため。引数は `[speed\|wrap\|random\|state\|all]`。食い違いがあれば終了コード 1。約 10 秒 | `plan.md` §1.2 の E6 |
| `opz_irq_cmp` | YM2414 の EG の割り込みを、YM2414-LLE の IRQ の足（`o_irq_pull`）と ymfm の `ymfm_update_irq()` で並べる。8 チャンネル × キーオフする 1 つのオペレータ（`$08` の bit4・bit5 は、模型と実チップで逆なので、それぞれのビットで離す。`plan.md` §1.2 の E8）× `$15` の bit1-0 = 0・3 の 64 場面。4 つのオペレータを AR 31・D1R 0・RR 15 でキーオンし、割り込みを許してから 1 つだけキーオフして 10ms 待つ。キーオフの前に上がらないか、上がるか、許したまま `$14` の bit6 で解くと戻るか、許可を外して解くと解けたままか。ymfm のステータスの bit6-2 が ymfm の置き方（bit4-2 = チャンネル、bit6 = オペレータ 2）と合うかも見る（YM2414-LLE はこの欄の元のラッチを埋めないので、欄は比べない）。引数は `[-v]`。食い違いがあれば終了コード 1。1 回に約 7 秒 | #20、#54（`plan.md` §1.2 の D） |
| `opll_eg_cmp` | YM2413 の EG を ymfm と Nuked-OPLL で並べる。`ksr`：DP と固定のリリースレート（RR 7・RS 5）に KSR が掛かるかを、同じ速さを音色で与えた対照と比べる（KSR 0・1、block 0・7）。`mod`：キーオフの後にモジュレータの EG が止まるか（チャンネル 0・8 と、リズムの BD・HH・TOM）。`rhythm`：リズムの HH・TOM がキーオフの後に下がる速さ（SUS なし・あり）。`phase`：打ち直しの後、2 つのオペレータの位相が 0 に戻ってから何標本たったか。大きさの違う 2 つを打ち直し、揃って戻るかを見る（ユーザー音色の 5 場面と BD は揃い、HH・SD・TOM・CYM は片方だけを打ち直して、別々に戻る）。`range`：EG の刻みと平均の速さ、解放の終わりの値、SL 14・15 で止まる深さ、アタックの値の並びと 0dB に着くまでの標本数。`attack`（参考）：速さ 44〜59 のアタック（AR 11〜14・KSR 0/1・block 0〜7 の 52 通り）を、無音から離れた標本から 0dB まで標本ごとに並べ、食い違う標本の数を出す。ymfm はキーオンを 0〜31 標本ずらし、いちばん合うずらしを採る。引数は `[ksr\|mod\|rhythm\|phase\|range\|attack\|all]`。`attack` を除く節に食い違いがあれば終了コード 1（`range` は K を直すまで食い違う）。1 回に十数秒 | #78、#68（`plan.md` §1.4 の I・J・J2・J3・K） |
| `opll2_reg_cmp` | YM2420（OPLL2）の BLOCK と F-number の配置。`decode`：`$1x`・`$2x` を書いた後の BLOCK・F-number・SUS を Nuked-OPLL の YM2420 と並べる（チャンネル 0 は全 65536 通りを書く順 2 通り、ほかは乱数）。`pitch`：公開の表から手で起こした値で鳴らした音の高さを、計算の値と比べる。`stream`：全レジスタへの乱数の書き込みで、同じ設定を YM2413 の配置で書いた `ym2413` と標本ごとに比べ、途中の状態の保存と復元も見る。どの節も、YM2420 の値をそのまま `ym2413` に書いて食い違うことを対照にする。引数は `[-v]`。食い違うか、対照が合ってしまえば終了コード 1。`ym2420` の無い ymfm では組めない。`stream` は、チャンネルの無い番地が 9 を引いた番地に重なること（AH）を前提にするので、その直しの無い版では落ちる。数秒 | `plan.md` §1.10 の AG |
| `opll_reg_cmp` | YM2413 の、チャンネルの無い番地（`$19`〜`$1F`・`$29`〜`$2F`・`$39`〜`$3F`）。`$10`〜`$3F` への乱数の書き込み 20000 件の 1 つごとに、9 チャンネルの BLOCK・F-number・SUS・KEY・音色・音量を Nuked-OPLL と比べる。対照に、その番地への書き込みが Nuked-OPLL のチャンネルを変えた回数を数え、0 なら落とす。引数は `[-v] [mirror]`。食い違いがあれば終了コード 1。数秒 | `plan.md` §1.10 の AH |
| `opll_test_cmp` | YM2413 のテストレジスタ（`$0F`）の bit0・bit1・bit3。`chip`：実チップで測った値と比べる。最大の大きさ、鳴らしていないチャンネルが鳴らないこと、LFO が頭から始まること、ノイズが止まることと留まる値（HH と SD の振れる向き）、AM ののこぎり波の形と向きの割れ方、ビブラート、EG の速さ、下ろした後の EG の段の時刻。`eg`：bit3 の間の EG の速さ 40〜63 とアタック 40〜59 を、最後に書いた値の bit2 の 2 通りで、かかる標本数を Nuked-OPLL と比べる。引数は `[chip\|eg\|all]`。食い違いがあれば終了コード 1。数秒 | `plan.md` §1.10 の AI |
| `opl_pitch_cmp` | OPL 系と OPLL の位相の増分。`chip`：実チップの Y8950・YM3812・YMF262・YM2413 で測った値（ビブラートの 8 つの段が F-number に足す値と、低いオクターブの高さ）と比べる。`vib`：全部の F-number と BLOCK で、ビブラートの 8 つの段を、YM3812 は Nuked-OPL2-Lite、YM2413 は Nuked-OPLL と比べる。`low`：ビブラート無しで、全部の F-number・BLOCK・倍率を同じ相手と比べる。対照に、ビブラートか落ちる 1 ビットが参照実装の値を変えた数を数え、0 なら落とす。引数は `[-v] [chip\|vib\|low\|all]`。食い違いがあれば終了コード 1。数秒 | `plan.md` §1.11 の AJ・AK |
| `opl_rhythm_check` | OPL 系と OPLL 系のリズムの、HH とシンバルの位相。2 つのオペレータの音程をごく低くして鳴らし、位相の 5 つのビットの組 32 通りごとの出力の向きを、実チップの Y8950・YM3812・YMF262・YM2413 の録音から読んだ表と比べる。シンバルの大きさも、同じ録音の値（YMF262 からは 0.71 倍）と比べる。10 種、参照実装は要らない。引数は無い。食い違いがあれば終了コード 1。1 秒 | `plan.md` §1.11 の AN・AO |
| `opl_test_cmp` | OPL 系のテストレジスタ（`$01`）の、bit2 のほかのビット。`chip`：実チップの Y8950・YM3812・YMF262 と同じ曲を鳴らし、録音から出した値と比べる。最大の大きさ、離したままのチャンネルが鳴るか、LFO が止まることと頭から始まること、速い AM の両脇の成分、減衰、働きの無いビットで何も変わらないこと。`lle`：YM3812 を YM3812-LLE、YMF262 を YMF262-LLE と、標本ごとに比べる。正弦波・FM・遅いアタック・ビットの間のキーオンとキーオフ・太鼓（シンバルは HH の音程がある場合も）を、立てる前・間・下ろした後・離した後に分け、差を LLE の大きさに対する割合で出す。ビットの無いときの差に 4 % を超えて足せば落とす。対照に、ビットが LLE の出力を変えた割合を出し、働きの有無が見込みと違えば落とす。引数は `[chip\|lle\|all]`。食い違いがあれば終了コード 1。`chip` は 1 秒、`lle` は約 40 秒 | `plan.md` §1.11 の AL |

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
| `gen_rand.py` | CH1 の 4 つのオペレータに、乱数の D1R・D2R・SL・RR（と SSG-EG のモード）の音を鳴らす書き込み列を作る。鳴っている途中で SL を書き換えることもできる。`ssgeg_eg_cmp` の `|diff|>64` で、6 dB を超えて離れた標本を数える（`plan.md` §1.12 の Q2） |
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

## TX81Z のファームを MAME で走らせる（`tx81z/`）

YM2414 のキーオンと EG の割り込み（#20、#54。`plan.md` §1.2 の D、§4.5）を、TX81Z のファームで確かめる道具。MAME の
TX81Z のドライバを、確かめたい版の ymfm で組み、MIDI で音を送って、YM2414 への書き込みと音を記録する。

要るもの：MAME のソースのクローン（Linux の SDL 版を組める環境。パッケージは MAME の
`docs/source/initialsetup/compilingmame.rst`）と、TX81Z のファームの像（MAME の tx81z の romset に当たるもの）。どちらも
このリポジトリには入れない。MAME は GPL なので、MAME のコードもデータも写さない（ROM の名前と CRC は、`mkromset.py` が
実行時に `-listroms` で引く）。

```sh
T=doc/fork/tests/tx81z
git clone --depth 1 file://<MAME のクローン> <作業用の MAME>        # 組む木は ymfm が上書きされるので複製にする
REGENIE=1 sh $T/build_mame.sh <作業用の MAME> <上流の ymfm の src> <a>/tx81z   # 初回は MAME 全体で数十分
sh $T/build_mame.sh <作業用の MAME> src <b>/tx81z                           # 2 回目からは ymfm だけ組み直す
python3 $T/mkromset.py <a>/tx81z <rompath> <ファームの像か、そのフォルダ>
sh $T/run.sh <a>/tx81z <rompath> <run-a>
sh $T/run.sh <b>/tx81z <rompath> <run-b>
python3 $T/judge.py <run-a> <run-b>
# 鳴っている最中のチャンネルの打ち直し：横取り（記録で見る）と、モノの 1 音（音の形で見る）
SCENE=steal sh $T/run.sh <b>/tx81z <rompath> <steal-b> 34
SCENE=mono PANEL=panel_mono_rr5.lua sh $T/run.sh <b>/tx81z <rompath> <mono-b> 37
python3 $T/envelope.py 30.1028,32.0031 4,10,1 <mono-a> <mono-b>
```

| ファイル | 役割 |
|---|---|
| `build_mame.sh` | MAME の木の `3rdparty/ymfm/src` に ymfm の src を写し、`SUBTARGET=tx81z` で組んで実行物を写す（Qt のデバッガは外す） |
| `mkromset.py` | ファームの像（.bin か zip の中身。名前は問わず CRC で見分ける）から `tx81z.zip` を作る。HD44780 の文字 ROM が無ければ 0 で埋めたものを置く（LCD の表示にしか効かない。MAME はチェックサム違いを警告する） |
| `mkmidi.py` | 試験の MIDI ファイル（チャンネル 1）。場面は 3 つ。`notes`：1 音ずつ 4 つ、4 音の和音、速い連打 12 回。`steal`：8 音を押さえて 9 音目に、鳴っているチャンネルを横取りさせる（ポリのモードでは、押したままの鍵盤を打ち直しても空いた次のチャンネルに行く）。`mono`：モノのモードで、離して 0.05 秒後と、離したのと同じ刻みに押し直す。MAME の midiin は MIDI ファイルを起動の 10 秒後から流し、記録した回ではファイルの半分の速さで流した（ファイルの t 秒は起動から約 10 + 2t 秒） |
| `opzlog.lua` | MAME の autoboot の script。YM2414 への書き込み、変わったときのステータス、MIDI の受信、LCD への書き込み、パネルの操作を `opzlog.txt` に書く |
| `panel.lua`・`panel_cfg.lua` | パネルのボタンを時刻表どおりに押す。NVRAM が空の TX81Z は、ユーティリティのモード、マスターボリューム 0、空の音色（TL が全部 FFh）で起きるので、マスターボリュームを上げ、「Init Voice?」で音色を初期化する |
| `panel_mono_rr5.lua` | `panel_cfg.lua` の手順に続けて、初期化した音色のキャリア（出力 90 のオペレータ）の RR を 15 から 5 に下げ、Function の Poly Mode をモノにする（`mono` の場面用。最初のキーオンが 1 音、リリースがゆっくりになる） |
| `run.sh` | ファーム v1.6 を窓も音の出力も無しで走らせ、`opzlog.txt` と `out.wav` を残す。環境変数 `SCENE` で `mkmidi.py` の場面を、`PANEL` でパネルの手順のファイルを選ぶ。`-sound none` では録った音が 0 になるので、SDL の dummy の出口で `-sound sdl` にする。前の回の NVRAM は消す |
| `judge.py` | 回ごとに、オペレータのビット付きの `$08`、`$14`、ステータスの bit5 を数え、キーオンの要求（`$20`〜`$27` に bit6）ごとに、割り込みの中の `$08` でのキーオンまでの時間、音の立ち上がり、300ms の左右の大きさを並べる |
| `envelope.py` | 指定した時刻の前後の大きさ（4ms の RMS）を、回ごとに列にして並べる。割り込みの中の `$08` でのキーオンの行に印を付ける。1 音だけ鳴る `mono` の場面で、打ち直しの前の下ろし方を見る |
| `lcd.py` | `opzlog.txt` から LCD の 2 行の表示を組み立てる |
| `fwscan.py` | 各版のファームで、IRQ1 の処理の命令の並び（ステータスの bit5、bit4-2 のチャンネル、`$08` への `$78`\|ch、`$14` への 40h）を探す |

確かめたこと（2026-12-07、MAME master `a7ae6bd`、Linux の GCC 15.2、ファーム v1.6。`plan.md` §7）：

- 上流の ymfm（`81aec25`）では、オペレータのビット付きの `$08` は 0 回、ステータスの bit5 も 0 回で、ファームの割り込みの処理は
  走らない。D の枝（`ce26054`）と `main` では、キーオンの要求 20 回すべてで割り込みの処理が `$08` でキーオンし、上流と 0.2dB 以内の
  大きさで鳴る
- このリポジトリに置いた版の道具で、romset、組み直し（ymfm の 9 ファイルだけ、実行物は前と同じ）、上流と D の走行と判定を
  通しで走らせ、同じ数字が出た
- 打ち直し（`steal`・`mono`）：D の版では、ファームが鳴っているチャンネルを RR 14 で下ろしきってから割り込みの中でキーオンする
  （横取りで要求から 7.3〜8.9ms、静かなチャンネルは 3.2〜4.2ms。モノで離してすぐ押し直すと、約 7ms で無音まで下がってから鳴る）。
  上流の版は下ろさずに鳴り続け、パネルで RR 5 にした音色もノートオフの後 23ms 以内に無音になる。D と `main`（E を含む）は記録も
  WAV もバイト単位で同じ。場面を足した後の版でも、3 つの場面を走らせて同じ数字が出た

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
