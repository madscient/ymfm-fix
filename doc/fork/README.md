# doc/fork — このフォークの文書

本リポジトリは [aaronsgiles/ymfm](https://github.com/aaronsgiles/ymfm) の非公式のフォーク。
ここには上流に無い、このフォークの作業の文書を置く。読者は開発者と AI。
作業の規則はルートの `CLAUDE.md`。

## 文書一覧

| パス | 役割 | 読者 |
|---|---|---|
| `CLAUDE.md`（ルート） | 作業の規則 | AI |
| `doc/fork/README.md`（本書） | 事実と索引。上流との関係、枝、参照実装と資料 | 開発者・AI |
| `doc/fork/plan.md` | 作業計画。我々が上流に出した issue の修正計画、決定、未決、見送り、経緯 | 開発者・AI |
| `doc/fork/upstream-review.md` | 上流のオープンな issue と PR の評価 | 開発者・AI |
| `doc/fork/tests/` | 比較の道具（ymfm と参照実装を同じ書き込み列で並べる）。組み方と一覧は `doc/fork/tests/README.md` | 開発者・AI |
| `doc/fork/LICENSE` | `doc/fork/tests/` の道具のライセンス（MIT）。文書は対象外 | 開発者 |
| `doc/fork/.gitattributes` | `.sh` と `hooks/` を LF に固定する（Windows の作業ツリーから `sh` で走らせるため） | 開発者 |
| `doc/fork/hooks/commit-msg` | コミットの文面の上流の issue・PR の番号と URL を止めるフック。`.git/hooks/` に写して使う | 開発者・AI |

## 上流から来た文書

上流の文書は、ルートの `README.md` の冒頭を除いて触らない。

| パス | 役割 | フォークでの扱い |
|---|---|---|
| `README.md` | 上流の表紙。ymfm を組み込む開発者向けの説明（対応チップ、使い方、精度の方針） | 冒頭に、フォークである旨と上流との違いを足した。それ以外は上流のまま |
| `GeneralInfo.md` | FM 音源の系統と仕組みの一般的な解説 | 情報リソース。触らない |
| `LICENSE` | BSD-3-Clause | 触らない |
| `examples/` | 使用例（`buildall`、`vgmrender`）。`adpcmtest` は上流の PR #40 で入ったもので、hyano/opna-analyze の実機の試験を ymfm で走らせる | 触らない |

## 上流との関係

| | |
|---|---|
| 上流 | https://github.com/aaronsgiles/ymfm（remote 名 `upstream`） |
| 分岐の起点 | `81aec25`（2026-07-27。2026-11-30 の時点で上流の `main` と同じ） |
| 作業ブランチ | `main` |
| ライセンス | BSD-3-Clause（上流と同じ） |

上流はタグを持たない（**確認済み**：2026-11-30 に `git ls-remote --tags` が何も返さなかった）。

### クローンを作ったら

次はクローンごとの設定で、リポジトリには入らない。

```sh
git remote add upstream https://github.com/aaronsgiles/ymfm.git
git config remote.upstream.tagOpt --no-tags
git remote set-url --push upstream DISABLED   # 上流へ誤って push しない
gh repo set-default madscient/ymfm-fix        # remote が 2 つあると、gh は既定を聞くか上流を選ぶ
cp doc/fork/hooks/commit-msg .git/hooks/commit-msg   # コミットの文面の上流の番号を止める（CLAUDE.md §3）
```

### 追従はマージで行う

`main` には上流の `main` をマージで取り込む。`main` の履歴は書き換えない。

```sh
git fetch upstream main
git merge-tree --write-tree --name-only main upstream/main   # 衝突するファイルがあれば 2 行目から出る
git merge upstream/main
```

**前提**：我々の直しは上流のコードを変える。上流が同じ直しを別の形で取り込むと、同じ行を両側が
変えた形になって衝突する。そのときは上流の形に寄せ、`plan.md` の経緯に書く。

### 枝の役割

| 枝 | 起点 | 載せるもの |
|---|---|---|
| `main` | — | 上流 + 我々の直し + `CLAUDE.md`・`doc/fork/`・`README.md` の冒頭 |
| 直しの枝 | `upstream/main` | 直し 1 件（上流の issue 1 件）ぶんのコードだけ。上流への PR はこの枝から出す。`main` にはマージで入れる |
| 上流の PR を取り込むとき | — | PR の head のコミットを `main` にマージで入れる。マージの文面には番号を `#` 無しで書く（「pull request 40」） |

直しの枝の名前は `fix/<チップ>-<主題>`（例 `fix/opz-fine`）。PR を出すと上流から見える。
上流に取り込まれた直しの枝は、ローカルと origin から消す（`plan.md` §3）。中身は `main` にある。

上流の PR の head は `git fetch upstream refs/pull/<番号>/head:refs/remotes/upstream-pr/<番号>` で取る。

`main` に取り込んだ上流の PR（#40・#82 は 2026-11-30、#97 は 2026-12-28）：

| PR | head | 評価 | 上流 |
|---|---|---|---|
| [#40](https://github.com/aaronsgiles/ymfm/pull/40) ADPCM-B の改修 | `37d0112` | `upstream-review.md` の #40 | 取り込み済み（`e57300f`。`main` に入れた） |
| [#82](https://github.com/aaronsgiles/ymfm/pull/82) YM2612 のデータポートとバンク | `791a191` | `upstream-review.md` の #82 | 取り込み済み（`2255753`。取り込んだのは作者が手直しした後の版 `587bfdf` で、`main` に入れるとき衝突を上流の側で解いた） |
| [#97](https://github.com/aaronsgiles/ymfm/pull/97) CSM のキーオンを次の標本で離す | `a4911ab` | `upstream-review.md` の #97 | 取り込み済み（`2c66880`。同じ差分。`main` に入れた） |

上流がこれらを取り込んだら、`upstream/main` を `main` にマージで入れ、ルートの `README.md` の冒頭の「Differences from upstream」から外す。

上流の PR の head をマージで入れておくと、上流がその PR をマージコミットで取り込んだときは同じコミットなので
追従で重ならない。squash やリベースで取り込まれたときは別のコミットになるが、中身が同じなら、`upstream/main` を入れても木は
変わらない（#40 で確かめた。`plan.md` §7 の 2026-12-07）。

## 参照実装と資料

**どれもリポジトリに取り込まない**（`CLAUDE.md` §5）。版は、日付の無いものは 2026-11-30 に比較に使ったもの。

| 参照 | 版 | ライセンス | 対象 |
|---|---|---|---|
| [nukeykt/Nuked-OPN2](https://github.com/nukeykt/Nuked-OPN2) | `335747d` | LGPL-2.1+ | YM2612・YM3438 |
| [nukeykt/Nuked-OPM](https://github.com/nukeykt/Nuked-OPM) | `f209e6e` | LGPL-2.1+ | YM2151 |
| [nukeykt/Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3) | `765ec96` | LGPL-2.1+ | YMF262。タイマーとステータスを持たない |
| [nukeykt/Nuked-OPL2-Lite](https://github.com/nukeykt/Nuked-OPL2-Lite) | `f3209b0` | LGPL-2.1+ | YM3812。OPL のタイマーの参照に使った |
| [nukeykt/Nuked-OPLL](https://github.com/nukeykt/Nuked-OPLL) | `1269cf5` | GPL-2.0+ | YM2413 系 |
| [nukeykt/YM2414-LLE](https://github.com/nukeykt/YM2414-LLE) | `8f41d04` | GPL-2.0 | YM2414。ダイショットから起こしたゲート単位の模型 |
| [nukeykt/YM3812-LLE](https://github.com/nukeykt/YM3812-LLE) | `a61c464` | GPL-2.0+ | YM3812。ダイショットから起こしたゲート単位の模型。テストレジスタの読解と、`opl_test_cmp` の相手に使った |
| [nukeykt/YMF262-LLE](https://github.com/nukeykt/YMF262-LLE) | `152ee10` | GPL-2.0+ | YMF262。同上 |
| [nukeykt/YM2203-LLE](https://github.com/nukeykt/YM2203-LLE) | `817387f` | GPL-2.0+ | YM2203。模型の種類は同じ。テストレジスタの読解に使った（2026-12-28） |
| [nukeykt/YM2608-LLE](https://github.com/nukeykt/YM2608-LLE) | `7a2aca7` | GPL-2.0+ | YM2608・YM2610・YM2612。同上 |
| [nukeykt/YMF276-LLE](https://github.com/nukeykt/YMF276-LLE) | `485fb53` | GPL-2.0+ | YMF276・YM3438。同上 |
| [digital-sound-antiques/emu2413](https://github.com/digital-sound-antiques/emu2413) | `a1d5120`（ソースの表記は v1.6.4）。YM2420 は `cfcf038`（v1.7.1、2026-12-28） | MIT | YM2413 系 |

ライセンスは、手元のクローンの `LICENSE` とソースの冒頭で見た（**確認済み（読解）**）。

資料：

- Y8950 Application Manual（#76・#77 の本文に引用がある）
- YM2151・YM2413・Y8950・YMF278B のアプリケーションマニュアルの、速さごとの減衰時間の表（`plan.md` §1.12 の Q1）。YM2608 と YM3438 のマニュアルは、レジスタの章から後ろにこの表が無い
- "EG differences between OPL and OPLL"
  https://sites.google.com/site/undocumentedsoundchips/undocumented-tips/adsr-behavior-of-opll-series
- sr4「FM音源 OPZのレジスタ解析」 http://sr4.sakura.ne.jp/fmsound/opz.html（`ymfm_opz.cpp` が参照しているページ）
- TX81Z の回路図（SH1/SH2 から YM3012 を経て出力端子まで）
- YM2164 の実チップの測定の記録（madscient/NukedEngine の `docs/CHANGELOG.md`、`3fe18ad`）
  https://github.com/madscient/NukedEngine/blob/3fe18ad/docs/CHANGELOG.md
- YM2164 と YM2151 の違い（MSX Assembly Page） http://map.grauw.nl/resources/sound/yamaha_ym2164.php
- YM2420 のレジスタの表（「YM2420の解析結果」） https://madscient.hatenablog.jp/entry/2013/07/10/032236
- MAME 0.226 の `src/devices/sound/` の `ym2151.cpp`・`fm.cpp`・`fm2612.cpp`（GPL-2.0+）。ymfm に替わる前のコードで、オペレータの間の 1 標本の遅れ（`plan.md` §1.12 の Q8）を読むのに使った
- YM2420 の配置と、emu2413 への対応の説明 https://github.com/digital-sound-antiques/emu2413/pull/23

実チップの試験の道具と手順は [madscient/FMEngineTest](https://github.com/madscient/FMEngineTest) の `dev/hwtest/`。

## 我々が上流に出した issue

各 issue の内容、根拠、ymfm を直接動かして再現する方法の正本は
[madscient/YMEngine](https://github.com/madscient/YMEngine) の `doc/UPSTREAM.md`。ここには写さない。

| issue | 主題 |
|---|---|
| [#76](https://github.com/aaronsgiles/ymfm/issues/76) | ADPCM-B の ROM/RAM 選択がホストから見えない。Y8950 の `$08` bit1 |
| [#77](https://github.com/aaronsgiles/ymfm/issues/77) | Y8950 の `$0F` の読み出し |
| [#78](https://github.com/aaronsgiles/ymfm/issues/78) | YM2413 の EG |
| [#20](https://github.com/aaronsgiles/ymfm/issues/20#issuecomment-7253172053)（返事） | YM2414 のキーオン |
| [#80](https://github.com/aaronsgiles/ymfm/issues/80) | YM2414 の出力の選び方、`$30` の bit1-0、キーオン時の EG |
| [#81](https://github.com/aaronsgiles/ymfm/issues/81) | YM2414 の FINE |

修正の計画は `plan.md` §1。
