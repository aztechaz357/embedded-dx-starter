# アーキテクチャ概要 {#mainpage}

汎用インバータ模擬ソフトウェア `embedded-inverter-blueprint-c` は、組込み C 開発の
モダン化（DX）を示すためのミニマムモデルケースです。
物理フォルダ分割された **4 層レイヤードアーキテクチャ**（アプリ → ミドルウェア → HAL → Hardware）と共通の Library、**依存性逆転の原則（DIP: Dependency Inversion Principle）** を採用し、
許可されていない依存は、コンパイルエラーか `ctest` の失敗になります。各層は 1 つのフォルダで、その中に複数のコンポーネント（C のソースファイル 1 つ = オブジェクトファイル 1 つ）を置きます。

## 4層レイヤード構造と DIP

@mermaid
flowchart TB
    subgraph EXE["main（app_main・firmware）: DI の組み立てのみ"]
        MAIN["main()"]
    end
    subgraph L1["01_app : layer_app"]
        APP["app_state<br/>STOP / RUN / FAULT"]
        AVEC["app_vec<br/>ベクトル制御の制御周期"]
    end
    subgraph L2["02_middleware : layer_middleware"]
        VF["control_vf<br/>ランプ / V/f / 過電流判定"]
        VEC["control_vec<br/>ベクトル制御"]
        IO["inverter_io<br/>計測 / 電圧の指令 / 遮断"]
    end
    subgraph L3["03_hal"]
        HAL["hal_inverter（layer_hal）<br/>HalInverter: 関数ポインタ + ctx"]
        SIMI["sim_inverter・sim_vec_inverter<br/>（layer_hal_sim）"]
        STM["stm32_inverter（layer_hal_stm32）<br/>board（layer_hal_board）"]
    end
    subgraph L4["04_hardware"]
        SIM["sim_motor・sim_pmsm<br/>模擬モータ"]
        REG["stm32_registers<br/>TIM1・ADC などのレジスタ"]
    end
    LIB["library : layer_library<br/>lib_math（正弦・平方根・定数）"]
    APP --> VF
    APP --> IO
    AVEC --> VEC
    AVEC --> VF
    AVEC --> IO
    IO -->|抽象に依存| HAL
    SIMI -.->|実装| HAL
    STM -.->|実装| HAL
    SIMI --> SIM
    STM --> REG
    MAIN --> APP
    MAIN -->|HAL の実装をつなぐ| IO
    MAIN --> SIMI
    MAIN --> STM
    L1 --> LIB
    L2 --> LIB
    L3 --> LIB
@endmermaid

| 層 | CMake ターゲット | 参照できる層 | 責務 |
|---|---|---|---|
| アプリ | `layer_app`（STATIC） | middleware, library | 状態遷移と制御周期処理の統括 |
| ミドルウェア | `layer_middleware`（STATIC） | hal のインタフェース, library | 加減速ランプ・V/f 演算・過電流判定・ベクトル制御（副作用のない純粋ロジック）と、HAL を呼ぶ `inverter_io` |
| HAL | `layer_hal`（INTERFACE） | なし | ハードウェア抽象インタフェースの定義 |
| HAL | `layer_hal_sim`（STATIC） | hal のインタフェース, hardware | PC 用の模擬インバータ（HAL の実装） |
| HAL | `layer_hal_stm32`（STATIC） | hal のインタフェース, hardware, library | 実機 STM32G4 の PWM・電流計測・ゲート遮断（HAL の実装） |
| HAL | `layer_hal_board`（STATIC） | `layer_hal_stm32`, hardware | NUCLEO-G474RE のクロック・ピン・UART・割り込み |
| Hardware | `layer_hardware_sim`（STATIC） | なし | PC 用の模擬モータと仮想 PMSM |
| Hardware | `layer_hardware_stm32`（INTERFACE） | なし（CMSIS） | STM32G474 のレジスタの定義への入口 |
| Library | `layer_library`（STATIC） | なし | 共通の数学関数と定数 |
| main | `sim_inv`・`nucleo_g474re`（実行ファイル） | app, middleware, hal | DI とシナリオ実行・UART の操作と記録 |

## DIP（依存性逆転の原則）

**DIP**（Dependency Inversion Principle）は「上位のモジュールは下位のモジュールに依存せず、どちらも抽象に依存する」という設計原則です（SOLID の D）。
アプリ層はミドルウェア層の `inverter_io` を呼び、`inverter_io` は抽象 `HalInverter`（関数ポインタ ＋ `ctx`）だけを知ります。模擬インバータと実機のインバータがそれを実装します。
実行時の呼び出しは app → middleware → HAL の実装 → Hardware ですが、ソースコードの依存は HAL の実装 → `HalInverter` と逆向きになります。
どの実装を使うかは `main` だけが決めて渡します（DI：依存性の注入）。そのため、テストでは Fake HAL に、実機では STM32 の実装に、アプリ層とミドルウェア層を変えずに差し替えられます。
詳しくは設計書「アーキテクチャ設計書」4.1 節を参照してください。

## 依存ルールの機械的な強制

- グローバルな `include_directories()` は使わず、各層の include パスは
  `target_link_libraries` でリンクしたターゲットにだけ伝播します。
- 例：`layer_app` から `#include "hal_inverter.h"` や `#include "sim_motor.h"` と書くと、include パスが存在しないため
  **コンパイルエラー** になります（`ctest` の `arch.app_uses_hal_is_rejected` が毎回確かめます）。
- include パスだけでは防げない依存（main から Hardware 層など）は、`ctest` の `arch.layer_dependencies` が全ファイルの
  `#include` を調べて検査します。
- `library`・`01_app`・`02_middleware` と HAL のインタフェース（`03_hal/include`）は `<stdbool.h>` 以外の標準ヘッダを使用禁止です。
  `ctest` の `arch.no_stdlib_in_upper_layers` テストが自動検査します。

## シミュレーションシナリオ

| 時刻 | イベント | 期待される挙動 |
|---|---|---|
| 0.0 s | 起動（R = 20 Ω, L = 0.5 H） | STOP |
| 0.1 s | 50 Hz 運転指令 | RUN、50 Hz/s で加速（1.1 s 付近で 50 Hz・200 V・約 10 A） |
| 1.5 s | 負荷抵抗 20 Ω → 5 Ω | 電流が上昇し 15 A を超えた状態が 3 周期続いた周期（1.54 s）で FAULT ＆ ゲート遮断 |
| 〜2.5 s | — | FAULT 維持、電流は RL 時定数で減衰 |

状態遷移図は @ref app_state.h 、制御周期のシーケンス図は @ref app_tick を参照してください。
