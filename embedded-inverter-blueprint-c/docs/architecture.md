# アーキテクチャ概要 {#mainpage}

汎用インバータ模擬ソフトウェア `embedded-inverter-blueprint-c` は、組込み C 開発の
モダン化（DX）を示すためのミニマムモデルケースです。
物理フォルダ分割された **4 層レイヤードアーキテクチャ** （Application → Middleware → HAL → Hardware）と共通の Library、 **依存性逆転の原則（DIP: Dependency Inversion Principle）** を採用し、
許可されていない依存は、コンパイルエラーか `ctest` の失敗になります。各層は 1 つのフォルダで、その中に複数のコンポーネント（C のソースファイル 1 つ = オブジェクトファイル 1 つ）を置きます。

## 4層レイヤード構造と DIP

```mermaid
flowchart TB
    MAIN["System: main<br/>app_main・firmware"]
    APP["Application 層<br/>01_app"]
    MW["Middleware 層<br/>02_middleware"]
    HAL["HAL 層<br/>03_hal"]
    HW["Hardware 層<br/>04_hardware"]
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
    subgraph L1["Application 層 01_app"]
        APP["app_state<br/>V/f 制御の制御周期"]
        AVEC["app_vec<br/>ベクトル制御の制御周期"]
        CORE["inverter_core<br/>STOP / RUN / FAULT・保護"]
        TASK["control_task<br/>割り込みとの共有"]
    end
    subgraph L2["Middleware 層 02_middleware"]
        VF["control_vf<br/>ランプ / V/f / 過電流判定"]
        VEC["control_vec<br/>ベクトル制御"]
        PARAM["control_param<br/>設定値の検査"]
        IO["inverter_io<br/>計測 / 電圧の指令 / 遮断"]
    end
    subgraph L3["HAL 層 03_hal"]
        HAL["hal_inverter<br/>インタフェース"]
        SIMI["sim_inverter・sim_vec_inverter<br/>模擬インバータ"]
        STM["stm32_inverter・board<br/>実機 STM32G4"]
    end
    subgraph L4["Hardware 層 04_hardware"]
        SIM["sim_motor・sim_pmsm<br/>模擬モータ"]
        REG["stm32_registers<br/>TIM1・ADC などのレジスタ"]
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
    SIMI --> SIM
    STM --> REG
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

## DIP（依存性逆転の原則）

**DIP**（Dependency Inversion Principle）は「上位のモジュールは下位のモジュールに依存せず、どちらも抽象に依存する」という設計原則です（SOLID の D）。
Application 層は Middleware 層の `inverter_io` を呼び、`inverter_io` は抽象 `HalInverter`（関数ポインタ ＋ `ctx`）だけを知ります。模擬インバータと実機のインバータがそれを実装します。
実行時の呼び出しは app → middleware → HAL の実装 → Hardware ですが、ソースコードの依存は HAL の実装 → `HalInverter` と逆向きになります。
どの実装を使うかは `main` だけが決めて渡します（DI：依存性の注入）。そのため、テストでは Fake HAL に、実機では STM32 の実装に、Application 層と Middleware 層を変えずに差し替えられます。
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

状態遷移図は @ref app_state.h 、制御方式に共通の状態遷移と保護は @ref inverter_core.h 、制御周期のシーケンス図は @ref app_tick を参照してください。
