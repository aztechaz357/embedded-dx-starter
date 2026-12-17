# アーキテクチャ概要 {#mainpage}

汎用インバータ模擬ソフトウェア `embedded-inverter-blueprint-c` は、組込み C 開発の
モダン化（DX）を示すためのミニマムモデルケースです。
物理フォルダ分割された **4 層レイヤードアーキテクチャ** と **依存性逆転の原則（DIP: Dependency Inversion Principle）** を採用し、
許可されていない依存方向の `#include` は CMake のターゲット定義によりコンパイルエラーになります。

## 4層レイヤード構造と DIP

@mermaid
flowchart TB
    subgraph EXE["sim_inv (app_main/main.c) : DI のみ"]
        MAIN["main()"]
    end
    subgraph L1["01_app : layer_app (STATIC)"]
        APP["app_state<br/>STOP / RUN / FAULT"]
    end
    subgraph L2["02_middleware : layer_middleware (STATIC)"]
        VF["control_vf<br/>ランプ / V/f / 過電流判定"]
    end
    subgraph L3["03_hal : layer_hal (INTERFACE)"]
        HAL["HalInverter<br/>関数ポインタ + ctx"]
    end
    subgraph L4["04_driver/sim : layer_driver_sim (STATIC)"]
        SIM["sim_motor<br/>RL 一次遅れ模擬モータ"]
    end
    subgraph L4B["04_driver/stm32 : layer_driver_stm32 (STATIC)"]
        STM["stm32_inverter<br/>TIM1 の PWM・ADC"]
    end

    APP -->|"uses"| VF
    APP -->|"depends on abstraction"| HAL
    SIM -.->|"implements (sim_motor_as_hal)"| HAL
    STM -.->|"implements (stm32_inverter_as_hal)"| HAL
    MAIN -->|"links"| APP
    MAIN -->|"links / injects HAL"| SIM
@endmermaid

| ターゲット | 種別 | 参照できる層 | 役割 |
|---|---|---|---|
| `layer_hal` | INTERFACE | なし（`03_hal/include` を公開） | ハードウェア抽象 I/F |
| `layer_middleware` | STATIC | なし（純粋ロジック） | 加減速ランプ・V/f・過電流判定 |
| `layer_app` | STATIC | `layer_middleware`, `layer_hal` | 状態遷移・制御ループ統括 |
| `layer_driver_sim` | STATIC | `layer_hal` | PC 用 RL 模擬モータ |
| `layer_driver_stm32` | STATIC | `layer_hal` | 実機 STM32G4 の PWM・電流計測・ゲート遮断 |
| `sim_inv` | 実行ファイル | `layer_app`, `layer_driver_sim` | DI とシミュレーション実行 |

## DIP（依存性逆転の原則）

**DIP**（Dependency Inversion Principle）は「上位のモジュールは下位のモジュールに依存せず、どちらも抽象に依存する」という設計原則です（SOLID の D）。
アプリ層は抽象 `HalInverter`（関数ポインタ ＋ `ctx`）だけを知り、模擬モータ（ドライバ層）がそれを実装します。
実行時の呼び出しは app → HAL → driver ですが、ソースコードの依存は driver → HAL と逆向きになります。
どの実装を使うかは `main` だけが決めて渡します（DI：依存性の注入）。そのため、テストでは Fake HAL、実機では PWM ドライバに、アプリ層を変えずに差し替えられます。
詳しくは設計書「アーキテクチャ設計書」4.1 節を参照してください。

## 依存ルールの機械的な強制

- グローバルな `include_directories()` は使わず、各層の include パスは
  `target_link_libraries` でリンクしたターゲットにだけ伝播します。
- 例：`layer_app` から `#include "sim_motor.h"` と書くと、include パスが存在しないため
  **コンパイルエラー** になります。
- `01_app`〜`03_hal` は `<stdbool.h>` 以外の標準ヘッダを使用禁止です。
  `ctest` の `arch.no_stdlib_in_upper_layers` テストが自動検査します。

## シミュレーションシナリオ

| 時刻 | イベント | 期待される挙動 |
|---|---|---|
| 0.0 s | 起動（R = 20 Ω, L = 0.5 H） | STOP |
| 0.1 s | 50 Hz 運転指令 | RUN、50 Hz/s で加速（1.1 s 付近で 50 Hz・200 V・約 10 A） |
| 1.5 s | 負荷抵抗 20 Ω → 5 Ω | 電流が上昇し 15 A を超えた状態が 3 周期続いた周期（1.54 s）で FAULT ＆ ゲート遮断 |
| 〜2.5 s | — | FAULT 維持、電流は RL 時定数で減衰 |

状態遷移図は @ref app_state.h 、制御周期のシーケンス図は @ref app_tick を参照してください。
