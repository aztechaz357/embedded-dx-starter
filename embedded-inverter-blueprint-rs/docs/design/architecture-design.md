# ソフトウェアアーキテクチャ設計書 — embedded-inverter-blueprint-rs

| 項目 | 内容 |
|---|---|
| 対象 | `embedded-inverter-blueprint-rs`（汎用インバータ模擬ソフトウェア、Rust 2021） |
| 版 | 1.0（2026-12-14） |
| 関連文書 | [テスト設計書](test-design.md) / [C 言語版アーキテクチャ設計書](../../../embedded-inverter-blueprint-c/docs/design/architecture-design.md) / cargo doc（`just docs`） |

---

## 1. 目的と範囲

本書は、C 言語版と同じ仕様の汎用インバータ模擬ソフトウェアを Rust で実装した `embedded-inverter-blueprint-rs` について、構造と振る舞いを定義する。
対象は Cargo Workspace の次のクレートである。

- `inv_app`（制御方式に共通の本体 `inverter_core`（`InverterCore`）と、制御周期の割り込みを扱う `control_task`（4.3 節）と、ベクトル制御の `vector`（`VectorApp`）を含む）
- `inv_middleware`（ベクトル制御 `vector`（7.5 節）、インバータの入出力 `inverter_io`、設定値の検査 `param` を含む）
- `inv_hal`（HAL のトレイト）
- `inv_hal_sim`（PC 用の模擬インバータ）
- `inv_hal_stm32`（実機の三相 PWM。4.2 節）
- `inv_hal_nucleo_g474re`（評価ボード。4.4 節）
- `inv_hardware_sim`（PC 用の模擬モータと、ベクトル制御用の仮想 PMSM `pmsm`。7.5 節）
- `inv_hardware_stm32`（レジスタと CPU の周辺回路への入口）
- `inv_library`（共通の数学関数と定数）
- `inv_command`（指令の解析。PC と実機で共用）
- `inv_tune`（設定値と変数の指令。調整用のファームウェアだけが使う）
- `app_main`（実行ファイル `sim_inv`）、`inv_firmware`（実行ファイル `nucleo_g474re`。4.4 節）、`inv_firmware_tune`（実行ファイル `nucleo_g474re_tune`。4.4 節）

振る舞い（状態遷移・制御周期の処理・出力 CSV）は C 言語版と同一である。本書では、Rust で実現方法が変わる部分を中心に記述する。

## 2. 要求事項

要求と仕様は C 言語版と共通で、USDM 形式で `spec/usdm/*.yaml` に書いている。Rust 版での実現方法が C 言語版と異なるのは、REQ-ARCH-02（`inv_app`・`inv_middleware`・`inv_hal`・`inv_library` を `no_std` とする。10 章）と REQ-SIM-02（CSV が C 言語版とバイト単位で一致する。テスト設計書の ST-10・ST-11）である。SPEC-CMD-009（範囲外の状態値）は、Rust では列挙型の値が範囲外にならないため対象外とする。

