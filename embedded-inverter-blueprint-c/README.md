# embedded-inverter-blueprint-c

組込み C 開発のモダン化（DX）を提案するための、ミニマムモデルケース
「**汎用インバータ模擬ソフトウェア**」です。
PC 上で動く模擬モータを使って、レイヤード設計・TDD・カバレッジ計測・設計書自動生成までを
**完全無料・企業利用 OK の OSS だけ** で一気通貫に回せることを示します。

## 目的

- 物理フォルダ分割 + CMake ターゲットで **層間の依存方向を機械的に強制** する
- HAL を関数ポインタで抽象化し、**依存性注入（DI）** で実機のインバータと模擬インバータを差し替える
- GoogleTest + gcovr で **TDD とカバレッジ（行 / 分岐）** を日常化する
- Doxygen + Graphviz + Mermaid で **コードから設計書を自動生成** する

## 設計書

| 文書 | 内容 |
|---|---|
| [ソフトウェアアーキテクチャ設計書](docs/design/architecture-design.md) | 要求、層構成、クラス図、状態遷移図、アクティビティ図、シーケンス図、タイミングチャート、設計判断の記録 |
| [テスト設計書](docs/design/test-design.md) | テストレベル、テスト技法（境界値・状態遷移・デシジョンテーブル）、全テストケース、合格基準、要求とテストの対応表 |
| [制御を 1 ms・5 ms・10 ms のタスクに分ける設計](docs/design/rtos-task-split.md) | ASP3 を使うファームウェアの、処理の分け方と、過電流と判定する回数の理由 |
| [デバッグツールの設計](docs/design/debug-tool.md) | 波形を見ながら変数と設定値を変える機能、仮想モータの負荷・外乱・故障、テストシナリオの設計 |
| [MISRA C:2012 の検査と逸脱一覧](docs/design/misra-deviations.md) | 検査の対象、直さない指摘とその理由、検査の限界 |
| [SEI CERT C の検査と逸脱一覧](docs/design/cert-deviations.md) | 検査の対象、直さない指摘とその理由、調べられるルールの範囲 |

