# ソフトウェアアーキテクチャ設計書 — embedded-inverter-blueprint-c

| 項目 | 内容 |
|---|---|
| 対象 | `embedded-inverter-blueprint-c`（汎用インバータ模擬ソフトウェア、C11） |
| 版 | 1.0（2026-12-14） |
| 関連文書 | [テスト設計書](test-design.md) / [Rust 版アーキテクチャ設計書](../../../embedded-inverter-blueprint-rs/docs/design/architecture-design.md) / Doxygen 設計書（`just docs`） |

---

## 1. 目的と範囲

本書は、汎用インバータの制御ソフトウェアを PC 上で模擬する `embedded-inverter-blueprint-c` の構造と振る舞いを定義する。
対象は次の 16 のソフトウェア要素とする。

- Application 層 `inverter_core`（制御方式に共通の本体。状態遷移・保護・運転指令）
- Application 層 `app_state`（V/f 制御の制御周期の処理）
- Application 層 `app_vec`（ベクトル制御の制御周期の処理。`sim_inv --control vector` で使う）
- Application 層 `control_task`（制御周期の割り込みと共有データの保護。実機で使う。4.3 節）
- Middleware 層 `control_vf`
- Middleware 層 `control_vec`（ベクトル制御の座標変換・電流制御・速度制御。7.5 節）
- Middleware 層 `control_param`（動作中に変える設定値の検査。範囲・整数・STOP のときだけ）
- Middleware 層 `inverter_io`（Application 層の代わりに HAL を呼ぶ、インバータの入出力）
- HAL 層 `hal_inverter`（インタフェース）
- HAL 層 `sim_inverter`・`sim_vec_inverter`（PC 用の模擬インバータ）
- HAL 層 `stm32_inverter`（実機 STM32G4。4.2 節）と `board`（NUCLEO-G474RE。4.4 節）
- Hardware 層 `sim_motor`（PC 用の模擬モータ）、`sim_pmsm`（ベクトル制御用の仮想 PMSM。7.5 節）
- Hardware 層 `stm32_registers`（STM32G474 のレジスタの定義への入口）
- Library `lib_math`（共通の数学関数と定数）
- エントリポイント `app_main/main.c`（PC 用）
- ファームウェア `firmware/`（NUCLEO-G474RE 用のエントリポイント。4.4 節）

## 2. 要求事項

要求と仕様は USDM 形式で `spec/usdm/*.yaml` に書き、C 言語版と Rust 版で共有する。本書・テスト設計書・ソースコードは、以下の要求 ID（`REQ-…`）と仕様 ID（`SPEC-…`）で互いに追跡する。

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

| 品質特性 | 方針 |
|---|---|
| 移植性 | Application 層・Middleware 層・Library と HAL のインタフェースは OS・標準ライブラリに依存しない。ハードウェアへのアクセスは HAL 経由に限る |
| テスト容易性 | HAL を関数ポインタ構造体で注入する。テストでは Fake HAL を差し込み、実機なしで全分岐を検証する |
| 保守性 | 層ごとに物理フォルダと CMake ターゲットを分ける。許可していない依存はコンパイルエラーか ctest の失敗にする |
| 安全性 | 過電流保護を状態別処理より先に評価し、過電流が 3 周期続いた周期のうちにゲートを遮断する（1 周期だけのノイズでは止めない）。ASP3 を使うファームウェアだけは、1 ms ごとに判定し、5 回続いたら遮断する（4.4 節）。速い過電流はハードウェアが遮断する |
| 決定性 | 動的メモリ確保とグローバル変数を使わない。状態はすべて `AppContext`（ベクトル制御では `VecAppContext`）に集約する |

## 4. 論理構成（4 層レイヤード ＋ Library ＋ DIP：依存性逆転の原則）

各層は 1 つのフォルダで、その中に複数のコンポーネント（`.c` 1 つ = オブジェクトファイル 1 つ）を置く。層はすぐ下の層だけを使う（SPEC-ARCH-002）。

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

各層の中のコンポーネントは次のとおり。main と Library への線は、上の図と同じなので省いている。図の矢印は「使う」向きで、点線は HAL のインタフェースを実装していることを表す。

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

Hardware 層と main は Library を使わない。Hardware 層の模擬モータは、自分の定数と `math.h` を使う。

### 4.1 DIP（依存性逆転の原則）とは

**DIP** は **Dependency Inversion Principle**（依存性逆転の原則）の略で、オブジェクト指向設計の 5 原則 SOLID の「D」にあたる（Robert C. Martin が提唱）。次の 2 つを求める。

1. 上位のモジュール（方針を決める側）は、下位のモジュール（詳細を実装する側）に依存してはならない。どちらも抽象（インタフェース）に依存する。
2. 抽象は詳細に依存してはならない。詳細が抽象に依存する。

素直に作ると、上の層が具体的なハードウェアの関数を直接呼ぶため、ソースコードの依存も呼び出しと同じ向きになる。
この構成では、Middleware 層と HAL の実装の間に抽象 `HalInverter`（関数ポインタ ＋ `ctx` の構造体）を置き、依存の向きを次のように変えている。

| 要素 | 役割 | 依存先 |
|---|---|---|
| `01_app`（`inverter_core`・`app_state`・`app_vec`） | 上位：状態遷移と制御周期の方針 | Middleware 層の `InverterIo`（`app_vec` は `VecInverterIo`）だけを知る。HAL のヘッダは include パスに無い |
| `02_middleware`（`inverter_io`） | 上位：計測・電圧の指令・遮断の手順 | 抽象 `HalInverter`・`HalVectorInverter` だけを知る |
| `03_hal/include`（`HalInverter`） | 抽象：ハードウェアに求める操作（PWM 出力・電流読み出し・ゲート遮断）。ベクトル制御用には、三相の電圧と電流・回転子の角度を扱う `HalVectorInverter` を持つ | なし |
| `03_hal/sim`（`sim_inverter`・`sim_vec_inverter`） | 詳細：PC 用の模擬インバータ | 抽象を実装し（`sim_inverter_as_hal`・`sim_vec_inverter_as_hal`）、Hardware 層の模擬モータを使う |
| `03_hal/stm32`（`stm32_inverter`） | 詳細：実機の PWM と ADC | 抽象 `HalInverter` を実装し（`stm32_inverter_as_hal`）、Hardware 層のレジスタを使う |
| `app_main`・`firmware`（`main`） | 組み立て：どの実装を使うかを決める | Application 層・Middleware 層・HAL 層。Hardware 層は直接使わない |

実行時の呼び出しは「app → middleware → HAL の実装 → Hardware」の向きだが、ソースコードの依存は HAL の実装から抽象 `HalInverter` へ向く。これが「依存の逆転」である（上の図の点線）。