<!-- usdm:requirements:start -->
| ID | 要求 | 仕様 | 状態 |
|---|---|---|---|
| REQ-CMD-01 | インバータは、上位からの指令に従ってモータを運転・停止できること | — | ✅ 実装済 0.1.0 |
| 　REQ-CMD-01-01 | 運転指令を受けたら運転を開始すること | SPEC-CMD-001, SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004 | ✅ 実装済 0.1.0 |
| 　REQ-CMD-01-02 | 停止指令を受けたら減速して停止すること | SPEC-CMD-005, SPEC-CMD-006 | ✅ 実装済 0.1.0 |
| REQ-CMD-02 | インバータの運転状態を外部から把握できること | SPEC-CMD-007, SPEC-CMD-008, SPEC-CMD-009 | ✅ 実装済 0.1.0 |
| REQ-VF-01 | モータに加える電圧を周波数に比例させること（V/f 一定） | SPEC-VF-001, SPEC-VF-002, SPEC-VF-003, SPEC-VF-004 | ✅ 実装済 0.1.0 |
| REQ-VF-02 | 出力周波数を急変させず、なめらかに加減速すること | SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008 | ✅ 実装済 0.1.0 |
| REQ-VEC-01 | 三相の電流と電圧を、回転子に固定した d 軸・q 軸の量に変換し、元に戻せること | SPEC-VEC-001, SPEC-VEC-002, SPEC-VEC-003, SPEC-VEC-004 | ✅ 実装済 0.9.0 |
| REQ-VEC-02 | d 軸・q 軸の電流を、それぞれの目標に追従させること | SPEC-VEC-005, SPEC-VEC-006, SPEC-VEC-007, SPEC-VEC-008 | ✅ 実装済 0.9.0 |
| REQ-VEC-03 | 回転速度を運転指令の周波数に追従させること | SPEC-VEC-011, SPEC-VEC-013 | ✅ 実装済 0.9.0 |
| REQ-VEC-04 | 制御方式を V/f 制御とベクトル制御から選べ、保護と状態遷移は同じものを使うこと | SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012, SPEC-VEC-014, SPEC-VEC-015, SPEC-VEC-016, SPEC-VEC-017, SPEC-VEC-023, SPEC-VEC-022 | ✅ 実装済 0.9.0 |
| REQ-VEC-05 | ベクトル制御を、PC 上の仮想モータと組み合わせて閉ループで確かめられること | SPEC-VEC-018, SPEC-VEC-019, SPEC-VEC-020, SPEC-VEC-021 | ✅ 実装済 0.9.0 |
| REQ-PROT-01 | 過電流からインバータとモータを保護すること | SPEC-PROT-001, SPEC-PROT-002, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-009, SPEC-PROT-010 | ✅ 実装済 0.1.0 |
| REQ-PROT-02 | 異常停止の後、意図せず運転を再開しないこと | — | ✅ 実装済 0.1.0 |
| 　REQ-PROT-02-01 | 異常停止の状態を維持すること | SPEC-PROT-006, SPEC-PROT-007 | ✅ 実装済 0.1.0 |
| 　REQ-PROT-02-02 | 操作者が明示的に解除したときだけ復帰すること | SPEC-PROT-008 | ✅ 実装済 0.1.0 |
| REQ-PROT-03 | 電流の計測に乗ったノイズで、誤って異常停止しないこと | SPEC-PROT-011, SPEC-PROT-012 | ✅ 実装済 0.2.0 |
| REQ-ARCH-01 | ハードウェアを交換しても制御ロジックをそのまま再利用できること | SPEC-ARCH-001 | ✅ 実装済 0.1.0 |
| REQ-ARCH-02 | 層の依存関係が崩れないことを機械的に保証すること | SPEC-ARCH-002, SPEC-ARCH-003 | ✅ 実装済 0.1.0 |
| REQ-SIM-01 | 実機がなくても PC 上で制御の振る舞いを確認できること | SPEC-SIM-001, SPEC-SIM-002 | ✅ 実装済 0.1.0 |
| REQ-SIM-02 | シミュレーション結果を他のツールで分析できること | SPEC-SIM-003, SPEC-SIM-004 | ✅ 実装済 0.1.0 |
| REQ-SIM-03 | 実行中のシミュレーションの経過を、外部のツールから実時間で観測できること | SPEC-SIM-005, SPEC-SIM-006 | ✅ 実装済 0.5.0 |
| REQ-SIM-04 | 実行中のシミュレーションに、外部から指令と条件の変更を与えられること | SPEC-SIM-007, SPEC-SIM-008 | ✅ 実装済 0.5.0 |
| REQ-TOOL-01 | 運転中の制御の振る舞いを、その場で波形として確認できること | — | ✅ 実装済 0.5.0 |
| 　REQ-TOOL-01-01 | 周波数・電圧・電流・状態を、同じ時間軸で見比べられること | SPEC-TOOL-001, SPEC-TOOL-002 | ✅ 実装済 0.5.0 |
| 　REQ-TOOL-01-02 | 見たい範囲に絞って観察できること | SPEC-TOOL-003, SPEC-TOOL-004 | ✅ 実装済 0.5.0 |
| 　REQ-TOOL-01-03 | 異常が起きた瞬間の波形を見逃さないこと | SPEC-TOOL-005 | ✅ 実装済 0.5.0 |
| REQ-TOOL-02 | シミュレータと実機を、同じツールで観測できること | SPEC-TOOL-006, SPEC-TOOL-007, SPEC-TOOL-008 | ✅ 実装済 0.5.0 |
| REQ-TOOL-03 | ツールの画面から運転を操作できること | SPEC-TOOL-009, SPEC-TOOL-010 | ✅ 実装済 0.5.0 |
| REQ-TOOL-06 | 波形を見ながら、動作中の設定値を調整できること | SPEC-TOOL-015, SPEC-TOOL-016, SPEC-TOOL-017 | ✅ 実装済 0.9.0 |
| REQ-TOOL-07 | 見たい変数を画面で選んで、波形に出せること | SPEC-TOOL-018, SPEC-TOOL-019, SPEC-TOOL-020, SPEC-TOOL-021 | ✅ 実装済 0.9.0 |
| REQ-TOOL-08 | 評価ボードにつないだときも、シミュレータと同じ操作で変数を選び、設定値を変えられること | SPEC-TOOL-022 | ✅ 実装済 0.9.0 |
| REQ-TOOL-09 | 過電流で止まる直前の様子を、1 ms の細かさで見られること | SPEC-TOOL-023, SPEC-TOOL-024 | ✅ 実装済 0.9.0 |
| REQ-TOOL-10 | 仮想評価ボードにつないだまま、モータの負荷と外乱を画面から変えられること | SPEC-TOOL-025, SPEC-TOOL-026, SPEC-TOOL-027, SPEC-TOOL-028, SPEC-TOOL-035 | ✅ 実装済 0.9.0 |
| REQ-TOOL-11 | UML の図で設計したテストシナリオを、仮想評価ボードとシミュレータで実行できること | SPEC-TOOL-029, SPEC-TOOL-030, SPEC-TOOL-031, SPEC-TOOL-032, SPEC-TOOL-033, SPEC-TOOL-034, SPEC-TOOL-050 | ✅ 実装済 0.9.0 |
| REQ-TOOL-20 | よくある動かし方を、図を書かずに選ぶだけで試せること | SPEC-TOOL-051, SPEC-TOOL-052 | ✅ 実装済 0.9.0 |
| REQ-TOOL-12 | オシロスコープやメモリハイコーダと同じ使い方で、波形を観測できること | SPEC-TOOL-036, SPEC-TOOL-037, SPEC-TOOL-038, SPEC-TOOL-039, SPEC-TOOL-040 | ✅ 実装済 0.9.0 |
| REQ-TOOL-13 | 制御の流れの図を見ながら、途中の信号の波形を観測できること | SPEC-TOOL-041, SPEC-TOOL-042 | ✅ 実装済 0.9.0 |
| REQ-TOOL-04 | 観測した波形を残し、後から見直せること | SPEC-TOOL-011, SPEC-TOOL-012 | ✅ 実装済 0.5.0 |
| REQ-TOOL-05 | 開発者が手元ですぐに使え、品質を保ったまま改良できること | SPEC-TOOL-013, SPEC-TOOL-014 | ✅ 実装済 0.5.0 |
| REQ-HW-01 | PC で確かめた制御ロジックで、三相モータを駆動できること | SPEC-HW-001, SPEC-HW-002, SPEC-HW-003, SPEC-HW-004, SPEC-HW-005, SPEC-HW-012 | ✅ 実装済 0.6.0 |
| REQ-HW-02 | モータの電流を計測できること | SPEC-HW-006, SPEC-HW-007 | ✅ 実装済 0.6.0 |
| REQ-HW-03 | 異常のときや準備ができていないときに、モータへ電圧を出さないこと | SPEC-HW-008, SPEC-HW-009, SPEC-HW-010, SPEC-HW-011, SPEC-HW-013, SPEC-HW-014, SPEC-HW-017, SPEC-HW-015, SPEC-HW-016 | ✅ 実装済 0.6.0 |
| REQ-HW-04 | 動作を変えずに、三相の電流・電圧とゲートの状態を観測できること | SPEC-HW-018 | ✅ 実装済 0.9.0 |
| REQ-TASK-01 | 制御周期を一定の間隔で動かし、間隔のずれを確かめられること | SPEC-TASK-001, SPEC-TASK-002 | ✅ 実装済 0.7.0 |
| REQ-TASK-02 | 割り込みとメイン処理が同時にデータを使っても、誤った値で制御しないこと | SPEC-TASK-003, SPEC-TASK-004, SPEC-TASK-005 | ✅ 実装済 0.7.0 |
| REQ-PARAM-01 | 動作中に、制御の設定値を変えられること | SPEC-PARAM-001, SPEC-PARAM-002 | ✅ 実装済 0.9.0 |
| REQ-PARAM-02 | 設定値を変えても、保護が弱くならないこと | SPEC-PARAM-003, SPEC-PARAM-008 | ✅ 実装済 0.9.0 |
| REQ-PARAM-03 | モータの条件を変えても、意味のある計算結果が得られること | SPEC-PARAM-004, SPEC-PARAM-005, SPEC-PARAM-010 | ✅ 実装済 0.9.0 |
| REQ-PARAM-04 | 制御の内部の変数を選んで、動作中に計測できること | SPEC-PARAM-006, SPEC-PARAM-007, SPEC-PARAM-009, SPEC-PARAM-011, SPEC-PARAM-012 | ✅ 実装済 0.9.0 |
| REQ-PARAM-05 | シミュレータを起動し直さずに、制御方式を切り替えられること | SPEC-PARAM-013 | ✅ 実装済 0.9.0 |
| REQ-FW-01 | 評価ボードで、運転・停止・保護の動作を確かめられること | SPEC-FW-001, SPEC-FW-002, SPEC-FW-003, SPEC-FW-004, SPEC-FW-007 | ✅ 実装済 0.8.0 |
| REQ-FW-02 | 実機とモータがなくても、ファームウェアの動作を確かめられること | SPEC-FW-005, SPEC-FW-006 | ✅ 実装済 0.8.0 |
| REQ-FW-03 | リアルタイム OS を使うファームウェアで、過電流を 10 ms より早く見つけて止められること | SPEC-FW-008, SPEC-FW-009, SPEC-FW-010, SPEC-FW-011 | ✅ 実装済 0.9.0 |
| REQ-FW-04 | 仮想評価ボードで、波形を見ながら設定値を調整できること | SPEC-FW-012, SPEC-FW-013, SPEC-FW-014, SPEC-FW-015, SPEC-FW-016 | ✅ 実装済 0.9.0 |

要求・理由・説明・仕様の全文は [要求仕様書（USDM）](../../../spec/generated/requirements-spec.md)、仕様ごとの実装・検証の対応は [トレーサビリティマトリクス](../../../spec/generated/traceability-matrix.md) を参照。この表は `spec/usdm/*.yaml` から自動生成している。
<!-- usdm:requirements:end -->

## 3. 設計方針

| 品質特性 | 方針 | C 言語版との違い |
|---|---|---|
| 移植性 | `inv_app`・`inv_middleware`・`inv_hal`・`inv_library` は `#![cfg_attr(not(test), no_std)]` とする。外部クレートは、割り込み禁止区間の `critical-section`（`inv_app`）だけを使う（テストだけで `proptest` を使う） | C は ctest でヘッダを検査する。Rust はクロスビルドで確かめる |
| テスト容易性 | `InverterApp<P: InverterPort>` に、HAL をつないだ `InverterIo<H>` をジェネリクスで注入する | 関数ポインタではなくトレイトを使う。型が合わない Fake はコンパイルで弾かれる |
| 保守性 | 依存は各クレートの `Cargo.toml` だけで決まる | 宣言していないクレートを `use` すると `error[E0432]` |
| 安全性 | `unsafe_code = "forbid"`。過電流判定は状態別処理より先に行い、過電流が 3 周期続いたらトリップする（1 周期だけのノイズでは止めない） | メモリ安全性をコンパイラが保証する |
| 決定性 | ヒープを使わない（`no_std` かつ `alloc` なし）。状態は `InverterApp` が所有する | 入出力と HAL を参照ではなく所有するので、寿命管理が要らない |
| 性能 | 静的ディスパッチ（単相化）。HAL 呼び出しはインライン展開できる | C は関数ポインタによる間接呼び出し |

## 4. 論理構成（Cargo Workspace）

C 言語版と同じ構成で、層はすぐ下の層だけを使う（SPEC-ARCH-002）。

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

各層の中のコンポーネントは次のとおり。main と Library への線は、上の図と同じなので省いている。図の矢印は「使う」向きで、点線は HAL のインタフェースを実装していることを表す。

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