GitHub 上でも Mermaid の図がそのまま表示されます。Pages では [設計書ビューア](https://aztechaz357.github.io/embedded-dx-starter/design/) で読めます。

## アーキテクチャ（4 層 ＋ Library）

```text
layers/
├── 01_app/            [Application 層] 制御方式に共通の状態遷移（STOP/RUN/FAULT）と保護、制御方式ごとの制御周期の処理
├── 02_middleware/     [Middleware 層]  加減速ランプ・V/f・ベクトル制御・過電流判定（純粋ロジック）、inverter_io（HAL の呼び出し）
├── 03_hal/            [HAL 層]
│   ├── include/       HalInverter（関数ポインタ + ctx）のインタフェース
│   ├── sim/           模擬インバータ（PC 用の実装）
│   ├── stm32/         実機 STM32G4 の実装（TIM1 の相補 PWM・ADC による電流計測・ゲート遮断）
│   └── nucleo_g474re/ ボード（クロック・ピン・UART・割り込み）
└── 04_hardware/       [Hardware 層]
    ├── sim/           RL 一次遅れ模擬モータ・仮想 PMSM（オイラー法）
    └── stm32/         STM32G474 のレジスタの定義（CMSIS）への入口
library/               [Library]         共通の数学関数と定数
app_main/・firmware/   [main]            DI とシミュレーション実行 / 評価ボードのファームウェア
```

| 層 | CMake ターゲット | 参照できる層 | 責務 |
|---|---|---|---|
| Application | `layer_app`（STATIC） | middleware, library | 状態遷移と制御周期処理の統括 |
| Middleware | `layer_middleware`（STATIC） | hal のインタフェース, library | 加減速ランプ・V/f 演算・過電流判定・ベクトル制御（副作用のない純粋ロジック）と、HAL を呼ぶ `inverter_io` |
| HAL | `layer_hal`（INTERFACE） | なし | ハードウェア抽象インタフェースの定義 |
| HAL | `layer_hal_sim`（STATIC） | hal のインタフェース, hardware | PC 用の模擬インバータ（HAL の実装） |
| HAL | `layer_hal_stm32`（STATIC） | hal のインタフェース, hardware, library | 実機 STM32G4 の PWM・電流計測・ゲート遮断（HAL の実装） |
| HAL | `layer_hal_board`（STATIC） | `layer_hal_stm32`, hardware | NUCLEO-G474RE のクロック・ピン・UART・割り込み |
| Hardware | `layer_hardware_sim`（STATIC） | なし | PC 用の模擬モータと仮想 PMSM |
| Hardware | `layer_hardware_stm32`（INTERFACE） | なし（CMSIS） | STM32G474 のレジスタの定義への入口 |
| Library | `layer_library`（STATIC） | なし | 共通の数学関数と定数 |
| main | `sim_inv`・`nucleo_g474re`（実行ファイル） | app, middleware, hal | DI とシナリオ実行・UART の操作と記録 |

許可されていない `#include`（例：Application 層から `hal_inverter.h`）は include パスが見えないため
コンパイルエラーになります。include パスだけでは防げない依存は `ctest` の `arch.layer_dependencies` が検査します。
`library`・`01_app`・`02_middleware`・`03_hal/include` は `<stdbool.h>` 以外の標準ヘッダ禁止で、
`ctest` の `arch.no_stdlib_in_upper_layers` が検査します。詳細は [docs/architecture.md](docs/architecture.md)。

## 使用ツールとライセンス

すべて無料・商用 / 企業利用可能な OSS です。

| ツール | 用途 | ライセンス |
|---|---|---|
| GCC / MinGW-w64 (MSYS2 UCRT64) | C/C++ コンパイラ・gcov | GPL-3.0（ランタイム例外付き。生成物に制約なし） |
| CMake / CTest | ビルド・テスト実行 | BSD-3-Clause |
| Ninja（Windows 推奨） | ビルドジェネレータ | Apache-2.0 |
| just | タスクランナー | CC0-1.0 |
| GoogleTest v1.15.2 | テスト（FetchContent で取得） | BSD-3-Clause |
| CMSIS Core / Device G4（STM32 のレジスタ定義。FetchContent で取得） | 実機の HAL のビルド・テスト | Apache-2.0 |
| asp3_core（TOPPERS/ASP3。FetchContent で取得） | リアルタイム OS を使うファームウェア（`rtos/`） | TOPPERS ライセンス（無償。配布には著作権の表示などの条件あり） |
| Arm GNU Toolchain（`arm-none-eabi-gcc`） | 実機の HAL のクロスビルド | GPL-3.0（ランタイム例外付き。生成物に制約なし） |
| gcovr（`uvx` で実行） | カバレッジレポート（HTML / LCOV） | BSD-3-Clause |
| uv / uvx | Python ツール実行 | Apache-2.0 / MIT |
| Doxygen | 設計書生成 | GPL-2.0（生成ドキュメントに制約なし） |
| Graphviz | 呼び出し / include グラフ | EPL-1.0 |
| Mermaid v11 | 構造図・状態遷移図・シーケンス図 | MIT |
| clang-format (LLVM) | コードフォーマッタ | Apache-2.0 with LLVM Exception |
| Cppcheck | 静的解析 | GPL-3.0（解析対象コードに制約なし） |
| matplotlib | 波形グラフ生成（`uv run` で自動導入） | PSF 互換（matplotlib License） |
| GitHub Actions / Pages | 設計書・カバレッジの自動公開 | 公開リポジトリは無料 |
| VS Code + Coverage Gutters | エディタ上のカバレッジ表示 | MIT |

## セットアップ

### WSL2 (Ubuntu)

```bash
sudo apt install -y build-essential cmake doxygen graphviz clang-format cppcheck
curl -LsSf https://astral.sh/uv/install.sh | sh   # uv / uvx
uv tool install rust-just                          # just
```

### Windows (MSYS2 UCRT64 / PowerShell)

```bash
# MSYS2 UCRT64 シェルで
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,doxygen,graphviz,just,clang-tools-extra,cppcheck}
```

PowerShell から使う場合は `C:\msys64\ucrt64\bin` を PATH に追加し、
uv（`winget install astral-sh.uv`）を導入してください。Windows では justfile が
`CMAKE_GENERATOR=Ninja` を既定にします（環境変数で上書き可）。

## 実行手順

```bash
just run        # ビルドして模擬インバータを実行（CSV を標準出力）
just test       # 全レベルのテストをビルド・実行（レベルごとには just test-component / test-integration / test-system / test-acceptance）
just stm32      # NUCLEO-G474RE のファームウェアをビルド（要 gcc-arm-none-eabi / libnewlib-arm-none-eabi / libstdc++-arm-none-eabi-newlib）
just asp3       # リアルタイム OS（ASP3）を使うファームウェアをビルド（調整用は just asp3-tune）
just tsan       # 割り込みとメイン処理のデータ競合の検査（ThreadSanitizer、Linux 専用）
just cov        # カバレッジ計測 → build-cov/html/index.html, build-cov/lcov.info
just wave       # シミュレーション波形 → docs/metrics/waveform.png
just docs       # 設計書生成 → build-docs/html/index.html（Doxygen コメントのない関数・引数・戻り値があれば失敗）
just fmt        # clang-format で layers/・app_main/・firmware/ を整形
just fmt-check  # フォーマット違反の検知（違反があれば失敗）
just lint       # cppcheck による静的解析と、MISRA C:2012・SEI CERT C の検査（警告があれば失敗）
just misra      # MISRA C:2012 の検査だけ（報告は build/misra-report.txt）
just cert       # SEI CERT C の検査だけ（clang-tidy の cert-*。報告は build/cert-report.txt）
just charts     # 進捗 4 種チャートを metrics/history.csv から再描画（オフライン）
just charts-live  # GitHub Projects から当日分を取得して再描画（GH_TOKEN / PROJECT_URL 必須）
just site       # GitHub Pages 用の _site/ を組み立て（cov / wave / docs の後）
just all        # fmt-check → lint → test → cov → wave → docs
just clean      # build / build-cov / build-docs / _site を削除
```

`just run` の出力例（`time_s,state,freq_hz,voltage_v,current_a`）:

```text
0.10,RUN,0.50,2.00,0.000        # 0.1 s 運転開始（50 Hz/s で加速）
1.09,RUN,50.00,200.00,9.750     # 50 Hz 到達・200 V クリップ
1.51,RUN,50.00,200.00,13.000    # 1.5 s 負荷急変（20 Ω → 5 Ω）
1.52,RUN,50.00,200.00,15.700    # 15 A 超え（過電流 1 周期目。ノイズかもしれないので運転を続ける）
1.54,FAULT,0.00,0.00,20.317     # 過電流が 3 周期続いた → FAULT ＆ ゲート遮断
```

### HAL 層の実機の実装（STM32G4）

`layers/03_hal/stm32` は、app・middleware を変えずに実機の PWM と ADC を使うための HAL の実装です（[#40](https://github.com/aztechaz357/embedded-dx-starter/issues/40)）。
クロック・ピンの設定、スタートアップ、割り込みの登録はボードごとに違うため、`layers/03_hal/nucleo_g474re`（ボード）と `firmware/` に分けています。使い方は [stm32_inverter.h](layers/03_hal/stm32/include/stm32_inverter.h)、設計と注意点はアーキテクチャ設計書の 4.2 節を参照してください。

### ファームウェアと仮想評価ボード（NUCLEO-G474RE）

`firmware/` は、HAL 層の実機の実装と制御ロジックを NUCLEO-G474RE で動くファームウェアに組み立てたものです（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)）。
評価ボードがなくても、[仮想評価ボード](../tools/virtual-board/)（Renode で動く基板と誘導電動機）で、実機に書き込むのと同じファイルを動かせます。

```sh
just stm32                                        # build-stm32/bin/nucleo_g474re.elf・.bin
cd ../tools/virtual-board && just install && just test   # 仮想評価ボードで自動テスト（Linux / WSL2）
```

`just stm32` は、設定値を動作中に変えられる**調整用のファームウェア** `nucleo_g474re_tune.elf` も作ります。仮想評価ボードだけで使い、**実機には書き込まないでください**。実機用の `nucleo_g474re.elf` は、設定値を変える指令を断ります。使い方は[仮想評価ボードの README](../tools/virtual-board/README.md) にあります。

UART（115200 bps）の入出力は実時間モードと同じ形式で、`run <Hz>` / `stop` / `reset` のほかに、制御周期のジッタを出す `timing` と、計測をやり直す `timing reset` があります。
**実機では未確認**です。実機で確かめる手順は [テスト設計書](docs/design/test-design.md) の 10 章にあります。

### リアルタイム OS（ASP3）を使うファームウェア

リアルタイム OS の TOPPERS/ASP3 のタスクで、上のファームウェアと同じ制御を、1 ms（保護の判定）・5 ms（加減速と電圧の計算）・10 ms（記録）に分けて動かします。過電流を早く見つけて止めるためです。詳しくは [rtos/README.md](rtos/README.md)、用語の意味は[用語集](../GLOSSARY.md) を参照してください。

```bash
just asp3                                      # ビルドする
cd ../tools/virtual-board && just test-asp3    # 仮想評価ボードで、制御とタスクの周期を確かめる
```

### 実時間モード（波形表示ツール向け）

`--realtime` を付けると、計算を一気に終えずに制御周期（10 ms）ごとに実時間に合わせて 1 行ずつ出力し、行ごとに flush します。
リアルタイム波形表示ツール（[#44](https://github.com/aztechaz357/embedded-dx-starter/issues/44)）が標準出力を読んで表示するためのモードです。
オプションなしの出力は今までどおりで、Rust 版との CSV 一致（`just parity`）も変わりません。

```sh
./build/bin/sim_inv --realtime                 # 標準シナリオ（2.5 s）を実時間で出力
./build/bin/sim_inv --realtime --duration 10   # 10 s 続ける（0 なら Ctrl+C で止めるまで）
./build/bin/sim_inv --help                     # 使い方
```

要求・仕様は SPEC-SIM-005 / 006、テストは `tests/component/test_sim_options.cpp`（起動オプション）と `tests/system/test_sim_realtime.cpp`（行が 10 ms ごとに届くこと）です。

### 指令（運転・停止・異常リセット・負荷抵抗）

実時間モードでは、標準入力から 1 行 1 指令を受け付け、次の制御周期の始めに反映します（波形表示ツールの操作パネルが使います）。
形式は Rust 版と同じです。形式の違う指令は無視し、理由を標準エラーに出します。

| 指令 | 意味 |
|---|---|
| `run <Hz>` | 目標周波数を指定して運転（0 より大きく 400 以下。FAULT 中は無視） |
| `stop` | 減速して停止 |
| `reset` | FAULT をリセットして STOP へ（電流が過電流しきい値より大きいままだと、すぐ FAULT に戻る） |
| `load <Ω>` | シミュレーションの負荷抵抗を変える（0.1〜1000。ただし、抵抗 × 0.01 ÷ インダクタンスが 1 を超えると計算が発散するので断る。標準のインダクタンス 0.5 H では 50 まで）。V/f 制御だけ |
| `torque <N·m>` | シミュレーションの負荷トルクを変える（0〜10）。ベクトル制御（`--control vector`）だけ |
| `quit` | 終了する |

```sh
./build/bin/sim_inv --realtime --manual --duration 0   # 標準シナリオなし。指令を打ち込んで動かす
# 時刻付きの指令ファイル（1 行に「<時刻 s> <指令>」）で、決まった手順を一気に計算する
./build/bin/sim_inv --commands scenarios/overload-recovery.txt --duration 5
```

[scenarios/](scenarios/) に指令ファイルの例があります。`standard.txt` はオプションなしと同じ CSV を、`overload-recovery.txt` は過電流 → 異常リセット → 再運転 → 停止の CSV を出します。
Rust 版も同じ指令ファイルから同じ CSV を出します（`just parity` で確かめます）。
要求・仕様は SPEC-SIM-007 / 008、実装は `app_main/sim_command.c`（解析・反映・指令ファイル）と `app_main/sim_input.c`（標準入力を読むスレッド）、テストは `tests/component/test_sim_command.cpp`・`tests/integration/test_sim_command_apply.cpp`・`tests/system/test_sim_realtime.cpp` です。

### 設定値と変数を動作中に扱う

指令の `params` と `set` で設定値を、`vars` と `watch` で変数を、シミュレーションを止めずに見たり変えたりできます（Rust 版も同じ形式です）。返事は `#` で始まる行で、標準出力の CSV の行の間に出ます。

| 指令 | 返事 |
|---|---|
| `params` | `# param <名前> <今の値> <最小> <最大> <単位> <any か stop>` を設定値の数だけ、最後に `# end params`。`stop` は STOP のときだけ変えられる値 |
| `set <名前> <値>` | `# ok set <名前> <新しい値> <時刻 s>`、断ったときは `# error set <名前> <理由>` |
| `vars` | `# var <名前> <単位> <種類>` を信号の数だけ、次に `# max <同時に選べる数>`、最後に `# end vars`。種類は `digital`（ディジタル信号）・`analog`（アナログ信号）・`variable`（変数） |
| `watch <名前>,<名前>,…` | `# ok watch …`。以後、CSV の行の次に `@<時刻 s>,<値>,<値>,…` を出す（32 個まで。一覧のすべてを選べる）。断ったときは `# error watch <理由>` |
| `period <ms>` | `# ok period <ms>`。`@` の行を出す間隔を 10 ms（既定）か 1 ms にする。1 ms はベクトル制御だけで、`@` の行は CSV の行の間にも出る |
| `watch off` | `# ok watch off`。`@` の行を止める |

制御方式は `set control_mode 1`（ベクトル制御）と `set control_mode 0`（V/f 制御）で、STOP のときだけ切り替えられます。切り替えると新しい CSV のヘッダが出て、信号の選択は消えます。

過電流しきい値（`oc_threshold_a`）・判定回数（`oc_trip_count`）・電圧の上限（`max_voltage_v`）・q 軸電流の上限（`iq_max_a`）は、STOP のときだけ、起動したときの値より安全な側にだけ変えられます。変えた値は保存されず、起動し直すと元に戻ります。

```sh
./build/bin/sim_inv --commands scenarios/tune-accel.txt --duration 1   # 加速の途中で加減速レートを変える
./build/bin/sim_inv --commands scenarios/watch-vars.txt --duration 1   # 目標周波数などを CSV と一緒に出す
./build/bin/sim_inv --control vector --commands scenarios/watch-vector.txt --duration 0.5   # q 軸電流などを 1 ms ごとに出す
./build/bin/sim_inv --control vector --commands scenarios/watch-all.txt --duration 0.5   # すべての信号を 1 ms ごとに出す
./build/bin/sim_inv --commands scenarios/switch-control.txt --duration 2   # 停止中に制御方式を切り替える
./build/bin/sim_inv --commands scenarios/debug-replies.txt --duration 1   # 一覧と、断られる指令の返事を一通り出す
```

要求・仕様は SPEC-PARAM-001〜013、実装は `app_main/sim_debug.c`・`app_main/sim_watch.c`・`app_main/monitor.c`（信号の一覧と選択を持つ Monitor オブジェクト）と `layers/02_middleware/src/control_param.c`、テストは `tests/integration/test_sim_debug.cpp`・`test_sim_watch.cpp` などです。設計は [docs/design/debug-tool.md](docs/design/debug-tool.md) にあります。

## シミュレーション波形（過電流トリップ検証）

`just wave` が `sim_inv` の CSV を [scripts/plot_waveform.py](scripts/plot_waveform.py)
（PEP 723 インラインメタデータ付き。`uv run` が matplotlib を自動導入）に渡して生成します。
上段は周波数と出力電圧（2軸）、下段は電流と過電流しきい値 15 A（赤破線）で、
FAULT 区間は背景を薄い赤で表示しています。

![シミュレーション波形](docs/metrics/waveform.png)

## プロジェクト進捗ダッシュボード

GitHub Projects (v2) のステータス件数（Todo / In Progress / In Review / Done）を
[daily-metrics.yml](../.github/workflows/daily-metrics.yml) が毎日 JST 08:00 に収集して
[metrics/history.csv](metrics/history.csv) に追記し、
[scripts/generate_charts.py](scripts/generate_charts.py) で 4 種のチャートを再生成して自動コミットします。
計画期間とバッファは [metrics/config.yaml](metrics/config.yaml) で設定します。

| バーンダウン | バーンアップ |
|:---:|:---:|
| ![Burndown](docs/metrics/burndown.png) | ![Burnup](docs/metrics/burnup.png) |
| **累積フロー図 (CFD)** | **フィーバーチャート** |
| ![CFD](docs/metrics/cfd.png) | ![Fever](docs/metrics/fever.png) |

- **バーンダウン**: 残作業（総スコープ − 完了）の実績と、開始日〜目標日の理想線
- **バーンアップ**: 完了数と総スコープ。スコープ追加（途中の増加）が一目で分かる
- **CFD**: 下から Done → In Review → In Progress → Todo の積み上げ。帯の太りはボトルネックの兆候
- **フィーバーチャート**: 横軸＝進捗率、縦軸＝バッファ消費率（計画に対する遅延日数 ÷ バッファ日数）。緑＝安全・黄＝注意・赤＝危険。詳しくは[見方と作り方](docs/fever-chart.md)

### アイテム別の進捗（今日・今週どれだけ進めればよいか）

サブ Issue を持つ Issue（親 Issue）を 1 行ずつ「アイテム」として、計画と実績を毎朝この表に自動で書き込みます
（Pages のトップページと [docs/metrics/item-progress.md](docs/metrics/item-progress.md) にも同じ表が出ます）。

<!-- item-progress:start -->
**基準日: 2027-01-02（朝の時点）**

| No. | アイテム | 担当者 | 開始日 | 完了予定日 | 累計 計画 | 累計 実績 | 差 | 日次 計画 | 日次 実績 | 次の1日で必要 | 週次 計画 | 週次 実績 | 次の1週で必要 | Action |
|---:|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---:|---|
| 1 | [#1](https://github.com/aztechaz357/embedded-dx-starter/issues/1) C 版インバータ模擬ソフトウェア（4 層アーキテクチャ） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 2 | [#6](https://github.com/aztechaz357/embedded-dx-starter/issues/6) Rust 版（C 版と CSV 完全一致） | @aztechaz357 | 2026-12-13 | 2026-12-13 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 3 | [#10](https://github.com/aztechaz357/embedded-dx-starter/issues/10) アーキテクチャ設計書・テスト設計書 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 4 | [#14](https://github.com/aztechaz357/embedded-dx-starter/issues/14) 要求仕様（USDM）とトレーサビリティの自動生成 | @aztechaz357 | 2026-12-14 | 2026-12-14 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 5 | [#18](https://github.com/aztechaz357/embedded-dx-starter/issues/18) テストの拡充（テスト設計書 9 章の追加候補） | @aztechaz357 | 2026-12-15 | 2026-12-18 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 6 | [#24](https://github.com/aztechaz357/embedded-dx-starter/issues/24) 過電流フィルタ（連続 N 回超過でトリップ） | @aztechaz357 | 2026-12-21 | 2026-12-25 | 100.0% | 100.0% | 🟢 +0.0 | +0.0 | +0.0 | +0.0 | +80.0 | +0.0 | +0.0 | - |
| 7 | [#29](https://github.com/aztechaz357/embedded-dx-starter/issues/29) CI に MISRA-C チェックを追加 | @aztechaz357 | 2026-12-24 | 2026-12-28 | 100.0% | 100.0% | 🟢 +0.0 | +33.3 | +0.0 | +0.0 | +100.0 | +0.0 | +0.0 | - |
| 8 | [#32](https://github.com/aztechaz357/embedded-dx-starter/issues/32) ベクトル制御の追加 | @aztechaz357 | 2027-01-04 | 2027-01-29 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 9 | [#39](https://github.com/aztechaz357/embedded-dx-starter/issues/39) 実機ドライバ層（STM32）の追加 | @aztechaz357 | 2027-02-01 | 2027-02-19 | 0.0% | 80.0% | 🟢 +80.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 10 | [#44](https://github.com/aztechaz357/embedded-dx-starter/issues/44) リアルタイム波形表示エンジニアリングツール（Python） | @aztechaz357 | 2027-02-22 | 2027-03-12 | 0.0% | 100.0% | 🟢 +100.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | +0.0 | - |
| 11 | [#87](https://github.com/aztechaz357/embedded-dx-starter/issues/87) [Epic] 波形を見ながら変数を選び、値を変えられるデバッグツール | - | - | - | - | 100.0% | 日付が未入力 | - | +0.0 | - | - | +0.0 | - | - |

差: 🟢 計画どおりか先行 / 🟡 10 ポイント未満の遅れ / 🔴 10 ポイント以上の遅れ。計画は営業日（土日・祝日・設定した休日を除く）で計算。日次・週次の実績は前の営業日（5 営業日前）の記録があるときに出ます。
<!-- item-progress:end -->

<details>
<summary>表の見方・入力するもの</summary>

親 Issue とサブ Issue の両方を Project に入れ、親 Issue の行に **開始日**（Date）・**完了予定日**（Date）・**Action**（Text）を入力します。
親の進捗率は、末端のサブ Issue（さらにサブ Issue を持たないもの）の 完了した見積 / 全体の見積 で計算します
（**見積 (人日)** が 1 件も無ければ件数で計算。親 Issue 自身が完了していれば 100%）。

| 区分 | 列 | 意味 |
|---|---|---|
| | No. / アイテム / 担当者 / 開始日 / 完了予定日 | 親 Issue の情報 |
| **累計** | 計画 | 開始日〜完了予定日の営業日に直線で計画を引いたとき、今日の朝に到達しているべき進捗率 |
| | 実績 | 今の進捗率 |
| | 差 | 実績 − 計画。🟢 計画どおりか先行 / 🟡 10 ポイント未満の遅れ / 🔴 10 ポイント以上の遅れ |
| **日次** | 計画 | 計画線の 1 営業日分の伸び（例: 20 営業日なら +5.0） |
| | 実績 | 前の営業日からの伸び |
| | 次の1日で必要 | 次の 1 営業日で計画線に追いつくのに必要な伸び（次の営業日の朝の計画 − 今の実績） |
| **週次** | 計画 / 実績 / 次の1週で必要 | 日次と同じ計算を 5 営業日で行ったもの |
| | Action | 親 Issue の「Action」フィールドの内容 |

- 計画は営業日で計算します（土日・日本の祝日・[metrics/config.yaml](metrics/config.yaml) の `extra_holidays` を除く）
- 日次・週次の実績は、前の営業日（5 営業日前）の記録が残っているときに出ます。アイテム別の記録は直近 15 日分だけ [metrics/item_history.csv](metrics/item_history.csv) に保存します
- フィールド名が違う場合は `metrics/config.yaml` の `item_progress.fields` を書き換えてください

</details>

> 2026-12-14 にダミーデータを消し、[GitHub Projects「embedded-dx-starter 開発ロードマップ」](https://github.com/users/aztechaz357/projects/11) の実データで収集を始めました。
> 表とチャートは GitHub Pages の [進捗ページ](https://aztechaz357.github.io/embedded-dx-starter/progress/) でも確認できます。

## イシュー駆動開発と GitHub 連携

1. Issue は **機能追加・改善** フォーム（対象レイヤー選択・受入条件必須）で起票する
2. Issue / PR は [project-auto-add.yml](../.github/workflows/project-auto-add.yml) により GitHub Projects へ自動追加される
3. 最新の `main` から feature ブランチを切って開発する（[開発のルール](../CONTRIBUTING.md)）
4. PR は [テンプレート](../.github/PULL_REQUEST_TEMPLATE.md) に沿って `Closes #<番号>` を書き、[CI](../.github/workflows/ci.yml)（`just all`）の通過を確認してマージする
5. マージで Issue がクローズされ、Projects 上で Done に移動 → 翌朝のチャートに反映される

**初期設定（初回のみ）** — このリポジトリでは手順 1・2 は済んでいます（[Project 11](https://github.com/users/aztechaz357/projects/11)）

1. GitHub Projects (v2) を作成し、Status 列を `Todo` / `In Progress` / `In Review` / `Done` にする（既定の 3 列に **In Review** を追加）
   - アイテム別の進捗表を使う場合は、フィールド **開始日**（Date）・**完了予定日**（Date）・**Action**（Text）・**見積 (人日)**（Number、任意）も追加する
2. Project の **Workflows** で標準ワークフロー **Item closed → Done**（あわせて **Pull request merged → Done**）を ON にする
3. classic PAT（スコープ: `project`, `public_repo`。private リポジトリなら `repo`）を作成し、リポジトリの **Settings → Secrets and variables → Actions → Secrets** に `ADD_TO_PROJECT_PAT` として登録する
   - 画面ごとの詳しい手順は [ルートの README の「GitHub Projects 連携の設定」](../README.md#token-setup) を参照
4. 同じ画面の **Variables** に `PROJECT_URL`（例: `https://github.com/users/<ユーザー名>/projects/<番号>`）を登録する
   - 2 つのワークフロー（project-auto-add / daily-metrics）はこの 1 つの変数を共有するため、YAML の書き換えは不要です
   - 未登録の間、project-auto-add はスキップされ、daily-metrics は history.csv だけからチャートを描き直します
5. **Actions → Daily project metrics → Run workflow** で初回の収集を手動実行して確認する

## 品質ゲート（フォーマット・静的解析）

- `.clang-format`：LLVM スタイルベース、4 スペースインデント、関数ブレース改行（clang-format 18 で検証）
- `just fmt-check` / `just lint` は違反があると非 0 で終了するため、CI やコミット前チェックにそのまま使えます
- `just lint` は cppcheck の MISRA アドオンも実行し、[逸脱一覧](docs/design/misra-deviations.md)にない指摘が 1 件でもあれば失敗します
- clang-tidy の `cert-*` チェックで SEI CERT C も検査し、[逸脱一覧](docs/design/cert-deviations.md)にない指摘があれば失敗します
- ツールのパスは環境変数 `CLANG_FORMAT` / `CPPCHECK` / `CLANG_TIDY` で差し替えられます

## GitHub Pages への自動公開

`main` ブランチへの push（または手動実行）で
[.github/workflows/pages.yml](../.github/workflows/pages.yml) が
`just cov` → `just wave` → `just docs` → `just site` を実行し、Rust 版・要求仕様書・動画のページを足して、次の構成で公開します。

| パス | 内容 |
|---|---|
| `/` | ランディングページ（設計書・カバレッジへのリンクと最新波形） |
| `/docs/` | Doxygen 設計書 |
| `/coverage/` | gcovr カバレッジレポート |
| `/metrics/` | 波形などのチャート画像 |
| `/design/` | アーキテクチャ設計書・テスト設計書・MISRA C と CERT C の逸脱一覧 |
| `/progress/` | 進捗（アイテム別の表と 4 種のチャート） |
| `/spec/` | 要求仕様書・仕様書・トレーサビリティマトリクス |
| `/animations/` | 動作の説明アニメーション |
| `/rs/` | Rust 版の設計書・カバレッジ・波形 |

**初期設定（初回のみ）** — このリポジトリでは手順 1・2 は済んでいます（[Project 11](https://github.com/users/aztechaz357/projects/11)）

1. GitHub のリポジトリで **Settings → Pages** を開く
2. **Build and deployment → Source** を **GitHub Actions** に切り替える
3. `main` へ push するか、**Actions → Publish docs & coverage to GitHub Pages → Run workflow** で手動実行する
4. 完了後、`https://<ユーザー名>.github.io/<リポジトリ名>/` で閲覧できます

VS Code では [Coverage Gutters](https://marketplace.visualstudio.com/items?itemName=ryanluker.vscode-coverage-gutters)
拡張が `build-cov/lcov.info` を自動監視し、ガターとルーラーにカバレッジを色分け表示します。