`main` だけが、具体的な実装を `inverter_io` につなぎ、それを Application 層に渡す。これを **DI**（Dependency Injection：依存性の注入）と呼ぶ。DIP が「依存をどちらへ向けるか」という設計原則であるのに対し、DI はそれを実現する手段（実装を外から渡す）である。

この構成で得られる効果:

- **テスト容易性**: コンポーネントテストでは、HAL の実装の代わりに Fake HAL を注入して全分岐を検証できる（テスト設計書 3 章）
- **移植性**: 模擬インバータと実機（STM32）の実装は、Application 層と Middleware 層を変更せずに入れ替えられる（4.2 節）。どちらを使うかは `main` が決める
- **保守性**: 依存の向きを CMake のターゲット定義と ctest で強制するので、層を飛ばした依存は自動で見つかる

### 4.2 HAL 層の実機の実装 `stm32_inverter`

対象は STM32G474（Cortex-M4F、170 MHz）。HAL の操作を、次のように周辺回路で実現する（SPEC-HW-001〜011・014〜016）。

```mermaid
flowchart LR
    subgraph CTRL["制御周期（app_tick から）"]
        SET["set_pwm_voltage"]
        READ["read_current_a"]
        OFF["gate_shutdown"]
        POLL["poll_hw_trip"]
    end
    subgraph ISR["TIM1 更新割り込み（キャリア周期ごと）"]
        UPD["stm32_inverter_on_pwm_update<br/>位相を進め、三相のデューティ比を計算"]
    end
    subgraph HW["周辺回路"]
        TIM["TIM1<br/>相補 PWM・デッドタイム"]
        ADC["ADC<br/>U・V 相の電流"]
    end
    OC["外部の過電流検出回路・<br/>ゲートドライバの異常出力"]
    OC -->|"BKIN 端子（Low で、その場で MOE = 0）"| TIM
    TIM -->|"遮断の記録（BIF）"| POLL
    SET -->|"電圧・周波数の指令"| UPD
    SET -->|"MOE = 1（遮断中のとき）"| TIM
    OFF -->|"MOE = 0（その場で遮断）"| TIM
    UPD -->|"CCR1〜3"| TIM
    TIM -->|"更新のたびに変換開始（TRGO）"| ADC
    ADC -->|"直近の計測値"| READ
```

| 項目 | 設計 | 理由 |
|---|---|---|
| 電圧指令の意味 | 線間電圧の実効値 [V] | 汎用インバータの仕様（200 V 級など）と同じ表し方にする |
| 三相の波形 | 正弦波に、三相の最大と最小の中点を打ち消す零相電圧を加える | 直流電圧を使い切れる（単純な正弦波より 15% 大きい電圧を出せる） |
| 電流の戻り値 | 三相のうち絶対値が最大の相 | 1 相だけでは 0 A 付近の瞬間に過電流を見落とす。平衡した三相なら、どの瞬間でも振幅の 86.6% 以上になる |
| 初期化 | 設定と ADC の応答を確かめ、失敗ならゲートを遮断したまま `false` を返す | 電流を測れないまま運転しない |
| 運転中の AD 変換の停止 | 電流を読むたびに変換終了の記録（JEOS）を消し、次に読むまでに変換が 1 回も終わっていなければ、電流を無限大と報告する（CSV では 999.999 A） | 最後の電流値を使い続けると、ソフトウェアの過電流保護が働かない |
| テストのしやすさ | 周辺回路のアドレスと待ち関数を `Stm32InverterPort` で渡す | PC のテストで、レジスタをメモリ上の構造体に差し替えられる |

使う前に知っておくこと:

- **出せる電圧の上限**: 線間電圧の実効値は、直流電圧 × (2 × `max_duty` − 1) ÷ √2 までになる。`max_duty` = 0.95 で 200 V を出すには、直流 315 V 以上が必要である。
- **過電流保護は 2 段にする**: ソフトウェアの判定（15 A）は、遮断まで 10 ms 以上（ASP3 を使うファームウェアでも数 ms）掛かることがあり、短絡のような速い過電流には間に合わない。速い過電流は、外部の過電流検出回路の信号を TIM1 のブレーキ入力で受け、ソフトウェアを介さずに遮断する（SPEC-HW-015・016）。

| 段 | 判定 | 遮断までの時間 | 役割 |
|---|---|---|---|
| ソフトウェア | 計測値が `oc_threshold_a`（15 A）を超えた、または NaN だった周期が `OC_TRIP_COUNT`（3）回続いた | 制御周期ごと。最初の超過から 2 周期待つ（仮想モータで約 18 ms ＋ 2 周期） | 過負荷・加速しすぎ |
| ソフトウェア（ASP3 を使うファームウェア） | 同じ判定が 1 ms ごとに 5 回続いた | 最初の超過の検出から 4 ms 待つ（[rtos-task-split.md](rtos-task-split.md) の 3 章） | 同上 |
| ハードウェア | 外部の回路が BKIN を Low にした | フィルタの約 50 ns ＋ デッドタイム ＋ 外部回路の遅れ | 短絡・ゲートドライバの異常 |