| クレート | `[dependencies]` | `no_std` | 責務 |
|---|---|---|---|
| `inv_app` | `inv_middleware`, `inv_library`, `critical-section` | ✅ | 状態遷移と保護（制御方式に共通の `InverterCore`）と、制御周期処理の統括（V/f 制御の `InverterApp`、ベクトル制御の `vector::VectorApp`）。`ControlConfig`・`VecConfig` を再エクスポートする |
| `inv_middleware` | `inv_hal`, `inv_library` | ✅ | 加減速ランプ・V/f 演算・過電流判定・ベクトル制御（副作用のない純粋ロジック）と、HAL を呼ぶ `inverter_io` |
| `inv_hal` | なし | ✅ | `trait HalInverter`・`trait HalVectorInverter` の定義 |
| `inv_hal_sim` | `inv_hal`, `inv_hardware_sim` | — | PC 用の模擬インバータ（HAL の実装） |
| `inv_hal_stm32` | `inv_hal`, `inv_library`, `embedded-hal`, `libm` | ✅ | 実機の三相 PWM・電流計測・ゲート遮断（HAL の実装） |
| `inv_hal_nucleo_g474re` | `inv_hal_stm32`, `inv_hardware_stm32`, `embedded-hal`, `critical-section` | ✅ | NUCLEO-G474RE のクロック・ピン・UART・割り込みと、TIM1・ADC1 の接続 |
| `inv_hardware_sim` | なし | — | RL 模擬モータと仮想 PMSM |
| `inv_hardware_stm32` | `stm32g4xx-hal`, `cortex-m` | ✅ | レジスタと CPU の周辺回路への入口 |
| `inv_library` | なし | ✅ | 共通の数学関数と定数 |
| `inv_command` | なし | ✅ | 指令（`run 50`・`torque 1` など）の解析。PC と実機の main だけが使う（`load`・`torque` は PC だけで効く） |
| `app_main` | `inv_app`, `inv_middleware`, `inv_hal_sim`, `inv_command` | — | DI とシナリオの実行 |
| `inv_firmware` | `inv_app`, `inv_middleware`, `inv_hal_stm32`, `inv_hal_nucleo_g474re`, `inv_command`, `cortex-m-rt` ほか | ✅ | DI、割り込みの処理、UART での操作と記録（4.4 節） |
| `inv_tune` | `inv_app`, `inv_middleware`, `inv_hal_stm32`（観測する値の型だけ） | ✅ | 設定値と変数の指令。調整用のファームウェアだけが使う |
| `inv_firmware_tune` | `inv_firmware` と同じものと `inv_tune` | ✅ | 調整用のファームウェア（仮想評価ボードだけで使う） |

### 4.1 DIP（依存性逆転の原則）とは

**DIP** は **Dependency Inversion Principle**（依存性逆転の原則）の略で、オブジェクト指向設計の 5 原則 SOLID の「D」にあたる（Robert C. Martin が提唱）。次の 2 つを求める。

1. 上位のモジュール（方針を決める側）は、下位のモジュール（詳細を実装する側）に依存してはならない。どちらも抽象（インタフェース）に依存する。
2. 抽象は詳細に依存してはならない。詳細が抽象に依存する。

Rust 版では、抽象をトレイト `HalInverter`（`inv_hal`）で表す。

| 要素 | 役割 | 依存先 |
|---|---|---|
| `inv_app`（`InverterApp<P: InverterPort>`） | 上位：状態遷移と制御周期の方針 | Middleware 層のトレイト `InverterPort` だけを知る。`inv_hal` は `[dependencies]` に無い |
| `inv_middleware`（`InverterIo<H: HalInverter>`） | 上位：計測・電圧の指令・遮断の手順 | トレイト `HalInverter` だけを知る |
| `inv_hal`（`trait HalInverter`） | 抽象：ハードウェアに求める操作 | なし |
| `inv_hal_sim`（`SimInverter`・`SimVecInverter`） | 詳細：PC 用の模擬インバータ | トレイトを実装し、Hardware 層の模擬モータを使う |
| `inv_hal_stm32`（`Stm32Inverter`） | 詳細：実機の PWM と ADC | `impl HalInverter for Stm32Inverter` でトレイトを実装する |
| `app_main`・`inv_firmware`（`main`） | 組み立て：どの実装を使うかを決める | Application 層・Middleware 層・HAL 層。Hardware 層は直接使わない |

実行時の呼び出しは「app → middleware → HAL の実装 → Hardware」の向きだが、クレートの依存は HAL の実装から `inv_hal` へ向く。これが「依存の逆転」である（上の図の点線）。
`main` が `InverterApp::new(InverterIo::new(SimInverter::new(..)), cfg)` で実装を渡すことを **DI**（Dependency Injection：依存性の注入）と呼ぶ。DIP は依存の向きの設計原則、DI はそれを実現する手段である。

C 言語版は関数ポインタ構造体と `ctx` で実行時に差し替えるが、Rust 版はジェネリクスで型として注入する（静的ディスパッチ）。
コンポーネントテストでは `FakeHal` を、実機では STM32 の実装を、`inv_app` と `inv_middleware` を変えずに差し込める。

### 4.2 HAL 層の実機の実装 `inv_hal_stm32`

`embedded-hal` 1.0 のトレイトの上に作り、対象は STM32G474 とする（SPEC-HW-001・002・005・007〜009・011〜014・016・017）。三相の計算は C 言語版と同じ式である。

```mermaid
flowchart LR
    subgraph CTRL["制御周期"]
        TICK["app.tick()"]
        FREQ["set_frequency(app.freq_hz())"]
    end
    subgraph ISR["PWM の更新割り込み（キャリア周期ごと）"]
        UPD["on_pwm_update<br/>位相を進め、三相のデューティ比を計算"]
    end
    subgraph PORT["周辺回路（トレイト）"]
        PWM["SetDutyCycle × 3"]
        GATE["OutputPin<br/>ゲートの許可端子"]
        ADC["PhaseCurrentAdc<br/>U・V 相の AD 変換値"]
        TRIP["HardwareTrip<br/>遮断の記録"]
    end
    TICK -->|電圧の指令| UPD
    FREQ -->|周波数の指令| UPD
    TICK -->|許可 / 遮断| GATE
    UPD --> PWM
    ADC -->|電流| TICK
    TRIP -->|遮断したか| TICK
```

C 言語版との違い:

| 項目 | C 言語版 | Rust 版 | 理由 |
|---|---|---|---|
| 周辺回路 | レジスタを直接操作する | `embedded-hal` のトレイトで受け取る | マイコンを変えても、そのまま使える |
| PWM の方式・デッドタイム・AD 変換の同期・遮断信号 | `stm32_inverter` が設定する | ボードの初期化（4.4 節の `inv_hal_nucleo_g474re`）で設定する | `embedded-hal` に、これらを設定するトレイトがない |
| ゲートの遮断 | タイマの出力許可ビット（MOE） | ゲートの許可端子（`OutputPin`） | 同上。`inv_hal_nucleo_g474re` では、MOE を操作する型に `OutputPin` を実装して渡す |
| ハードウェアの遮断の記録 | レジスタを直接読む | `HardwareTrip` をこのクレートで定義する | 同上 |
| ADC | レジスタを直接読む | `PhaseCurrentAdc` をこのクレートで定義する | `embedded-hal` 1.0 で ADC のトレイトが廃止された。0.2 の `OneShot` は読むたびに変換するため、PWM に同期した計測に合わない |
| 周波数の指令 | HAL の引数で渡る | `set_frequency` で別に渡す | `HalInverter::set_pwm_voltage` の引数が電圧だけである。`inv_app` を変えずに済ませた |
| 周辺回路の故障 | 初期化のときと、運転中の AD 変換の停止を確かめる | 運転中も確かめ、電流を無限大と報告して `Fault` にする | トレイトの操作が `Result` を返す。C 言語版が運転中に確かめるのは AD 変換だけ（レジスタへの書き込みは失敗しない） |

使う前に知っておくこと:

- **周波数の渡し忘れ**: `set_frequency` を呼ばない間は 0 V になる。ただし、途中から呼ばなくなった場合は検出できず、最後の周波数のままになる。
- **過電流保護の速さ**: ソフトウェアの判定は制御周期ごとで、過電流が 3 周期続くまで待つ（ADR-10）ので、短絡のような速い過電流は、ハードウェアの遮断（ブレーキ入力）で止める。`HardwareTrip` には、その記録を読む型を渡す。
- **実機では未確認**: 波形と電流の計測は [#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43) で扱う。

### 4.3 制御周期の割り込みと共有データの保護 `inv_app::control_task`

実機では、制御周期をタイマ割り込みで動かす。`InverterApp` を `critical_section::Mutex<RefCell<…>>` に入れた `ControlTask` を `static` に置き、割り込みとメイン処理で共有する（SPEC-TASK-001〜005）。PC の `sim_inv` は割り込みを使わないため、`InverterApp` を直接使う。

```mermaid
flowchart LR
    MAIN["メイン処理<br/>運転・停止・状態の表示"]
    subgraph CS["割り込み禁止区間の中だけで触る"]
        TASK["ControlTask<br/>InverterApp ＋ ジッタの計測"]
        DRV["Stm32Inverter<br/>電圧・周波数の指令"]
        TASK -->|"InverterIo → HAL"| DRV
    end
    T["制御周期の割り込み<br/>（優先度: 低）"]
    P["PWM の更新割り込み<br/>（優先度: 高）"]
    MAIN -->|"with(…) で start / stop / 状態"| TASK
    T -->|"on_timer"| TASK
    P -->|"with(…) で on_pwm_update"| DRV
```

C 言語版との違い:

| 項目 | C 言語版 | Rust 版 |
|---|---|---|
| 排他の忘れ | コンパイルできる。`just tsan` で検査する | コンパイルエラーになる（`static` に置けるのは `Sync` な型だけ） |
| PWM の更新割り込み | 呼び出し側が `lock` / `unlock` で囲む | `Stm32Inverter` は `ControlTask` の中にあるので、`with` を通さないと触れない |
| 割り込み禁止の実装 | 関数ポインタで注入する | `critical-section` クレート。実装は `inv_hardware_stm32` が選ぶ（`cortex-m` の `critical-section-single-core`） |
| 起動の順序 | 初期化してから割り込みを許可する | 登録するまで、割り込みは何もしない |
| 周波数の受け渡し | `app_tick` の中で渡る | `on_timer` の `after_tick` で、同じ割り込み禁止区間の中で渡す |

使い方の例は、評価ボードのファームウェア [main.rs](../../crates/firmware/src/main.rs) にある。

使う前に知っておくこと:

- **PWM の更新割り込みも囲む**: `Stm32Inverter` の指令は電圧と周波数の 2 つの値なので、必ず `with` を通して触る。`with` の中から同じ `ControlTask` の関数を呼ぶとパニックになる。
- **割り込みを待たせる時間**: 制御周期の処理の間は、PWM の更新割り込みも待たされる。待つ時間の目安は `exec_max` で、キャリア周期（10 kHz なら 100 µs）より十分に短いことを実機で確かめる。
- **割り込みの抜け**: 割り込みを 1 回取りこぼすと、間隔が約 2 倍と計測される。加減速の計算は設定した周期のまま行うので、補正はしない。
- **実機では未計測**: PC のテストでは割り込みをスレッドで代用し、仮想評価ボードでは本物の割り込みで動かした（CPU の速さは近似）。実機のジッタは [#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43) で計測する。

### 4.4 評価ボードのファームウェア `inv_firmware`

NUCLEO-G474RE で動く実行ファイル `nucleo_g474re` を作る（SPEC-FW-001〜007）。端子・UART の形式・制御の設定は C 言語版のファームウェアと同じで、[仮想評価ボード](../../../tools/virtual-board/) のテストを共用する。

| ファイル | 役割 |
|---|---|
| `firmware/src/main.rs` | DI の組み立て、割り込みの処理、UART での記録と指令、異常時の停止 |
| `03_hal_nucleo_g474re/src/board.rs` | クロック（170 MHz）・端子・割り込みの優先度・CPU の停止 |
| `03_hal_nucleo_g474re/src/tim1.rs` | 中央揃えの相補 PWM、デッドタイム、ブレーキ入力（PB12）。`SetDutyCycle`・`OutputPin`・`HardwareTrip` を実装する |
| `03_hal_nucleo_g474re/src/adc.rs` | PWM に同期した U・V 相の AD 変換。`PhaseCurrentAdc` を実装する |
| `03_hal_nucleo_g474re/src/uart.rs` | LPUART1（115200 bps）。受信は割り込み、送信は待つ |

| 割り込み | 優先度 | 処理 |
|---|---|---|
| `TIM1_UP_TIM16` | 1（高） | キャリア 1 周期に 1 回、デューティ比を更新する |
| `LPUART1` | 14 | 受け取った 1 byte をバッファに入れる |
| `SysTick` | 15（低） | 制御周期（0.01 s）の処理 |

- **調整用のファームウェア**: 設定値を動作中に変える指令（SPEC-FW-012〜014）は、`crates/tune`（`inv_tune`）に置き、別のパッケージ `crates/firmware_tune` だけが使う。`main.rs` は共用し、指令を呼ぶ部分だけを feature `tune` で分ける。通常の `nucleo_g474re` は `inv_tune` に依存しないので、指令の処理が入らない（SA-ARCH-03、SPEC-FW-015）。検査と反映は 1 回の `ControlTask::with` の中で行う。
- **HAL クレートの範囲**: クロックと端子は `stm32g4xx-hal` で設定する。端子に割り当てられない周辺回路の番号は、コンパイルエラーになる。TIM1・ADC1・LPUART1 はレジスタを直接設定する。`stm32g4xx-hal` 0.1.0 の PWM は初期化の途中で出力を許可し、遮断中の端子のレベルと AD 変換の開始も設定できないためである（ADR-6）。
- **AD 変換の停止の検出**: 前の制御周期から新しい変換が 1 回も終わっていなければ、計測の失敗として `Fault` にする（SPEC-HW-014）。このとき CSV の電流は 999.999 A と表示する。
- **レジスタを使う場所**: レジスタと CPU の周辺回路は `inv_hal_nucleo_g474re` だけが操作する。`inv_firmware` は `stm32g4xx-hal`・`cortex-m` に依存せず、起動処理の `cortex-m-rt` だけを使う（`tests/static_architecture.rs` で検査する）。
- **unsafe の範囲**: レジスタの操作と HardFault の処理に要るので、`inv_hal_nucleo_g474re` と `inv_firmware` だけ `forbid` を `deny` に下げた。使う場所ごとに理由（`SAFETY`）を書き、書いていなければ clippy が失敗する。ほかのクレートは `forbid` のままである。
- **実機では未確認**: 仮想評価ボードで確かめた。実機で確かめる手順は C 言語版の [テスト設計書](../../../embedded-inverter-blueprint-c/docs/design/test-design.md) 10 章と同じで、書き込むファイルだけが違う。

## 5. クラス図

```mermaid
classDiagram
    direction LR
    class InverterApp~P: InverterPort~ {
        <<struct / inv_app>>
        -P io
        -InverterCore~ControlVf~ core
        -f64 current_a
        -f64 voltage_v
        +new(io: P, cfg: ControlConfig) Self
        +start(target_hz: f64)
        +stop()
        +reset_fault()
        +tick(dt_s: f64)
        -output(freq_hz: f64)
        -shutdown_output()
        +state() InverterState
        +freq_hz() f64
        +voltage_v() f64
        +current_a() f64
        +io() &P
        +io_mut() &mut P
    }
    class InverterCore~R: Ramp~ {
        <<struct / inv_app（非公開）>>
        +R ramp
        +OcFilter oc_filter
        -InverterState state
        -bool run_cmd
        +new(ramp: R) Self
        +start(target_hz)
        +stop()
        +reset_fault()
        +protect(overcurrent: bool, hw_tripped: bool) bool
        +step(dt_s) RunStep
        +is_stopped() bool
    }
    class RunStep {
        <<enum / inv_app（非公開）>>
        Idle
        Start(周波数)
        Output(周波数)
        Shutdown
    }
    class InverterState {
        <<enum / inv_app>>
        Stop
        Run
        Fault
        +as_str() &'static str
    }
    class OcFilter {
        <<struct / inv_middleware>>
        -u32 count
        +new() Self
        +reset()
        +update(overcurrent: bool) bool
        +count() u32
    }
    class ControlVf {
        <<struct / inv_middleware>>
        -ControlConfig cfg
        -f64 freq_hz
        -f64 target_hz
        +new(cfg) Self
        +config() &ControlConfig
        +reset()
        +set_target(target_hz: f64)
        +target_hz() f64
        +freq_hz() f64
        +ramp_step(dt_s: f64) f64
    }
    class ControlConfig {
        <<struct / inv_middleware>>
        +f64 v_per_hz
        +f64 max_voltage_v
        +f64 accel_rate_hz_s
        +f64 oc_threshold_a
    }
    class inv_middleware {
        <<module functions>>
        +calc_voltage(cfg, freq_hz) f64
        +is_overcurrent(cfg, current_a) bool
    }
    class InverterPort {
        <<trait / inv_middleware>>
        +measure(&mut self) InverterInput
        +output(&mut self, voltage_v: f64)
        +shutdown(&mut self)
    }
    class InverterIo~H: HalInverter~ {
        <<struct / inv_middleware>>
        -H hal
        +new(hal: H) Self
        +hal() &H
        +hal_mut() &mut H
    }
    class HalInverter {
        <<trait / inv_hal>>
        +set_pwm_voltage(&mut self, voltage_v: f64)
        +read_current_a(&self) f64
        +gate_shutdown(&mut self)
        +poll_hw_trip(&mut self) bool
    }
    class SimMotor {
        <<struct / inv_hardware_sim>>
        -f64 resistance_ohm
        -f64 inductance_h
        -f64 current_a
        -f64 voltage_v
        -bool gate_on
        +new(r, l) Self
        +set_resistance(r: f64)
        +resistance_ohm() f64
        +gate_on() bool
        +apply_voltage(voltage_v: f64)
        +open_gate()
        +current_a() f64
        +step(dt_s: f64)
    }
    class SimInverter {
        <<struct / inv_hal_sim>>
        -SimMotor motor
        +new(r, l) Self
        +set_load_ohm(r: f64)
        +load_ohm() f64
        +step(dt_s: f64)
    }
    InverterApp *-- InverterCore : 所有
    InverterCore *-- ControlVf : ramp
    InverterCore *-- OcFilter : 所有
    InverterCore --> InverterState : state
    InverterCore ..> RunStep : 戻り値
    InverterApp *-- InverterPort : P を所有（ムーブ）
    InverterIo ..|> InverterPort : impl
    InverterIo *-- HalInverter : H を所有（ムーブ）
    InverterApp ..> inv_middleware : 呼び出し
    ControlVf *-- ControlConfig : 所有
    inv_middleware ..> ControlConfig : 参照
    SimInverter ..|> HalInverter : impl
    SimInverter *-- SimMotor : 所有
```

| 要素 | 設計上の要点 |
|---|---|
| `HalInverter` | `&self` と `&mut self` の使い分けで、読み出し（電流の計測）と状態の変更（PWM・遮断）を型の上で区別する |
| `InverterApp<P>`・`InverterIo<H>` | 入出力と HAL をムーブで受け取って所有する。シミュレーションでは、main が `io_mut().hal_mut()` で模擬モータを進める。Rust の借用規則により、アプリが入出力を使っている最中に外から書き換えることはできない |
| `InverterCore<R>` | 制御方式に共通の状態遷移・保護・運転指令。`InverterApp` と `VectorApp` が 1 つずつ所有する。V/f 制御は `f64`、ベクトル制御は `f32` で計算するので、ランプをトレイト `Ramp` で差し替える。入出力は呼ばず、この周期に行うことを `RunStep` で返す（ADR-12） |
| `InverterState` | `match` で全状態を網羅しないとコンパイルエラーになる。そのため C 版の `"UNKNOWN"` のような範囲外の値は存在しない |
| `ControlVf` | フィールドは非公開。テストも公開 API だけで状態を作る（C 版のテストは構造体のフィールドに直接書き込んでいる） |
| `OcFilter` | 過電流の判定が連続した周期の数を持ち、`OC_TRIP_COUNT`（3）回続いたら `update` が `true` を返す。`InverterCore` が 1 つ所有する（ADR-10） |
| `inv_library` | `f64::abs` や `f32::sin` は `std` 側の機能なので、`no_std` でも使えるよう自前で実装し、共通の部品にまとめる |

## 6. 状態遷移図

```mermaid
stateDiagram-v2
    [*] --> Stop : new
    Stop --> Run : tick [run_cmd]
    Run --> Run : tick / ランプ・V/f 出力
    Run --> Stop : tick [!run_cmd かつ freq ≤ 0] / gate_shutdown
    Stop --> Fault : tick [|I| > 15 A か NaN が 3 周期連続・ハードウェア遮断のどちらか] / gate_shutdown
    Run --> Fault : tick [|I| > 15 A か NaN が 3 周期連続・ハードウェア遮断のどちらか] / gate_shutdown
    Fault --> Fault : tick / 出力停止を維持
    Fault --> Stop : reset_fault

    note right of Run
        Stop から遷移した周期にも
        ランプと電圧の指令を行う
    end note
    note right of Fault
        start は無視（SPEC-PROT-006）
        過電流判定は Fault 中には行わない
        Fault への遷移で過電流の連続の数を 0 に戻す
    end note
    note left of Stop
        過電流が 1〜2 周期で途切れたら
        連続の数を 0 に戻し、遷移しない（SPEC-PROT-011・012）
    end note
```

**状態遷移表**（`—` は遷移しないことを表す）

| 現在の状態 ＼ イベント | 過電流（\|I\| > 15 A）が 3 周期連続、またはハードウェアの遮断 | 過電流が 1〜2 周期連続 | `run_cmd` = true | `run_cmd` = false かつ 0 Hz 到達 | `reset_fault()` |
|---|---|---|---|---|---|
| **Stop** | → Fault（ゲート遮断） | —（連続の数を数えるだけ） | → Run（同じ周期でランプ開始） | — | —（無視） |
| **Run** | → Fault（ゲート遮断） | Run（連続の数を数え、運転を続ける） | Run（ランプ・V/f 出力） | → Stop（ゲート遮断） | —（無視） |
| **Fault** | —（判定しない） | —（判定しない） | —（`start()` 自体を無視） | — | → Stop |

過電流の連続の数は、middleware の判定器 `OcFilter` が持つ。過電流でない周期・生成時・Fault への遷移で 0 に戻る（SPEC-PROT-012）。

## 7. アクティビティ図

### 7.1 制御周期処理 `InverterApp::tick`

状態・運転指令・過電流の連続の数・ランプの処理は、`InverterCore` の `protect` と `step` が行う。図の `vf`・`oc_filter` は `InverterCore` が持つ。

```mermaid
flowchart TD
    S((開始)) --> A["input = self.io.measure()<br/>（電流・ハードウェア遮断の記録）"]
    A --> A2{"state != Fault ?"}
    A2 -- No --> C
    A2 -- Yes --> A3["oc_tripped = oc_filter.update(<br/>is_overcurrent(cfg, current_a))<br/>（3 周期連続で true、途切れたら 0 から数え直す）"]
    A3 --> B{"hw_tripped または oc_tripped ?"}
    B -- Yes --> F1["state = Fault<br/>run_cmd = false<br/>vf.reset()・oc_filter.reset()"]
    F1 --> F2["shutdown_output()<br/>voltage_v = 0, io.shutdown()"]
    F2 --> E((終了))
    B -- No --> C{"match state"}
    C -- Stop --> D{"run_cmd ?"}
    D -- No --> E
    D -- Yes --> D2["state = Run"]
    D2 --> R
    C -- Run --> R["freq = vf.ramp_step(dt)"]
    C -- Fault --> E
    R --> G{"!run_cmd かつ freq ≤ 0.0 ?"}
    G -- Yes --> H1["state = Stop"]
    H1 --> H2["shutdown_output()"]
    H2 --> E
    G -- No --> I["voltage_v = calc_voltage(cfg, freq)"]
    I --> J["io.output(voltage_v)"]
    J --> E
```

### 7.2 加減速ランプ `ControlVf::ramp_step`

```mermaid
flowchart TD
    S((開始)) --> A["step = cfg.accel_rate_hz_s × dt_s"]
    A --> B{"freq_hz と target_hz"}
    B -- "freq < target" --> C["freq += step"]
    C --> C2{"freq > target ?"}
    C2 -- Yes --> C3["freq = target"]
    C2 -- No --> Z
    C3 --> Z
    B -- "freq > target" --> D["freq -= step"]
    D --> D2{"freq < target ?"}
    D2 -- Yes --> D3["freq = target"]
    D2 -- No --> Z
    D3 --> Z
    B -- "等しい" --> Z["freq を返す"]
    Z --> E((終了))
```

### 7.3 シミュレーション実行 `main`

```mermaid
flowchart TD
    S((開始)) --> A["let mut app = InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), cfg)"]
    A --> B["BufWriter で CSV ヘッダを出力"]
    B --> L{"k in 0..=250"}
    L -- 終了 --> FL["out.flush()"] --> E((終了))
    L -- 次の k --> C{"k == 10 ?"}
    C -- Yes --> C1["app.start(50.0)"]
    C -- No --> D
    C1 --> D{"k == 150 ?"}
    D -- Yes --> D1["app.io_mut().hal_mut().set_load_ohm(5.0)"]
    D -- No --> T
    D1 --> T["app.tick(0.01)"]
    T --> P["writeln!（CSV 1 行）"]
    P --> M["app.io_mut().hal_mut().step(0.01)"]
    M --> L
```

### 7.4 ベクトル制御の制御周期 `VectorApp::tick`

`sim_inv --control vector` で使う。状態遷移・停止・保護は 7.1 節と同じ `InverterCore` が行い、違いは計測（三相の電流と角度）と、電圧の求め方（速度制御 → 電流制御）である。

```mermaid
flowchart TD
    S((開始)) --> A["input = io.measure()<br/>（iu, iv, iw・θm・hw_tripped）"]
    A --> A2["speed_hz = VectorController::update_speed(θm)<br/>θe = 極対数 × θm<br/>(id, iq) = Park(Clarke(iu, iv, iw), θe)<br/>current_a = √(id² + iq²)"]
    A2 --> B{"state ≠ FAULT かつ<br/>（hw_tripped または 三相のどれかが過電流 または NaN の周期が 3 回連続）?<br/>（連続の数は判定器が数え、途切れたら 0 に戻す）"}
    B -- Yes --> F1["state = FAULT<br/>run_cmd = false<br/>ランプを 0 Hz に戻す・oc_filter.reset()<br/>voltage_v = 0"]
    F1 --> F2["io.shutdown()"]
    F2 --> E((終了))
    B -- No --> C{"state ?"}
    C -- STOP --> D{"run_cmd ?"}
    D -- No --> E
    D -- Yes --> D2["積分項を消す<br/>state = RUN"]
    D2 --> R
    C -- RUN --> R["ref_hz = SpeedRamp::step(dt)"]
    C -- FAULT --> E
    R --> G{"!run_cmd かつ ref_hz ≤ 0 ?"}
    G -- Yes --> H1["state = STOP<br/>voltage_v = 0"]
    H1 --> H2["io.shutdown()"]
    H2 --> E
    G -- No --> I["id* = 0<br/>iq* = VectorController::speed_pi(ref_hz, speed_hz)"]
    I --> J["(vd, vq) = VectorController::current_pi(id*, iq*, id, iq, ωe)<br/>voltage_v = √(vd² + vq²)"]
    J --> K["(vu, vv, vw) = 逆 Park・逆 Clarke(vd, vq, θe)<br/>io.output(vu, vv, vw)"]
    K --> E
```

### 7.5 ベクトル制御のブロック図

速度制御の外側のループ（目標の q 軸電流を決める）と、電流制御の内側のループ（dq 軸の電圧を決める）の 2 段で構成する。回転子の角度は位置センサから読む（仮想 PMSM では真の角度を返す）。

```mermaid
flowchart LR
    CMD["run &lt;Hz&gt;"] --> RAMP["ランプ<br/>50 Hz/s"]
    RAMP -- "速度の目標" --> SPI["速度 PI<br/>VectorController::speed_pi<br/>|iq*| ≤ iq_max_a"]
    SPD["速度<br/>VectorController::update_speed"] -- "速度" --> SPI
    SPI -- "iq*" --> CPI["電流 PI（d 軸・q 軸）<br/>VectorController::current_pi<br/>非干渉化・電圧の円制限"]
    ZERO["id* = 0"] --> CPI
    CPI -- "vd, vq" --> INV["inv_park / inv_clarke"]
    INV -- "vu, vv, vw" --> M["仮想 PMSM<br/>（HalVectorInverter）"]
    M -- "iu, iv, iw" --> FWD["clarke / park"]
    FWD -- "id, iq" --> CPI
    M -- "θm" --> SPD
    M -- "θm" --> ANG["θe = 極対数 × θm"]
    ANG -. "θe" .-> INV
    ANG -. "θe" .-> FWD
```

## 8. シーケンス図

Application 層は、HAL を `InverterIo`（Middleware 層）を通して呼ぶ。図では 1 本の線にまとめ、HAL の関数名で示す。状態遷移・保護・ランプの処理は `InverterCore` を通して行うが、図では呼び出し元の `InverterApp`・`VectorApp` にまとめて示す。

### 8.1 起動と依存性注入（所有権のムーブ）

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant Sim as InverterIo<SimInverter>
    participant App as InverterApp
    participant VF as ControlVf
    Main->>Sim: InverterIo::new(SimInverter::new(20.0, 0.5))
    Sim-->>Main: motor（値）
    Main->>App: InverterApp::new(motor, cfg)
    Note over Main,App: motor の所有権が App にムーブされる
    App->>VF: ControlVf::new(cfg)
    Note over App: state = Stop, run_cmd = false
```

### 8.2 通常運転の 1 周期（Run）

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant App as InverterApp::tick
    participant VF as inv_middleware
    participant HAL as InverterIo → SimInverter
    Main->>App: app.tick(0.01)
    App->>HAL: read_current_a(&self)
    HAL-->>App: current_a
    App->>VF: is_overcurrent(cfg, current_a)
    VF-->>App: false
    App->>VF: vf.ramp_step(0.01)
    VF-->>App: freq_hz
    App->>VF: calc_voltage(cfg, freq_hz)
    VF-->>App: voltage_v
    App->>HAL: set_pwm_voltage(&mut self, voltage_v)
    Note over HAL: gate_on = true
    Main->>Main: writeln!（CSV 1 行）
    Main->>App: app.io_mut().hal_mut()
    App-->>Main: &mut SimInverter
    Main->>HAL: step(0.01)
    Note over HAL: i += dt·(V − R·i)/L
```

### 8.3 負荷急変から過電流トリップまで（t = 1.50〜1.54 s）

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant App as InverterApp
    participant VF as inv_middleware
    participant HAL as InverterIo → SimInverter
    Main->>HAL: io_mut().hal_mut().set_load_ohm(5.0)（k = 150）
    Main->>App: tick（t = 1.50）
    App->>HAL: read_current_a()
    HAL-->>App: 10.000 A
    App->>HAL: set_pwm_voltage(200.0)
    Main->>HAL: step → 13.000 A
    Main->>App: tick（t = 1.51）
    App->>HAL: read_current_a()
    HAL-->>App: 13.000 A（しきい値以下）
    App->>VF: oc_filter.update(false) → 連続 0
    App->>HAL: set_pwm_voltage(200.0)
    Main->>HAL: step → 15.700 A
    Main->>App: tick（t = 1.52）
    App->>HAL: read_current_a()
    HAL-->>App: 15.700 A
    App->>VF: is_overcurrent(15.700) → true
    App->>VF: oc_filter.update(true) → 連続 1（false）
    App->>HAL: set_pwm_voltage(200.0)（運転を続ける）
    Main->>HAL: step → 18.130 A
    Main->>App: tick（t = 1.53）
    App->>VF: oc_filter.update(true) → 連続 2（false）
    App->>HAL: set_pwm_voltage(200.0)（運転を続ける）
    Main->>HAL: step → 20.317 A
    Main->>App: tick（t = 1.54）
    App->>HAL: read_current_a()
    HAL-->>App: 20.317 A
    App->>VF: oc_filter.update(true) → 連続 3
    VF-->>App: true（トリップ）
    App->>VF: vf.reset()・oc_filter.reset()
    App->>HAL: gate_shutdown()
    Note over App: state = Fault（同じ周期に PWM は出さない）
    Main->>HAL: step → 18.285 A（V = 0 V で減衰）
```

### 8.4 停止指令から停止まで

```mermaid
sequenceDiagram
    autonumber
    participant User as 上位（操作）
    participant App as InverterApp
    participant VF as ControlVf
    participant HAL as InverterIo → HalInverter
    User->>App: stop()
    App->>VF: set_target(0.0)
    Note over App: run_cmd = false
    loop freq > 0 の間（毎周期）
        App->>VF: ramp_step(dt)
        VF-->>App: freq（50 Hz/s で減少）
        App->>HAL: set_pwm_voltage(V/f)
    end
    App->>VF: ramp_step(dt)
    VF-->>App: 0.0 Hz
    App->>HAL: gate_shutdown()
    Note over App: state = Stop
```

### 8.5 異常リセットと再起動

```mermaid
sequenceDiagram
    autonumber
    participant User as 上位（操作）
    participant App as InverterApp
    participant VF as ControlVf
    User->>App: start(50.0)（Fault 中）
    Note over App: 無視（SPEC-PROT-006）
    User->>App: reset_fault()
    App->>VF: reset()
    Note over App: state = Stop, run_cmd = false, voltage_v = 0
    User->>App: start(50.0)
    App->>VF: set_target(50.0)
    Note over App: 次の tick で Run
```

### 8.6 ベクトル制御の 1 行分（100 µs × 100 回）

CSV の 1 行（10 ms）の間に、制御周期（100 µs）と仮想 PMSM の計算を 100 回くり返す。行は最初の制御周期の直後の値を出す。Rust 版のベクトル制御は、V/f 制御（`f64`）と違って `f32` で計算し、C 言語版の `float` と同じ順序で演算する（ADR-7）。

```mermaid
sequenceDiagram
    autonumber
    participant Main as Target::run_row()
    participant App as VectorApp
    participant VEC as ベクトル制御（middleware）
    participant HAL as VecInverterIo → SimVecInverter
    loop j = 0〜99（100 µs ごと）
        Main->>App: tick(1e-4)
        App->>HAL: read_phase_currents() / read_rotor_angle_rad() / poll_hw_trip()
        HAL-->>App: iu, iv, iw / θm / false
        App->>VEC: 速度の計算・Clarke・Park
        VEC-->>App: speed_hz, (id, iq)
        App->>VEC: 速度 PI（id* = 0, iq*）→ 電流 PI
        VEC-->>App: (vd, vq)
        App->>VEC: 逆 Park・逆 Clarke
        VEC-->>App: (vu, vv, vw)
        App->>HAL: set_phase_voltages(vu, vv, vw)
        opt j = 0
            Main->>Main: writeln!（CSV 1 行。j = 0 のときだけ）
        end
        Main->>HAL: SimVecInverter::step(1e-4)
        Note over HAL: dq 軸の電圧方程式・トルク・運動方程式
    end
```

## 9. タイミングチャート

出力 CSV が C 言語版と一致するため、信号のタイミングも C 言語版と同じになる。

### 9.1 全体（0〜2.5 s）

```mermaid
gantt
    title 標準シナリオのタイミング（横軸は秒）
    dateFormat x
    axisFormat %-S.%L
    tickInterval 250millisecond
    section 状態
    Stop                 : 0, 100
    Run                  : 100, 1540
    Fault                : crit, 1540, 2500
    section run_cmd
    true                 : 100, 1540
    section ゲート
    ON（PWM 出力）       : 100, 1540
    OFF（遮断）          : crit, 1540, 2500
    section 周波数
    加速（50 Hz/s）      : 100, 1090
    50 Hz 一定           : 1090, 1540
    section 負荷抵抗
    20 Ω                 : 0, 1500
    5 Ω                  : crit, 1500, 2500
    section イベント
    start 50 Hz          : milestone, 100, 0ms
    50 Hz・200 V 到達    : milestone, 1090, 0ms
    set_load_ohm 5 Ω     : milestone, 1500, 0ms
    過電流トリップ       : milestone, 1540, 0ms
```

### 9.2 トリップ前後の拡大（1.48〜1.58 s、1 マス = 1 制御周期）

```mermaid
gantt
    title 過電流トリップ前後（10 ms 周期）
    dateFormat x
    axisFormat %-S.%L
    tickInterval 10millisecond
    section 計測電流
    10.000 A     : 1480, 1510
    13.000 A     : active, 1510, 1520
    15.700 A     : crit, 1520, 1530
    18.130 A     : crit, 1530, 1540
    20.317 A     : crit, 1540, 1550
    18.285 A     : 1550, 1560
    16.457 A     : 1560, 1570
    section 過電流の連続の数
    0            : 1480, 1520
    1            : active, 1520, 1530
    2            : active, 1530, 1540
    3（トリップ）→ 0 : crit, 1540, 1550
    0（Fault 中は数えない） : 1550, 1580
    section 状態
    Run          : 1480, 1540
    Fault        : crit, 1540, 1580
    section ゲート
    ON           : 1480, 1540
    OFF          : crit, 1540, 1580
    section 負荷抵抗
    20 Ω         : 1480, 1500
    5 Ω          : crit, 1500, 1580
```

`t = 1.52 s` の計測（15.700 A）で初めてしきい値 15 A を超え、過電流が 3 周期続いた `t = 1.54 s`（20.317 A）でゲートを遮断する（SPEC-PROT-011）。1 周期だけの計測ノイズでは止めないための待ちで、速い過電流はハードウェアの遮断（4.2 節）が受け持つ。

### 9.3 アナログ量

周波数（青の線、最大 50 Hz）と出力電圧（橙の線、最大 200 V）

```mermaid
%%{init: {"themeVariables": {"xyChart": {"plotColorPalette": "#1f6feb, #e36209"}}}}%%
xychart-beta
    title "周波数 [Hz] と出力電圧 [V]"
    x-axis "時刻 [s]" [0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2.0, 2.1, 2.2, 2.3, 2.4, 2.5]
    y-axis "Hz / V" 0 --> 220
    line [0, 0.5, 5.5, 10.5, 15.5, 20.5, 25.5, 30.5, 35.5, 40.5, 45.5, 50, 50, 50, 50, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    line [0, 2, 22, 42, 62, 82, 102, 122, 142, 162, 182, 200, 200, 200, 200, 200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
```

出力電流（緑の線、トリップ前後を 10 ms 刻みで表示）と過電流しきい値 15 A（赤の線）

```mermaid
%%{init: {"themeVariables": {"xyChart": {"plotColorPalette": "#2da44e, #d1242f"}}}}%%
xychart-beta
    title "出力電流 [A]（1.45〜1.60 s）"
    x-axis "時刻 [s]" [1.45, 1.46, 1.47, 1.48, 1.49, 1.50, 1.51, 1.52, 1.53, 1.54, 1.55, 1.56, 1.57, 1.58, 1.59, 1.60]
    y-axis "A" 0 --> 22
    line [10, 10, 10, 10, 10, 10, 13.0, 15.7, 18.13, 20.317, 18.285, 16.457, 14.811, 13.33, 11.997, 10.797]
    line [15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15]
```

### 9.4 ベクトル制御の標準シナリオ（`--control vector`、0〜2.5 s）

0.1 s で 50 Hz の運転指令、1.5 s で負荷トルク 1 N·m。速度の目標（青の線）・速度（橙の線）と、q 軸電流 ×10（緑の線）。
負荷をかけた直後に速度が 48.6 Hz まで下がり、速度制御の積分で 50 Hz に戻る。定常の q 軸電流は 1.929 A（理論値 1.9285 A）。

```mermaid
%%{init: {"themeVariables": {"xyChart": {"plotColorPalette": "#1f6feb, #e36209, #2da44e"}}}}%%
xychart-beta
    title "速度の目標・速度 [Hz] と q 軸電流 [A ×10]"
    x-axis "時刻 [s]" [0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2.0, 2.1, 2.2, 2.3, 2.4, 2.5]
    y-axis "Hz / A ×10" 0 --> 60
    line [0, 0, 5.01, 10.01, 15.01, 20, 25, 30, 35, 40, 45.01, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50]
    line [0, 0, 3.83, 9.36, 14.69, 19.84, 24.9, 29.93, 34.94, 39.95, 44.95, 49.95, 51.13, 50.59, 50.26, 50.11, 48.57, 49.24, 49.66, 49.86, 49.94, 49.97, 49.99, 50, 50, 50]
    line [0, 0, 14.48, 14.78, 14.44, 14.38, 14.5, 14.7, 14.94, 15.19, 15.45, 15.71, 1.49, 1.45, 2.05, 2.37, 20.69, 20.77, 20, 19.6, 19.42, 19.34, 19.31, 19.3, 19.29, 19.29]
```

## 10. 物理構成

```text
embedded-inverter-blueprint-rs/
├── Cargo.toml                  # Workspace と共通 lint（unsafe_code = forbid, missing_docs = warn）
├── crates/
│   ├── 01_app/         inv_app         src/inverter_core.rs（制御方式に共通の状態遷移と保護）, src/lib.rs（V/f 制御 ＋ FakeHal を使うテスト）, src/vector.rs（ベクトル制御）, src/control_task.rs（割り込みとの共有）
│   ├── 02_middleware/  inv_middleware  src/lib.rs, src/vector.rs（ベクトル制御）, src/inverter_io.rs（HAL の呼び出し）, src/param.rs（設定値の検査）
│   ├── 03_hal/         inv_hal         src/lib.rs（トレイト）
│   ├── 03_hal_sim/     inv_hal_sim     src/lib.rs（模擬インバータ）
│   ├── 03_hal_stm32/   inv_hal_stm32   src/lib.rs, src/calc.rs
│   ├── 03_hal_nucleo_g474re/ inv_hal_nucleo_g474re src/board.rs, tim1.rs, adc.rs, uart.rs
│   ├── 04_hardware_sim/   inv_hardware_sim   src/lib.rs, src/pmsm.rs
│   ├── 04_hardware_stm32/ inv_hardware_stm32 src/lib.rs
│   ├── library/        inv_library     src/lib.rs（数学関数と定数）
│   ├── command/        inv_command     src/lib.rs（指令の解析。PC と実機で共用）
│   ├── firmware/       inv_firmware    src/main.rs（bin: nucleo_g474re）, memory.x
│   ├── firmware_tune/  inv_firmware_tune  Cargo.toml だけ（bin: nucleo_g474re_tune。ソースは firmware と共用）
│   ├── tune/           inv_tune        src/lib.rs（設定値と変数の指令。調整用だけ）
│   └── app_main/       sim_inv         src/main.rs, target.rs（制御ソフトとモータの組み立て）, command.rs, debug.rs（設定値）, watch.rs（変数）, monitor.rs（信号の一覧と選択）, tests/static_architecture.rs（依存の検査）ほか
├── docs/mermaid-header.html    # cargo doc に Mermaid を埋め込むためのヘッダ
└── justfile
```

### 依存ルールを機械的に強制する仕組み

1. Cargo は `[dependencies]` に書いたクレートしかリンクしない。
   - 例: `inv_app` で `use inv_hal::HalInverter;` と書くと `error[E0432]: unresolved import` になる。
   - `[dependencies]` 自体が 4 章の図から外れていないかは、`crates/app_main/tests/static_architecture.rs` が全クレートの `Cargo.toml` を調べて検査する（SPEC-ARCH-002）。
2. `just nostd` で、`inv_app`・`inv_middleware`・`inv_hal`・`inv_library` を `thumbv7em-none-eabihf`（Cortex-M4F、OS なし）向けにビルドする。`std` を使うとビルドに失敗する（SPEC-ARCH-003）。
3. `cargo clippy -- -D warnings` と `unsafe_code = "forbid"` で、警告と unsafe を 1 件も残さない。レジスタを操作する `inv_hal_nucleo_g474re` と、HardFault を処理する `inv_firmware` だけは例外で、理由を書いた unsafe を許す（4.4 節）。

## 11. パラメータ

| 名前 | 値 | 単位 | 定義場所 |
|---|---|---|---|
| `v_per_hz` | 4.0 | V/Hz | `app_main/src/target.rs`（`ControlConfig`） |
| `max_voltage_v` | 200.0 | V | 同上 |
| `accel_rate_hz_s` | 50.0 | Hz/s | 同上 |
| `oc_threshold_a` | 15.0 | A | 同上 |
| `OC_TRIP_COUNT`（`oc_trip_count`） | 3 | 周期 | `inv_middleware`（`lib.rs`） |
| 制御周期 `SIM_DT_S` | 0.01 | s | `options.rs` |
| 模擬モータ R / L | 20 → 5 / 0.5 | Ω / H | `target.rs` |
| ベクトル制御の制御周期 `SIM_VEC_DT_S` | 1e-4（CSV の 1 行に 100 回） | s | `options.rs` |
| 電流制御 `current_kp` / `current_ki` | 6.0 / 600 | V/A / V/(A·s) | `target.rs`（`VecConfig`） |
| 速度制御 `speed_kp` / `speed_ki` | 0.8 / 5.0 | A/Hz / A/(Hz·s) | 同上 |
| q 軸電流の上限 `iq_max_a` | 10.0 | A | 同上 |
| 電圧の上限（円制限） | 200.0 | V | 同上 |
| 仮想 PMSM R / L / 鎖交磁束 | 0.5 / 0.005 / 0.2 | Ω / H / Wb | `target.rs`（`SimVecInverterConfig`） |
| 仮想 PMSM 慣性 / 粘性摩擦 / 極対数 | 0.005 / 0.001 / 2 | kg·m² / N·m·s/rad / — | 同上 |

## 12. 拡張方針

- **ほかのマイコンへの移植**: `inv_hal_stm32` に、そのマイコンの PWM・端子・ADC・遮断の記録を渡すボードのクレート（`03_hal_*`）を作る。Application 層と Middleware 層は変更しない。
- **HAL の電圧指令に周波数を加える**: C 言語版と同じ引数にすると `set_frequency` が要らなくなり、渡し忘れもなくなる。`inv_middleware` の `inverter_io` と HAL 層の変更が必要である。
- **制御方式の追加**: `inv_app` に制御方式のモジュールを足し、`InverterCore` を持たせる。その方式が書くのは、計測・過電流かどうかの判定・電圧の計算・入出力の呼び出しだけで、状態遷移と保護は書き直さない。複数の制御方式で使う計算は Middleware 層に置く。

## 13. 設計判断の記録

| ID | 判断 | 理由 | 代わりの案 |
|---|---|---|---|
| ADR-1 | ジェネリクス `InverterApp<P: InverterPort>`・`InverterIo<H: HalInverter>` による静的ディスパッチ | 間接呼び出しがなく、`no_std` でヒープも要らない。Fake への差し替えも型で保証される | `&mut dyn HalInverter`: 寿命パラメータが要り、呼び出しは間接になる |
| ADR-2 | 入出力と HAL を所有する（ムーブ） ＋ `io_mut()`・`hal_mut()` | 寿命の注釈が要らず、借用規則で同時アクセスを防げる | `&'a mut H` を保持する: シミュレーションのループで借用が衝突する |
| ADR-3 | `f64` を使う | プロンプト（仕様）の指定。M4F では倍精度の演算がソフトウェア処理になるため、実機では `f32` を再検討する | `f32`: C 言語版と同じ精度になる |
| ADR-4 | `ControlConfig` を `inv_app` から再エクスポートする | アプリの設定を、Application 層の公開 API だけで書ける | `app_main` が `inv_middleware` の型を直接使う（`InverterIo` をつなぐために依存はしている） |
| ADR-5 | 過電流判定は状態別処理より先、`Stop → Run` の周期にランプも実行 | C 言語版と同じ振る舞いにし、CSV を一致させる（SPEC-SIM-004） | — |
| ADR-6 | ファームウェアの TIM1・ADC1・LPUART1 は、HAL クレートを使わずレジスタで設定する | `stm32g4xx-hal` 0.1.0 の PWM は初期化の途中で出力を許可し、遮断中の端子のレベル・AD 変換の開始・遮断信号のフィルタを必要な値にできない | HAL クレートで初期化してからレジスタを書き換える: 一瞬でも出力を許可する時間が残る |
| ADR-7 | ベクトル制御は `f32` で計算する（V/f 制御は `f64` のまま） | C 言語版の `float` と同じ値になり、`just parity` で CSV がバイト単位で一致する。M4F の FPU で効率よく動く | `f64`: C 言語版と丸めが変わり、100 µs × 25 万回の積み重ねで CSV が一致しなくなる |
| ADR-8 | ベクトル制御の角度は位置センサ（仮想 PMSM では真の角度）から読み、速度は角度の差分から求める | 制御の確かめを、角度の推定誤差と切り分けられる。HAL を変えずに、あとでセンサレスの推定器を middleware に足せる | センサレス（誘起電圧から推定）: 低速で推定できず、制御の不具合と推定の誤差の区別がつきにくい |
| ADR-9 | ベクトル制御は 100 µs ごとに計算し、CSV は V/f 制御と同じ 10 ms ごとに 1 行出す | 電流制御の帯域（kp ÷ L = 1200 rad/s ≒ 190 Hz）の約 50 倍の頻度で計算しつつ、CSV の行数・時刻の列を V/f 制御と揃える | CSV も 100 µs ごとに出す: 行が 100 倍になり、波形を見るツールと期待値の扱いが変わる |
| ADR-10 | 過電流は 3 周期連続で超えたときだけトリップし、判定器（`OcFilter`）を Middleware 層に置く | 1 周期だけの計測ノイズで Fault にならない。`InverterApp` と `VectorApp` が同じ判定器を使え、`no_std` の純粋ロジックとして単体でテストできる。C 言語版と同じ振る舞いにし、CSV を一致させる。待つのは 2 周期だけで、速い過電流はハードウェアの遮断が受け持つ | 1 回で遮断する（従来）: ノイズで止まる。計測値の移動平均: 大きな過電流でも遮断が遅れ、NaN を扱いにくい |
| ADR-11 | Application 層は HAL を直接使わず、Middleware 層のトレイト `InverterPort`・`VecInverterPort` を使う。main は Hardware 層を直接使わず、HAL 層の実装を通す | 層がすぐ下の層だけを使い、C 言語版と同じ構成になる。`inv_app` の `[dependencies]` から `inv_hal` がなくなるので、層を飛ばすとコンパイルエラーになる | `InverterApp<H: HalInverter>` のまま（従来）: トレイトは 1 組減るが、Application 層が 2 つ下の層を知ることになる |
| ADR-12 | 状態遷移・保護・運転指令を、制御方式に共通の本体（`InverterCore`）にまとめる。本体は入出力を呼ばず、電圧の指令とゲートの遮断が要ることを戻り値で伝える | 制御方式ごとに保護を書き直すと、直し漏れで安全機能に差が出る（REQ-VEC-04）。制御方式を増やすときも、計測と電圧の計算だけを書けばよい。入出力を持たないので、HAL を使わずに単体でテストできる | 制御方式ごとに状態遷移を持つ（従来）: `InverterApp` と `VectorApp` に同じ処理が 2 つあった。本体が入出力も呼ぶ: V/f 制御（電圧と周波数）とベクトル制御（三相の電圧）で指令の形が違うので、先に形を揃える必要がある |
