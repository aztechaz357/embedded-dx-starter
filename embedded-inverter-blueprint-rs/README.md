# embedded-inverter-blueprint-rs

[![CI](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml)
[![Pages](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml/badge.svg)](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/pages.yml)

汎用インバータ模擬ソフトウェアの **Rust 版** です。
[C 言語版（embedded-inverter-blueprint-c）](../embedded-inverter-blueprint-c/) と同じ仕様・同じレイヤードアーキテクチャ（app → middleware → hal → hardware ＋ library）で実装し、
**シミュレーション結果の CSV は C 言語版と 1 バイト残らず一致**します（CI の `just parity` で毎回確認しています）。

- 🌐 公開サイト: **https://aztechaz357.github.io/embedded-dx-starter/rs/**
  - [設計書（cargo doc + Mermaid）](https://aztechaz357.github.io/embedded-dx-starter/rs/docs/)
  - [カバレッジ（cargo-llvm-cov）](https://aztechaz357.github.io/embedded-dx-starter/rs/coverage/)

## 設計書

| 文書 | 内容 |
|---|---|
| [ソフトウェアアーキテクチャ設計書](docs/design/architecture-design.md) | 要求、層構成、クラス図、状態遷移図、アクティビティ図、シーケンス図、タイミングチャート、設計判断の記録 |
| [テスト設計書](docs/design/test-design.md) | テストレベル、テスト技法（境界値・状態遷移・デシジョンテーブル）、全テストケース、合格基準、要求とテストの対応表 |

GitHub 上でも Mermaid の図がそのまま表示されます。Pages では [設計書ビューア](https://aztechaz357.github.io/embedded-dx-starter/rs/design/) で読めます。

## シミュレーション波形

0.1 s で 50 Hz 運転開始 → 50 Hz/s で加速（V/f = 4 V/Hz、200 V でクリップ）→ 1.5 s で負荷抵抗を 20 Ω → 5 Ω に急減 → 電流が 15 A を超えた状態が 3 周期続いた周期で `FAULT` に遷移してゲート遮断（1 周期だけのノイズでは止めない）。

![Simulation waveform](docs/metrics/waveform.png)

## C 言語版との比較

| 観点 | C 言語版 | Rust 版 |
|---|---|---|
| ビルド / パッケージ | CMake（層ごとのライブラリ）＋ FetchContent | Cargo Workspace（ライブラリ 11 個 ＋ 実行ファイル 3 つ） |
| 依存ルールの強制 | `target_link_libraries` の include 伝播（グローバル include なし）＋ ctest の `#include` の検査 | 各クレートの `[dependencies]` だけで決まる。宣言していないクレートを `use` すると `error[E0432]`。`[dependencies]` 自体も `tests/static_architecture.rs` で検査する |
| HAL の抽象化 | 関数ポインタ構造体＋ `void *ctx` | `trait HalInverter` |
| DI | 実行時（関数ポインタ経由の間接呼び出し） | ジェネリクス `InverterApp<P: InverterPort>`・`InverterIo<H: HalInverter>` による静的ディスパッチ（インライン化され、間接呼び出しなし） |
| 状態 | `enum` ＋ `switch`（網羅漏れは警告止まり） | `enum InverterState` ＋ `match`（網羅漏れはコンパイルエラー） |
| 標準ライブラリ非依存 | ctest で上位層の `<stdio.h>` などを検査 | `#![no_std]`。CI で `thumbv7em-none-eabihf`（Cortex-M4F）向けにクロスビルド |
| メモリ安全性 | MISRA-C や静的解析で補う | `unsafe_code = "forbid"`（レジスタを操作するボードとファームウェアだけ、理由を書いた unsafe を許す） |
| テスト | GoogleTest（C++）＋ Fake HAL | 標準の `#[test]` ＋ `FakeHal`（呼び出し回数を記録）、`proptest` による性質ベーステスト |
| カバレッジ | gcovr（行・関数・分岐） | cargo-llvm-cov（リージョン・関数・行、分岐は nightly）→ HTML / lcov |
| フォーマット | clang-format | rustfmt（`cargo fmt --all -- --check`） |
| 静的解析 | cppcheck | clippy（`-D warnings`） |
| 設計書 | Doxygen ＋ Graphviz ＋ Mermaid | cargo doc ＋ Mermaid v11（`docs/mermaid-header.html`） |
| 波形描画 | `scripts/plot_waveform.py`（PEP 723、`uv run`） | 同じスクリプトを共用 |
| カバレッジの結果 | 行・関数・分岐 100% | リージョン・関数・行・分岐 100%（どちらも library・app・middleware・HAL の実装。テストの件数は、[C 言語版](../embedded-inverter-blueprint-c/docs/design/test-design.md#21-件数)と [Rust 版](docs/design/test-design.md#21-件数)のテスト設計書にある） |

## 構成

```text
embedded-inverter-blueprint-rs/
├── Cargo.toml                 # Workspace（lint 設定を共通化）
├── crates/
│   ├── 01_app/               inv_app               状態遷移・制御ループ（no_std）→ middleware, library
│   ├── 02_middleware/        inv_middleware        V/f・ベクトル制御・過電流判定・inverter_io（no_std）→ hal, library
│   ├── 03_hal/               inv_hal               trait HalInverter（no_std）→ なし
│   ├── 03_hal_sim/           inv_hal_sim           模擬インバータ → hal, hardware_sim
│   ├── 03_hal_stm32/         inv_hal_stm32         実機の三相 PWM（no_std、embedded-hal）→ hal, library
│   ├── 03_hal_nucleo_g474re/ inv_hal_nucleo_g474re 評価ボード（no_std）→ hal_stm32, hardware_stm32
│   ├── 04_hardware_sim/      inv_hardware_sim      RL 一次遅れ模擬モータ・仮想 PMSM → なし
│   ├── 04_hardware_stm32/    inv_hardware_stm32    レジスタと CPU の周辺回路への入口（no_std）→ なし
│   ├── library/              inv_library           共通の数学関数（no_std）→ なし
│   ├── command/              inv_command           指令の解析（no_std、PC と実機で共用）→ なし
│   ├── firmware/             nucleo_g474re (bin)   評価ボードのファームウェア（no_std）→ app, middleware, hal_*, command
│   ├── firmware_tune/        nucleo_g474re_tune (bin) 調整用のファームウェア。ソースは firmware と共用（no_std）→ firmware と同じ, tune
│   ├── tune/                 inv_tune              設定値と変数の指令（no_std、調整用だけ）→ app, middleware
│   └── app_main/             sim_inv (bin)         DI の組み立てとシナリオ実行 → app, middleware, hal_sim, command
├── docs/
│   ├── mermaid-header.html    # cargo doc で Mermaid を描画するヘッダ
│   ├── metrics/waveform.png
│   └── site/index.html        # Pages の /rs/ トップ
├── scripts/plot_waveform.py
├── .vscode/settings.json      # Coverage Gutters（target/lcov.info）
└── justfile
```

```mermaid
flowchart TB
    MAIN["System: main<br/>app_main・firmware"]
    APP["Application 層<br/>01_app"]
    MW["Middleware 層<br/>02_middleware"]
    HAL["HAL 層<br/>03_hal・03_hal_*"]
    HW["Hardware 層<br/>04_hardware_*"]
    LIB["System: Library<br/>library"]
    MAIN --> APP
    MAIN --> MW
    MAIN --> HAL
    APP --> MW
    MW --> HAL
    HAL --> HW
    APP --> LIB
    MW --> LIB
    HAL --> LIB
```

各層の中のコンポーネントは次のとおりです。main と Library への線は、上の図と同じなので省いています。図の矢印は「使う」向きで、点線は HAL のインタフェースを実装していることを表します。

```mermaid
flowchart TB
    subgraph L1["Application 層 inv_app"]
        APP["InverterApp<br/>V/f 制御の制御周期"]
        AVEC["VectorApp<br/>ベクトル制御の制御周期"]
        CORE["InverterCore<br/>Stop / Run / Fault・保護"]
        TASK["ControlTask<br/>割り込みとの共有"]
    end
    subgraph L2["Middleware 層 inv_middleware"]
        VF["ControlVf・OcFilter<br/>ランプ / V/f / 過電流判定"]
        VEC["vector<br/>ベクトル制御"]
        PARAM["param<br/>設定値の検査"]
        IO["InverterIo・VecInverterIo<br/>計測 / 電圧の指令 / 遮断"]
    end
    subgraph L3["HAL 層"]
        HAL["inv_hal<br/>トレイト HalInverter"]
        SIMI["inv_hal_sim<br/>模擬インバータ"]
        STM["inv_hal_stm32<br/>実機の三相 PWM"]
        BOARD["inv_hal_nucleo_g474re<br/>評価ボード"]
    end
    subgraph L4["Hardware 層"]
        SIM["inv_hardware_sim<br/>模擬モータ"]
        REG["inv_hardware_stm32<br/>レジスタ・CPU の周辺回路"]
    end
    TASK --> APP
    APP --> CORE
    AVEC --> CORE
    CORE --> VF
    APP --> VF
    APP --> IO
    AVEC --> VEC
    AVEC --> VF
    AVEC --> IO
    VF --> PARAM
    VEC --> PARAM
    IO -->|呼び出し| HAL
    HAL -.-|実装| SIMI
    HAL -.-|実装| STM
    STM ---|PWM・ADC を渡す| BOARD
    SIMI --> SIM
    BOARD --> REG
```

## 使い方

前提: [rustup](https://rustup.rs/)（`rustfmt`・`clippy`・`llvm-tools-preview`）、[cargo-llvm-cov](https://github.com/taiki-e/cargo-llvm-cov)、[just](https://github.com/casey/just)、[uv](https://github.com/astral-sh/uv)。
`just parity` には C 言語版をビルドするための CMake と C コンパイラも必要です。

```sh
rustup component add rustfmt clippy llvm-tools-preview
rustup target add thumbv7em-none-eabihf
cargo install cargo-llvm-cov --locked
just setup-nightly   # 分岐カバレッジ（just cov-branch）を計測するときだけ。既定の stable は変わらない
```

| コマンド | 内容 |
|---|---|
| `just run` | シミュレーションを実行し、CSV（`time_s,state,freq_hz,voltage_v,current_a`）を標準出力へ |
| `just test` | 全レベルのテスト（`cargo test --workspace`） |
| `just test-component` / `test-integration` / `test-system` / `test-acceptance` | テストレベルごとに実行 |
| `just fmt` / `just fmt-check` | rustfmt による整形 / 違反検知 |
| `just lint` | `cargo clippy --workspace --all-targets -- -D warnings` |
| `just cov` | `target/llvm-cov/html/index.html` と `target/lcov.info` を生成 |
| `just cov-branch` | 分岐カバレッジを計測し、100% でなければ失敗。`target/llvm-cov-branch/html/index.html` を生成（事前に `just setup-nightly`） |
| `just wave` | `docs/metrics/waveform.png` を生成 |
| `just docs` | `target/doc/inv_app/index.html` を生成（Mermaid 図入り） |
| `just nostd` | no_std 層を Cortex-M4F 向けにクロスビルド |
| `just stm32` | NUCLEO-G474RE のファームウェアをビルド（下記） |
| `just parity` | C 言語版と Rust 版の出力（CSV と指令の返事）が完全一致するか確認 |
| `just all` | fmt-check → lint → test → cov → wave → docs |
| `just clean` | `cargo clean` |

### ファームウェアと仮想評価ボード（NUCLEO-G474RE）

`crates/firmware` は、制御ロジックと HAL 層の実機の実装を NUCLEO-G474RE で動くファームウェアに組み立てたものです（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)）。
端子・UART の指令・CSV の形式は C 言語版と同じで、[仮想評価ボード](../tools/virtual-board/) で同じテストを行います。

```sh
just stm32                                                  # target/thumbv7em-none-eabihf/release/nucleo_g474re
cd ../tools/virtual-board && just install && just test-rs   # 仮想評価ボードで自動テスト（Linux / WSL2）
```

`just stm32` は、設定値を動作中に変えられる**調整用のファームウェア** `nucleo_g474re_tune` も作ります（`just test-rs-tune` で自動テスト、`just run-rs-tune` で実時間で動かす）。仮想評価ボードだけで使い、**実機には書き込まないでください**。使い方は[仮想評価ボードの README](../tools/virtual-board/README.md) にあります。

**実機では未確認**です。設計と注意点は [アーキテクチャ設計書](docs/design/architecture-design.md) の 4.2〜4.4 節にあります。

### 実時間モード（波形表示ツール向け）

C 言語版と同じく、`--realtime` を付けると制御周期（10 ms）ごとに実時間に合わせて 1 行ずつ出力し、行ごとに flush します。
オプションなしの出力は今までどおりで、`just parity` の結果も変わりません。

```sh
cargo run -q --bin sim_inv -- --realtime                 # 標準シナリオ（2.5 s）を実時間で出力
cargo run -q --bin sim_inv -- --realtime --duration 10   # 10 s 続ける（0 なら Ctrl+C で止めるまで）
```

起動オプションの解析は [crates/app_main/src/options.rs](crates/app_main/src/options.rs)、行の到着間隔のテストは [crates/app_main/tests/system_realtime.rs](crates/app_main/tests/system_realtime.rs) にあります。

### 指令（運転・停止・異常リセット・負荷抵抗）

C 言語版と同じ形式で、実時間モードでは標準入力から 1 行 1 指令（`run <Hz>` / `stop` / `reset` / `load <Ω>` / `torque <N·m>` / `quit`）を受け付け、次の制御周期の始めに反映します。
`--manual` で標準シナリオなしにでき、`--commands <ファイル>` で時刻付きの指令ファイル（1 行に「<時刻 s> <指令>」）を使えます。

```sh
cargo run -q --bin sim_inv -- --realtime --manual --duration 0
cargo run -q --bin sim_inv -- --commands ../embedded-inverter-blueprint-c/scenarios/overload-recovery.txt --duration 5
```

`just parity` は、標準シナリオに加えて C 言語版の `scenarios/overload-recovery.txt` でも、C 言語版と CSV が 1 バイト残らず一致することを確かめます（SPEC-SIM-008）。
指令の解析は [crates/command](crates/command/src/lib.rs)、反映は [crates/app_main/src/command.rs](crates/app_main/src/command.rs) にあります。

### 設定値と変数を動作中に扱う

`params`・`set` で設定値を、`vars`・`watch`・`period` で変数を、シミュレーションを止めずに見たり変えたりできます。形式と返事は C 言語版と同じで、[C 言語版の README](../embedded-inverter-blueprint-c/README.md#設定値と変数を動作中に扱う) に一覧があります。波形表示ツールの画面からも使えます。

```sh
cargo run -q --bin sim_inv -- --commands ../embedded-inverter-blueprint-c/scenarios/tune-accel.txt --duration 1
cargo run -q --bin sim_inv -- --control vector --commands ../embedded-inverter-blueprint-c/scenarios/watch-vector.txt --duration 0.5
```

C 言語版と返事や変数の行も一致することを `just parity` で確かめます（SPEC-PARAM-012）。実装は [crates/app_main/src/debug.rs](crates/app_main/src/debug.rs)（設定値）と [crates/app_main/src/watch.rs](crates/app_main/src/watch.rs)（変数）・[crates/app_main/src/monitor.rs](crates/app_main/src/monitor.rs)（信号の一覧と選択を持つ Monitor オブジェクト）、値の範囲の検査は [crates/02_middleware/src/param.rs](crates/02_middleware/src/param.rs) です。

VS Code では [Coverage Gutters](https://marketplace.visualstudio.com/items?itemName=ryanluker.vscode-coverage-gutters) が `just cov` の結果をエディタのガターに表示します。

## C 言語版と同じ結果になる理由

- 状態遷移・ランプ・電圧クリップ・過電流判定（`|i| > 15 A`、しきい値ちょうどは正常）・前進オイラー積分を、演算の順序も含めて C 言語版と同じに書いています。
- C 言語版は単精度（`float`）、Rust 版は仕様どおり倍精度（`f64`）で計算していますが、出力は同じ書式（`%.2f` / `{:.2}`、電流は小数 3 桁）に丸めるため、このシナリオでは丸めた後の値がすべて一致します。精度の差は小数点以下 4〜6 桁目以降に収まっています。`set` で V/f 制御の設定値に割り切れない値（例: 33.3）を入れると、最後の 1 桁が違うことがあります。ベクトル制御は両方とも単精度なので、違いは出ません。
- 結果: 1.09 s で 50 Hz / 200 V に到達し、定常 10 A。1.51 s に 13.000 A、1.52 s に 15.700 A でしきい値を超え、3 周期目の 1.54 s（20.317 A）で `FAULT`。