- **外部の回路が必要**: マイコンの中では過電流を検出していない。検出の電流値は外部の回路で決め、ソフトウェアのしきい値より高く、パワー半導体とモータが耐えられる値より低くする。
- **遮断した後**: 信号が戻っても自動では復帰しない。Application 層が次の制御周期で FAULT にし、異常リセットを待つ。運転中の電圧指令は MOE を書き直さないので、遮断を打ち消さない。
- **指令の受け渡し**: 電圧と周波数の指令は、制御周期の処理が書き、更新割り込みが読む。割り込みの処理を割り込み禁止区間で囲み、2 つの値を同じ周期の組で読む（4.3 節）。
- **実機では未確認**: レジスタに書く値は PC のテストで確かめたが、波形と電流の計測は [#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43) で確認する。

### 4.3 制御周期の割り込みと共有データの保護 `control_task`

実機では、制御周期をタイマ割り込みで動かす。`app_state` は排他をしないので、割り込みとメイン処理の両方から使うときは `control_task` を通す（SPEC-TASK-001〜004）。PC の `sim_inv` は割り込みを使わないため、`app_state` を直接呼ぶ。

```mermaid
flowchart LR
    MAIN["メイン処理<br/>運転・停止・状態の表示"]
    subgraph CS["割り込み禁止区間の中だけで触る"]
        TASK["control_task<br/>AppContext ＋ ジッタの計測"]
        DRV["stm32_inverter<br/>電圧・周波数の指令"]
        TASK -->|"inverter_io → HAL"| DRV
    end
    T["制御周期の割り込み<br/>（優先度: 低）"]
    P["PWM の更新割り込み<br/>（優先度: 高）"]
    MAIN -->|"control_task_start / stop / get_status"| TASK
    T -->|"control_task_on_timer"| TASK
    P -->|"lock → on_pwm_update → unlock"| DRV
```

| 項目 | 設計 | 理由 |
|---|---|---|
| 排他の方法 | 割り込み禁止区間。入る前の状態（PRIMASK）を保存し、出るときに戻す | 割り込みの中では、ほかの処理を待つロックを使えない。必ず「許可」に戻すと、外側の禁止区間を壊す |
| マイコンとの境界 | 割り込み禁止とカウンタを関数ポインタ `ControlPort` で注入する | Application 層を標準ヘッダ・マイコンのヘッダに依存させない（SPEC-ARCH-003）。PC のテストで差し替えられる |
| 状態の読み出し | `control_task_get_status` で、状態と変数をまとめてコピーする | 別々に読むと、間に割り込みが入って別の周期の値が混ざる |
| ジッタの計測 | 割り込みに入った時刻の間隔と、設定した周期の差の最大 | 1 周期ごとの記録をためずに、最悪値だけを残せる |
| データ競合の検査 | `just tsan`（ThreadSanitizer）を CI で実行する | C では、排他を忘れてもコンパイルエラーにならない |

ボード側のコード（PRIMASK・サイクルカウンタ・割り込みの優先度）は [board.c](../../layers/03_hal/nucleo_g474re/src/board.c) にある（4.4 節）。

使う前に知っておくこと:

- **PWM の更新割り込みも囲む**: `stm32_inverter` の指令は電圧と周波数の 2 つの値なので、`stm32_inverter_on_pwm_update` の呼び出しも同じ `lock` / `unlock` で囲む。囲み忘れはコンパイラも `just tsan` も検出できない。
- **割り込みを待たせる時間**: 制御周期の処理の間は、PWM の更新割り込みも待たされる。待つ時間の目安は `exec_max` で、キャリア周期（10 kHz なら 100 µs）より十分に短いことを実機で確かめる。
- **ASP3 を使うファームウェア**: 1 回の処理を 2 つに分け、1 ms のタスクが `control_task_on_protect`（計測と判定）を、5 ms のタスクが `control_task_on_control`（状態・ランプ・電圧）を呼ぶ。それぞれの全体を割り込み禁止区間で行うので、保護が止めた出力を入れ直すことはない（SPEC-FW-008〜010）。
- **割り込みの抜け**: 割り込みを 1 回取りこぼすと、間隔が約 2 倍と計測される。加減速の計算は設定した周期のまま行うので、補正はしない。
- **実機では未計測**: PC のテストでは割り込みをスレッドで代用した。実機のジッタは [#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43) で計測する。

### 4.4 ファームウェアと仮想評価ボード

`firmware/` は、各層のライブラリを NUCLEO-G474RE で動くファームウェアに組み立てる（SPEC-FW-001〜004）。レジスタと割り込みコントローラは、HAL 層の `board` の関数だけで操作する。できたファイルは、実機と[仮想評価ボード](../../../tools/virtual-board/README.md)のどちらでもそのまま動く（SPEC-FW-005）。

```mermaid
flowchart LR
    subgraph FW["ファームウェア nucleo_g474re.elf（実機と同じもの）"]
        MAIN["main.c・inverter_app.c<br/>組み立て・UART の指令と記録"]
        BOARD["board.c（HAL 層）<br/>クロック・ピン・UART・割り込み"]
        TASK["control_task ＋ app_state<br/>＋ inverter_io"]
        DRV["stm32_inverter"]
        MAIN --> TASK --> DRV
        MAIN --> BOARD
    end
    subgraph VB["仮想評価ボード（Renode）"]
        TIM["TIM1"]
        ADC["ADC1"]
        MOTOR["インバータの主回路<br/>＋ 誘導電動機"]
        UART["LPUART1"]
        TIM -->|"三相の電圧"| MOTOR -->|"U・V 相の電流"| ADC
        TIM -->|"変換開始"| ADC
    end
    DRV --> TIM
    ADC --> DRV
    BOARD --> UART
    UART <-->|"CSV・指令"| VIEW["波形表示ツール<br/>自動テスト"]
```

| 項目 | 設計 | 理由 |
|---|---|---|
| クロック | 内蔵の HSI16 から PLL で 170 MHz | 外付けの水晶の有無に左右されない |
| 割り込みの優先度 | PWM の更新（1）→ UART の受信（14）→ 制御周期の SysTick（15、最低） | 制御周期の計算中も、割り込み禁止区間のほかは PWM の更新を待たせない |
| UART | LPUART1（PA2 / PA3）。送信はメイン処理、受信は割り込みでバッファにためる | ST-LINK の仮想 COM ポートにつながるので、USB ケーブル 1 本で使える |
| CPU の異常 | HardFault で MOE だけを 0 にして止まる | 端子をオフのレベルに保つ設定（OSSI・OSSR）を残したまま遮断する |
| 遮断信号 | PB12（TIM1 の BKIN）。Low で遮断し、内部プルダウンを使う | 配線が外れたら遮断側になる。外部の回路は 4.7 kΩ 程度で 3.3 V にプルアップする |
| デバッガで止めたとき | TIM1 も止める（DBGMCU） | 電圧を出したまま制御だけが止まることを防ぐ |

この表は、リアルタイム OS を使わないファームウェアのものである。リアルタイム OS の ASP3 を使うファームウェアは、同じ本体（`firmware/inverter_app.c`）を、周期の違う 3 つのタスクから呼ぶ（SPEC-FW-008〜011）。

| タスクの周期 | 処理 |
|---|---|
| 1 ms | 電流の計測と、過電流（5 回連続）・ハードウェアの遮断の判定。異常なら出力を止める |
| 5 ms | 状態の切り替え、加減速ランプ、V/f 制御の計算、電圧の指令 |
| 10 ms | 記録 |

分け方と回数の理由は [rtos-task-split.md](rtos-task-split.md)、優先度の違いは [rtos/README.md](../../rtos/README.md) にある。本書の 6〜9 章は、1 つの制御周期（10 ms）で動かす場合を説明する。

#### 調整用のファームウェア

設定値を動作中に変える指令と、変数を選ぶ指令（SPEC-FW-012〜014）は、別のファイル `nucleo_g474re_tune.elf` だけに入れる。同じソースを `INVERTER_TUNE` を定義してビルドし、`firmware/inverter_tune.c` を足したもので、仮想評価ボードだけで使う。書き込み用の `.bin` は作らない。実機に書き込む `nucleo_g474re.elf` は、これらの指令を断る（SPEC-FW-015）。ASP3 を使う調整用は、`INVERTER_CAPTURE` も定義して `firmware/inverter_capture.c` を足し、1 ms ごとの電流を記録する（SPEC-FW-016）。

| 項目 | 設計 | 理由 |
|---|---|---|
| 値の検査と反映 | `control_task_set_param` が、1 つの割り込み禁止区間で行う | 検査してから反映するまでの間に、STOP から RUN に変わることがない |
| 選んだ変数の値 | CSV の値と一緒に `ControlStatus` へ写し取り、後から送る | 1 行の中で時刻がずれない |
| 変数の選択の切り替え | 返事を送った直後に、送る処理が切り替える | 返事より前に、新しい選択の行が届くことがない |
| 一覧の送信 | 1 行ごとに、新しい記録があれば先に送る | 一覧は約 400 文字で 35 ms 掛かり、続けて送ると CSV の行が抜ける |
| 1 ms ごとの記録 | 保護の判定の後に 1 ms のタスクがメモリへ写し、止めてから表示のタスクが送る | 判定を遅らせない。送っている間は書かないので、読み書きが重ならない |

設計の判断は [debug-tool.md](debug-tool.md) の 9 章と 10 章にある。

仮想モータで動かして分かったこと: 負荷 20 N·m を急に掛けると、相電流が 15 A を超えてからゲートを遮断するまで約 18 ms 掛かった。計測が 10 ms ごとで、計測値が振幅の 86.6〜100% の間で変わるため、しきい値の近くでは 1 制御周期では検出できないことがある。計測値がしきい値を超えた周期のうちには遮断しており、仕様（SPEC-PROT-003）は満たす。そのため、4.2 節のハードウェアの遮断を加えた。過電流が 3 周期続くまで待つようにした（ADR-10）後は、ソフトウェアの遮断がさらに 2 周期（20 ms）遅れる（仮想評価ボードの VB-05 は 50 ms 以内を合格とする）。U-V 間の短絡では、15 A を超えてから 0.02 ms 以内に遮断し、電流は 50 A を超えない（平均電圧による目安）。

残っている制限: モータが惰性で回っている間に運転し直すと、過電流で FAULT になる（仮想モータでは約 1480 rpm で確認）。止まるのを待ってから運転する。回転中の再始動（速度を探してから電圧を掛ける処理）は実装していない。

## 5. クラス図

C 言語の構造体を「クラス」、構造体を第 1 引数に取る関数を「メソッド」として表す。

```mermaid
classDiagram
    direction LR
    class AppContext {
        <<struct / 01_app>>
        -InverterIo io
        -InverterCore core
        -float current_a
        -float voltage_v
        +app_init(io, cfg) void
        +app_start(target_hz) void
        +app_stop() void
        +app_reset_fault() void
        +app_protect() void
        +app_control(dt_s) void
        +app_tick(dt_s) void
        +app_get_state() InvState
        +app_get_freq_hz() float
        +app_get_voltage_v() float
        +app_get_current_a() float
    }
    class InverterCore {
        <<struct / 01_app>>
        +VfController ramp
        +OcFilter oc_filter
        +InvState state
        +bool run_cmd
        +inv_core_init(cfg) void
        +inv_core_start(target_hz) void
        +inv_core_stop() void
        +inv_core_reset_fault() void
        +inv_core_protect(overcurrent, hw_tripped) bool
        +inv_core_step(dt_s) InvStep
        +inv_core_is_stopped() bool
    }
    class InvStep {
        <<enumeration>>
        INV_STEP_IDLE
        INV_STEP_START
        INV_STEP_OUTPUT
        INV_STEP_SHUTDOWN
    }
    class InvState {
        <<enumeration>>
        INV_STATE_STOP
        INV_STATE_RUN
        INV_STATE_FAULT
    }
    class VfController {
        <<struct / 02_middleware>>
        -VfConfig cfg
        -float freq_hz
        -float target_hz
        +vf_init(cfg) void
        +vf_reset() void
        +vf_set_target(target_hz) void
        +vf_ramp_step(dt_s) float
        +vf_get_freq_hz() float
    }
    class VfConfig {
        <<struct / 02_middleware>>
        +float v_per_hz
        +float max_voltage_v
        +float accel_rate_hz_s
        +float oc_threshold_a
        +unsigned int oc_trip_count
        +vf_calc_voltage(freq_hz) float
        +vf_is_overcurrent(current_a) bool
    }
    class OcFilter {
        <<struct / 02_middleware>>
        +unsigned int count
        +oc_filter_reset() void
        +oc_filter_update(trip_count, overcurrent) bool
        +oc_filter_get_count() unsigned int
    }
    class InverterIo {
        <<struct / 02_middleware>>
        -const HalInverter* hal
        +inverter_io_init(hal) void
        +inverter_io_measure() InverterInput
        +inverter_io_output(voltage_v, freq_hz) void
        +inverter_io_shutdown() void
    }
    class HalInverter {
        <<interface / 03_hal>>
        +set_pwm_voltage(ctx, voltage_v, freq_hz) void
        +read_current_a(ctx) float
        +gate_shutdown(ctx) void
        +poll_hw_trip(ctx) bool
        +void* ctx
    }
    class SimInverter {
        <<struct / 03_hal/sim>>
        -SimMotor motor
        +sim_inverter_init(r_ohm, l_h) void
        +sim_inverter_set_load_ohm(r_ohm) void
        +sim_inverter_step(dt_s) void
        +sim_inverter_as_hal() HalInverter
    }
    class SimMotor {
        <<struct / 04_hardware>>
        -float r_ohm
        -float l_h
        -float current_a
        -float voltage_v
        -float freq_hz
        -bool gate_on
        +sim_motor_init(r_ohm, l_h) void
        +sim_motor_set_resistance(r_ohm) void
        +sim_motor_step(dt_s) void
        +sim_motor_apply_voltage(voltage_v, freq_hz) void
        +sim_motor_open_gate() void
        +sim_motor_get_current_a() float
    }
    AppContext *-- InverterCore : 保持
    InverterCore *-- VfController : ramp
    InverterCore *-- OcFilter : 保持
    InverterCore --> InvState : state
    InverterCore ..> InvStep : 戻り値
    AppContext *-- InverterIo : 注入（コピー）
    InverterIo o-- HalInverter : 注入（ポインタ）
    VfController *-- VfConfig : 保持
    SimInverter ..|> HalInverter : sim_inverter_as_hal() で実装
    SimInverter *-- SimMotor : 保持
```

| 要素 | 設計上の要点 |
|---|---|
| `InverterIo` | Application 層が使う入出力。HAL へのポインタを 1 つ持ち、計測・電圧の指令・遮断を HAL の呼び出しに変える。Application 層のヘッダには HAL の型が現れない |
| `HalInverter` | 関数ポインタ 4 本と `void *ctx` を持つ。C で「インタフェース」を表す定石。`ctx` が実装ごとの状態（`SimInverter *` など）を指す |
| `InverterCore` | 制御方式に共通の状態遷移・保護・運転指令。`AppContext` と `VecAppContext` が 1 つずつ持つ。入出力は呼ばず、この周期に行うことを `InvStep` で返す（ADR-12） |
| `AppContext` | アプリが持つ状態をすべて集約したもの。グローバル変数を使わないので、テストごとに新しい状態を作れる |
| `VfController` / `VfConfig` | 状態を持つランプ処理と、状態を持たない計算（`vf_calc_voltage`・`vf_is_overcurrent`）に分けている |
| `OcFilter` | 過電流の判定が連続した周期の数を持ち、`VfConfig` の `oc_trip_count`（3）回続いたらトリップを返す。`InverterCore` が 1 つ持つ（ADR-10） |
| `SimInverter` | 模擬モータ `SimMotor` を HAL として使えるようにする。`sim_inverter_as_hal()` で自分を `ctx` に入れた `HalInverter` を返す |

## 6. 状態遷移図

```mermaid
stateDiagram-v2
    [*] --> STOP : app_init
    STOP --> RUN : tick [run_cmd]
    RUN --> RUN : tick / ランプ・V/f 出力
    RUN --> STOP : tick [!run_cmd かつ freq ≤ 0] / gate_shutdown
    STOP --> FAULT : tick [|I| > 15 A か NaN が 3 周期連続・ハードウェア遮断のどちらか] / gate_shutdown
    RUN --> FAULT : tick [|I| > 15 A か NaN が 3 周期連続・ハードウェア遮断のどちらか] / gate_shutdown
    FAULT --> FAULT : tick / 出力停止を維持
    FAULT --> STOP : app_reset_fault

    note right of RUN
        STOP から遷移した周期にも
        ランプと電圧の指令を行う
    end note
    note right of FAULT
        app_start は無視（SPEC-PROT-006）
        過電流判定は FAULT 中には行わない
        FAULT への遷移で過電流の連続の数を 0 に戻す
    end note
    note left of STOP
        過電流が 1〜2 周期で途切れたら
        連続の数を 0 に戻し、遷移しない（SPEC-PROT-011・012）
    end note
```

**状態遷移表**（`—` は遷移しないことを表す。イベントは各周期の `app_tick` の評価順に並べている）

| 現在の状態 ＼ イベント | 過電流（\|I\| > 15 A）が 3 周期連続、またはハードウェア遮断 | 過電流が 1〜2 周期連続 | `run_cmd` = true | `run_cmd` = false かつ 0 Hz 到達 | `app_reset_fault` |
|---|---|---|---|---|---|
| **STOP** | → FAULT（ゲート遮断） | —（連続の数を数えるだけ） | → RUN（同じ周期でランプ開始） | — | —（無視） |
| **RUN** | → FAULT（ゲート遮断） | RUN（連続の数を数え、運転を続ける） | RUN（ランプ・V/f 出力） | → STOP（ゲート遮断） | —（無視） |
| **FAULT** | —（判定しない） | —（判定しない） | —（`app_start` 自体を無視） | — | → STOP |

過電流の連続の数は、middleware の判定器 `OcFilter`（`oc_filter_update` / `oc_filter_reset`）が持つ。過電流でない周期・初期化・FAULT への遷移で 0 に戻る（SPEC-PROT-012）。

## 7. アクティビティ図

### 7.1 制御周期処理 `app_tick`

計測と判定（下の図の `state ?` より前）は `app_protect`、その後は `app_control` が行う。`app_tick` は 2 つを順に呼ぶ。状態・運転指令・過電流の連続の数・ランプの処理は、どちらも `inverter_core`（`inv_core_protect` と `inv_core_step`）が行う。FAULT にした周期は、`app_control` が何もしないので電圧を指令しない。

```mermaid
flowchart TD
    S((開始)) --> A["(current_a, hw_tripped) = inverter_io_measure()"]
    A --> A2{"state ≠ FAULT ?"}
    A2 -- No --> C
    A2 -- Yes --> A3["oc_tripped = oc_filter_update(<br/>|current_a| > oc_threshold_a または NaN)<br/>（3 周期連続で true、途切れたら 0 から数え直す）"]
    A3 --> B{"hw_tripped または oc_tripped ?"}
    B -- Yes --> F1["state = FAULT<br/>run_cmd = false<br/>vf_reset()・oc_filter_reset()<br/>voltage_v = 0"]
    F1 --> F2["inverter_io_shutdown()"]
    F2 --> E((終了))
    B -- No --> C{"state ?"}
    C -- STOP --> D{"run_cmd ?"}
    D -- No --> E
    D -- Yes --> D2["state = RUN"]
    D2 --> R
    C -- RUN --> R["freq = vf_ramp_step(dt)"]
    C -- FAULT --> E
    R --> G{"!run_cmd かつ freq ≤ 0 ?"}
    G -- Yes --> H1["state = STOP<br/>voltage_v = 0"]
    H1 --> H2["inverter_io_shutdown()"]
    H2 --> E
    G -- No --> I["voltage_v = vf_calc_voltage(freq)"]
    I --> J["inverter_io_output(voltage_v, freq)"]
    J --> E
```

### 7.2 加減速ランプ `vf_ramp_step`

```mermaid
flowchart TD
    S((開始)) --> A["step = accel_rate_hz_s × dt"]
    A --> B{"freq と target の比較"}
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
    B -- "freq == target" --> Z["return freq"]
    Z --> E((終了))
```

### 7.3 シミュレーション実行 `main`

```mermaid
flowchart TD
    S((開始)) --> A["sim_inverter_init(R=20 Ω, L=0.5 H)<br/>hal = sim_inverter_as_hal()<br/>inverter_io_init(io, hal)<br/>app_init(io, cfg)"]
    A --> B["CSV ヘッダを出力"]
    B --> L{"k ≤ 250 ?"}
    L -- No --> E((終了))
    L -- Yes --> C{"k == 10 ?"}
    C -- Yes --> C1["app_start(50 Hz)"]
    C -- No --> D
    C1 --> D{"k == 150 ?"}
    D -- Yes --> D1["sim_inverter_set_load_ohm(5 Ω)"]
    D -- No --> T
    D1 --> T["app_tick(0.01 s)"]
    T --> P["CSV 1 行を出力"]
    P --> M["sim_inverter_step(0.01 s)"]
    M --> K["k++"]
    K --> L
```

### 7.4 ベクトル制御の制御周期 `vec_app_tick`

`sim_inv --control vector` で使う。状態遷移・停止・保護は 7.1 節と同じ `inverter_core` が行い、違いは計測（三相の電流と角度）と、電圧の求め方（速度制御 → 電流制御）である。

```mermaid
flowchart TD
    S((開始)) --> A["(iu, iv, iw, θm, hw_tripped) = vec_inverter_io_measure()"]
    A --> A2["speed_hz = vec_update_speed(θm)<br/>θe = 極対数 × θm<br/>(id, iq) = Park(Clarke(iu, iv, iw), θe)<br/>current_a = √(id² + iq²)"]
    A2 --> B{"state ≠ FAULT かつ<br/>（hw_tripped または 三相のどれかが過電流 または NaN の周期が 3 回連続）?<br/>（連続の数は判定器が数え、途切れたら 0 に戻す）"}
    B -- Yes --> F1["state = FAULT<br/>run_cmd = false<br/>ランプを 0 Hz に戻す・oc_filter_reset()<br/>voltage_v = 0"]
    F1 --> F2["inverter_io_shutdown()"]
    F2 --> E((終了))
    B -- No --> C{"state ?"}
    C -- STOP --> D{"run_cmd ?"}
    D -- No --> E
    D -- Yes --> D2["積分項を消す<br/>state = RUN"]
    D2 --> R
    C -- RUN --> R["ref_hz = vf_ramp_step(dt)"]
    C -- FAULT --> E
    R --> G{"!run_cmd かつ ref_hz ≤ 0 ?"}
    G -- Yes --> H1["state = STOP<br/>voltage_v = 0"]
    H1 --> H2["inverter_io_shutdown()"]
    H2 --> E
    G -- No --> I["id* = 0<br/>iq* = vec_speed_pi(ref_hz, speed_hz)"]
    I --> J["(vd, vq) = vec_current_pi(id*, iq*, id, iq, ωe)<br/>voltage_v = √(vd² + vq²)"]
    J --> K["(vu, vv, vw) = 逆 Park・逆 Clarke(vd, vq, θe)<br/>vec_inverter_io_output(vu, vv, vw)"]
    K --> E
```

### 7.5 ベクトル制御のブロック図

速度制御の外側のループ（目標の q 軸電流を決める）と、電流制御の内側のループ（dq 軸の電圧を決める）の 2 段で構成する。回転子の角度は位置センサから読む（仮想 PMSM では真の角度を返す）。

```mermaid
flowchart LR
    CMD["run &lt;Hz&gt;"] --> RAMP["ランプ<br/>50 Hz/s"]
    RAMP -- "速度の目標" --> SPI["速度 PI<br/>vec_speed_pi<br/>|iq*| ≤ iq_max_a"]
    SPD["速度<br/>vec_update_speed"] -- "速度" --> SPI
    SPI -- "iq*" --> CPI["電流 PI（d 軸・q 軸）<br/>vec_current_pi<br/>非干渉化・電圧の円制限"]
    ZERO["id* = 0"] --> CPI
    CPI -- "vd, vq" --> INV["vec_inv_park / vec_inv_clarke"]
    INV -- "vu, vv, vw" --> M["仮想 PMSM<br/>（HalVectorInverter）"]
    M -- "iu, iv, iw" --> FWD["vec_clarke / vec_park"]
    FWD -- "id, iq" --> CPI
    M -- "θm" --> SPD
    M -- "θm" --> ANG["θe = 極対数 × θm"]
    ANG -. "θe" .-> INV
    ANG -. "θe" .-> FWD
```

## 8. シーケンス図

Application 層は、HAL を `inverter_io`（Middleware 層）を通して呼ぶ。図では 1 本の線にまとめ、HAL の関数名で示す。状態遷移・保護・ランプの処理は `inverter_core` を通して行うが、図では呼び出し元の `app_state`・`app_vec` にまとめて示す。

### 8.1 起動と依存性注入

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant Sim as SimInverter
    participant IO as InverterIo
    participant App as AppContext
    participant VF as VfController
    Main->>Sim: sim_inverter_init(&motor, 20.0, 0.5)
    Main->>Sim: sim_inverter_as_hal(&motor)
    Sim-->>Main: HalInverter{ fn ptrs, ctx=&motor }
    Main->>IO: inverter_io_init(&io, &hal)
    Main->>App: app_init(&app, &io, &cfg)
    App->>VF: vf_init(&core.ramp, cfg)
    Note over App: state = STOP, run_cmd = false
```

### 8.2 通常運転の 1 周期（RUN）

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant App as app_tick
    participant VF as control_vf
    participant HAL as inverter_io → HalInverter（SimInverter）
    Main->>App: app_tick(&app, 0.01)
    App->>HAL: read_current_a(ctx)
    HAL-->>App: current_a
    App->>VF: vf_is_overcurrent(cfg, current_a)
    VF-->>App: false
    App->>VF: vf_ramp_step(&core.ramp, 0.01)
    VF-->>App: freq_hz
    App->>VF: vf_calc_voltage(cfg, freq_hz)
    VF-->>App: voltage_v
    App->>HAL: set_pwm_voltage(ctx, voltage_v, freq_hz)
    Note over HAL: gate_on = true
    Main->>Main: printf（CSV 1 行）
    Main->>HAL: sim_inverter_step(&motor, 0.01)
    Note over HAL: i += dt·(V − R·i)/L
```

### 8.3 負荷急変から過電流トリップまで（t = 1.50〜1.54 s）

```mermaid
sequenceDiagram
    autonumber
    participant Main as main()
    participant App as app_tick
    participant VF as control_vf
    participant HAL as inverter_io → SimInverter
    Main->>HAL: sim_inverter_set_load_ohm(5.0)（k = 150）
    Main->>App: app_tick（t = 1.50）
    App->>HAL: read_current_a()
    HAL-->>App: 10.000 A
    App->>HAL: set_pwm_voltage(200 V)
    Main->>HAL: sim_inverter_step → 13.000 A
    Main->>App: app_tick（t = 1.51）
    App->>HAL: read_current_a()
    HAL-->>App: 13.000 A（しきい値以下）
    App->>VF: oc_filter_update(false) → 連続 0
    App->>HAL: set_pwm_voltage(200 V)
    Main->>HAL: sim_inverter_step → 15.700 A
    Main->>App: app_tick（t = 1.52）
    App->>HAL: read_current_a()
    HAL-->>App: 15.700 A
    App->>VF: vf_is_overcurrent(15.700) → true
    App->>VF: oc_filter_update(true) → 連続 1（false）
    App->>HAL: set_pwm_voltage(200 V)（運転を続ける）
    Main->>HAL: sim_inverter_step → 18.130 A
    Main->>App: app_tick（t = 1.53）
    App->>VF: oc_filter_update(true) → 連続 2（false）
    App->>HAL: set_pwm_voltage(200 V)（運転を続ける）
    Main->>HAL: sim_inverter_step → 20.317 A
    Main->>App: app_tick（t = 1.54）
    App->>HAL: read_current_a()
    HAL-->>App: 20.317 A
    App->>VF: oc_filter_update(true) → 連続 3
    VF-->>App: true（トリップ）
    App->>VF: vf_reset()・oc_filter_reset()
    App->>HAL: gate_shutdown()
    Note over App: state = FAULT（同じ周期に PWM は出さない）
    Main->>HAL: sim_inverter_step → 18.285 A（V = 0 V で減衰）
```

### 8.4 停止指令から停止まで

```mermaid
sequenceDiagram
    autonumber
    participant User as 上位（操作）
    participant App as AppContext
    participant VF as control_vf
    participant HAL as inverter_io → HalInverter
    User->>App: app_stop()
    App->>VF: vf_set_target(0)
    Note over App: run_cmd = false
    loop freq > 0 の間（毎周期）
        App->>VF: vf_ramp_step(dt)
        VF-->>App: freq（50 Hz/s で減少）
        App->>HAL: set_pwm_voltage(V/f, freq)
    end
    App->>VF: vf_ramp_step(dt)
    VF-->>App: 0 Hz
    App->>HAL: gate_shutdown()
    Note over App: state = STOP
```

### 8.5 異常リセットと再起動

```mermaid
sequenceDiagram
    autonumber
    participant User as 上位（操作）
    participant App as AppContext
    participant VF as control_vf
    User->>App: app_start(50)（FAULT 中）
    Note over App: 無視（SPEC-PROT-006）
    User->>App: app_reset_fault()
    App->>VF: vf_reset()
    Note over App: state = STOP, run_cmd = false, voltage_v = 0
    User->>App: app_start(50)
    App->>VF: vf_set_target(50)
    Note over App: 次の app_tick で RUN
```

### 8.6 ベクトル制御の 1 行分（100 µs × 100 回）

CSV の 1 行（10 ms）の間に、制御周期（100 µs）と仮想 PMSM の計算を 100 回くり返す。行は最初の制御周期の直後の値を出す。C 言語版は V/f 制御と同じく `float` で計算する。

```mermaid
sequenceDiagram
    autonumber
    participant Main as run_vector_row()
    participant App as VecAppContext（app_vec）
    participant VEC as ベクトル制御（middleware）
    participant HAL as inverter_io → HalVectorInverter（SimVecInverter）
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
            Main->>Main: printf（CSV 1 行。j = 0 のときだけ）
        end
        Main->>HAL: sim_vec_inverter_step(&pmsm, 1e-4)
        Note over HAL: dq 軸の電圧方程式・トルク・運動方程式
    end
```

## 9. タイミングチャート

標準シナリオ（制御周期 10 ms、全 2.5 s）での信号の時間変化を示す。

### 9.1 全体（0〜2.5 s）

```mermaid
gantt
    title 標準シナリオのタイミング（横軸は秒）
    dateFormat x
    axisFormat %-S.%L
    tickInterval 250millisecond
    section 状態
    STOP                 : 0, 100
    RUN                  : 100, 1540
    FAULT                : crit, 1540, 2500
    section run_cmd
    ON                   : 100, 1540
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
    運転指令 50 Hz       : milestone, 100, 0ms
    50 Hz・200 V 到達    : milestone, 1090, 0ms
    負荷急変             : milestone, 1500, 0ms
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
    0（FAULT 中は数えない） : 1550, 1580
    section 状態
    RUN          : 1480, 1540
    FAULT        : crit, 1540, 1580
    section ゲート
    ON           : 1480, 1540
    OFF          : crit, 1540, 1580
    section 負荷抵抗
    20 Ω         : 1480, 1500
    5 Ω          : crit, 1500, 1580
```

`t = 1.50 s` の周期で抵抗が 5 Ω に変わる。電流の応答は 1 周期遅れて `t = 1.51 s` の計測に現れ（13.000 A）、`t = 1.52 s` の計測（15.700 A）で初めてしきい値 15 A を超える。
過電流が 3 周期続くまでは運転を続け（SPEC-PROT-011）、3 周期目の `t = 1.54 s`（20.317 A）でゲートを遮断する。
1 周期だけの計測ノイズでは止めないための待ちで、遮断は最初の超過から 2 周期（20 ms）遅れる。短い時間で素子を壊す大きな過電流は、ハードウェアの遮断（4.2 節、SPEC-PROT-009）が制御周期を待たずに止める。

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
embedded-inverter-blueprint-c/
├── layers/
│   ├── 01_app/          include/inverter_core.h  src/inverter_core.c
│   │                    include/app_state.h      src/app_state.c
│   │                    include/control_task.h   src/control_task.c
│   │                    include/app_vec.h        src/app_vec.c
│   ├── 02_middleware/   include/control_vf.h     src/control_vf.c
│   │                    include/control_vec.h    src/control_vec.c
│   │                    include/control_param.h  src/control_param.c
│   │                    include/inverter_io.h    src/inverter_io.c
│   ├── 03_hal/          include/hal_inverter.h
│   │   ├── sim/            sim_inverter・sim_vec_inverter
│   │   ├── stm32/          stm32_inverter・stm32_pwm_calc
│   │   └── nucleo_g474re/  board
│   └── 04_hardware/
│       ├── sim/            sim_motor・sim_pmsm
│       └── stm32/          include/stm32_registers.h
├── library/             include/lib_math.h       src/lib_math.c
├── app_main/main.c                 # DI とシナリオ（PC 用。--control で V/f 制御とベクトル制御を選ぶ）
├── scenarios/                      # sim_inv --commands 用の指令ファイル
├── firmware/                       # NUCLEO-G474RE 用の main.c・inverter_app.c（本体）・inverter_tune.c・inverter_capture.c（調整用だけ）・リンカスクリプト
├── rtos/                           # リアルタイム OS（ASP3）を使うファームウェア。本体は inverter_app.c を使う
├── tests/                          # GoogleTest。テストレベルごとのフォルダ（テスト設計書 2 章を参照）
├── cmake/check_layer_dependencies.cmake・check_layer_includes.cmake   # 層の検査
└── CMakeLists.txt
```

### 依存ルールを機械的に強制する仕組み

1. `include_directories()` で全体に include パスを足すことはしない。各層の `include/` は、`target_link_libraries` でリンクしたターゲットにだけ伝わる。
   - 例: `layer_app` で `#include "hal_inverter.h"` と書くと、include パスがないためコンパイルエラーになる（ctest の `arch.app_uses_hal_is_rejected`・`arch.app_calls_hal_is_rejected` が毎回確かめる）。
2. include パスだけでは防げない依存は、ctest の `arch.layer_dependencies` が全ファイルの `#include` を調べて見つける（SPEC-ARCH-002）。
   - 例: main は HAL の実装をリンクするので、その先の Hardware 層のヘッダも include パスに入る。`main.c` で使うと、この検査が失敗する。
   - Middleware 層で HAL を使ってよいのは `inverter_io.c` だけであることも調べる。
3. ctest の `arch.no_stdlib_in_upper_layers` で、Application 層・Middleware 層・Library・HAL のインタフェースが `<stdbool.h>` 以外の標準ヘッダを使っていないことを検査する（SPEC-ARCH-003）。
4. コンパイラ警告は `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror` とし、警告を 1 件も残さない。

## 11. パラメータ

| 名前 | 値 | 単位 | 定義場所 |
|---|---|---|---|
| `v_per_hz` | 4.0 | V/Hz | `main.c`（`VfConfig`） |
| `max_voltage_v` | 200.0 | V | 同上 |
| `accel_rate_hz_s` | 50.0 | Hz/s | 同上 |
| `oc_threshold_a` | 15.0 | A | 同上 |
| `oc_trip_count` | 3（`OC_TRIP_COUNT`）。ASP3 を使うファームウェアは 5（1 ms ごと） | 回 | `main.c`（`VfConfig`）。値は `control_vf.h`。ASP3 は `rtos/app/` |
| 制御周期 `SIM_DT_S` | 0.01 | s | `sim_limits.h` |
| 模擬モータ R / L | 20 → 5 / 0.5 | Ω / H | `main.c` |
| ベクトル制御の制御周期 `SIM_VEC_DT_S` | 1e-4（CSV の 1 行に 100 回） | s | `sim_options.h` |
| 電流制御 `current_kp` / `current_ki` | 6.0 / 600 | V/A / V/(A·s) | `main.c`（`VecConfig`） |
| 速度制御 `speed_kp` / `speed_ki` | 0.8 / 5.0 | A/Hz / A/(Hz·s) | 同上 |
| q 軸電流の上限 `iq_max_a` | 10.0 | A | 同上 |
| 電圧の上限（円制限） | 200.0 | V | 同上 |
| 仮想 PMSM R / L / 鎖交磁束 | 0.5 / 0.005 / 0.2 | Ω / H / Wb | `main.c`（`SimVecInverterConfig`） |
| 仮想 PMSM 慣性 / 粘性摩擦 / 極対数 | 0.005 / 0.001 / 2 | kg·m² / N·m·s/rad / — | 同上 |

## 12. 拡張方針

- **ほかのマイコンへの移植**: `layers/04_hardware/` にレジスタの定義、`layers/03_hal/` に `HalInverter` の実装とボードのフォルダを追加する。Application 層・Middleware 層は変更しない。
- **制御方式の追加**: `01_app` に制御方式のファイルを足し、`InverterCore` を持たせる。その方式が書くのは、計測・過電流かどうかの判定・電圧の計算・入出力の呼び出しだけで、状態遷移と保護は書き直さない。複数の制御方式で使う計算は Middleware 層に置く。

## 13. 設計判断の記録

| ID | 判断 | 理由 | 代わりの案 |
|---|---|---|---|
| ADR-1 | HAL は関数ポインタ構造体 ＋ `void *ctx` にする | 実行時に差し替えられ、テストで Fake を注入できる | リンク時に差し替える（弱シンボル）: テストのたびにビルド構成が増える |
| ADR-2 | 過電流判定を状態別処理より先に行う | どの状態でも同じ周期のうちに遮断できる（SPEC-PROT-004） | 状態ごとに判定する: 判定漏れの危険がある |
| ADR-3 | `STOP → RUN` へ遷移した周期にランプも実行する | 運転指令から出力までの遅れを 1 周期減らす | 次の周期から実行する |
| ADR-4 | `float` を使う | FPU を持つ MCU（Cortex-M4F など）で効率よく動く | `double`: Rust 版では仕様に従い `f64` を採用。出力 CSV は一致する |
| ADR-5 | 割り込みとの共有は、`app_state` を変えずに `control_task` で包む | 制御ロジックは PC と実機で同じものを使い続けられる | `app_state` の各関数で排他する: PC でも割り込み禁止の関数が必要になる |
| ADR-6 | 仮想評価ボードは Renode に TIM1・ADC・モータのモデルを足して作る | 実機と同じファイルを動かせ、レジスタの設定やピンの誤りまで見つけられる | QEMU: STM32G4 がなく、QEMU 本体の改造が要る。PC 用にビルドし直す方法: 起動処理と割り込みを確かめられない |
| ADR-7 | ハードウェアの遮断は、外部の検出回路 ＋ TIM1 のブレーキ入力にする | ゲートドライバの異常出力もそのままつなげる。正負どちらの過電流も外部回路で検出できる | マイコン内蔵のコンパレータ: 部品は減るが、1 本で片側の極性しか見られず、短絡電流が流れる全経路を U・V 相だけでは覆えない |
| ADR-8 | ベクトル制御の角度は位置センサ（仮想 PMSM では真の角度）から読み、速度は角度の差分から求める | 制御の確かめを、角度の推定誤差と切り分けられる。HAL を変えずに、あとでセンサレスの推定器を middleware に足せる | センサレス（誘起電圧から推定）: 低速で推定できず、制御の不具合と推定の誤差の区別がつきにくい |
| ADR-9 | ベクトル制御は 100 µs ごとに計算し、CSV は V/f 制御と同じ 10 ms ごとに 1 行出す | 電流制御の帯域（kp ÷ L = 1200 rad/s ≒ 190 Hz）の約 50 倍の頻度で計算しつつ、CSV の行数・時刻の列を V/f 制御と揃える | CSV も 100 µs ごとに出す: 行が 100 倍になり、波形を見るツールと期待値の扱いが変わる |
| ADR-10 | 過電流は 3 周期連続で超えたときだけトリップし、判定器（`OcFilter`）を Middleware 層に置く | 1 周期だけの計測ノイズで FAULT にならない。V/f 制御とベクトル制御の Application 層が同じ判定器を使え、他層に依存しない純粋ロジックとして単体でテストできる。待つのは 2 周期だけで、速い過電流はハードウェアの遮断（ADR-7）が受け持つ | 1 回で遮断する（従来）: ノイズで止まる。計測値の移動平均: 大きな過電流でも遮断が遅れ、NaN を扱いにくい |
| ADR-11 | Application 層は HAL を直接呼ばず、Middleware 層の `inverter_io` を通す。main は Hardware 層を直接使わず、HAL 層の実装を通す | 層がすぐ下の層だけを使うので、HAL の変更の影響が Application 層に及ばない。HAL を呼ぶ場所が 1 つになり、呼び出しの順番（電流 → 角度 → 遮断の記録）を 1 か所のテストで守れる | Application 層から HAL を直接呼ぶ（従来）: 部品は 1 つ減るが、Application 層が 2 つ下の層を知ることになる |
| ADR-12 | 状態遷移・保護・運転指令を、制御方式に共通の本体（`inverter_core`）にまとめる。本体は入出力を呼ばず、電圧の指令とゲートの遮断が要ることを戻り値で伝える | 制御方式ごとに保護を書き直すと、直し漏れで安全機能に差が出る（REQ-VEC-04）。制御方式を増やすときも、計測と電圧の計算だけを書けばよい。入出力を持たないので、HAL を使わずに単体でテストできる | 制御方式ごとに状態遷移を持つ（従来）: `app_state` と `app_vec` に同じ処理が 2 つあった。本体が入出力も呼ぶ: V/f 制御（電圧と周波数）とベクトル制御（三相の電圧）で指令の形が違うので、先に形を揃える必要がある |
