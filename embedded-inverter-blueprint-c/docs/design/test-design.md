# テスト設計書 — embedded-inverter-blueprint-c

| 項目 | 内容 |
|---|---|
| 対象 | `embedded-inverter-blueprint-c`（汎用インバータ模擬ソフトウェア、C11） |
| 版 | 1.0（2026-12-14） |
| 関連文書 | [アーキテクチャ設計書](architecture-design.md)（要求 ID `REQ-xx` の定義元） / [Rust 版テスト設計書](../../../embedded-inverter-blueprint-rs/docs/design/test-design.md) |

---

## 1. 目的

アーキテクチャ設計書で定めた要求（REQ-01〜11）が実装で満たされていることを、自動テストで繰り返し確認できるようにする。
本書では次の 5 点を定める。

- テストのレベルと技法
- テストケース
- 合否の基準
- 実行環境
- 要求との対応（トレーサビリティ）

## 2. テストレベルと範囲

```mermaid
flowchart LR
    subgraph SA["静的検査"]
        F["clang-format<br/>（fmt-check）"]
        C["cppcheck<br/>（lint）"]
        W["コンパイラ警告<br/>-Werror"]
    end
    subgraph AT["アーキテクチャテスト"]
        A1["arch.no_stdlib_in_upper_layers<br/>（ctest）"]
        A2["禁止 include の<br/>コンパイルエラー"]
    end
    subgraph UT["単体テスト（GoogleTest）"]
        U1["test_middleware_vf<br/>14 件"]
        U2["test_app_state<br/>14 件（Fake HAL）"]
    end
    subgraph ST["シミュレーションテスト"]
        S1["sim_inv の CSV<br/>＋ 波形"]
        S2["Rust 版との<br/>CSV 一致"]
    end
    SA --> AT --> UT --> ST
```

| レベル | 対象 | 手段 | 自動化 |
|---|---|---|---|
| 静的検査 | 全ソース | clang-format、cppcheck（`--enable=warning,style,performance,portability`）、`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror` | ✅ `just fmt-check` / `just lint` / ビルド |
| アーキテクチャテスト | 層の依存方向 | include パスの伝播制御（CMake）、ctest による標準ヘッダの検査 | ✅ `just test` |
| 単体テスト | middleware / app | GoogleTest。app は Fake HAL を注入し、driver をリンクしない | ✅ `just test` |
| シミュレーションテスト | 4 層の結合 ＋ 模擬モータ | 標準シナリオの CSV と波形を出し、Rust 版の CSV とバイト単位で比べる | ✅ CI の `rust` ジョブ（`just parity`）、波形は目で確認 |

対象外とするもの:

- HAL の実機ドライバ（未実装）
- 実時間性能（PC 上の模擬のため）

## 3. テスト構成（テストダブル）

app 層のテストでは `sim_motor` の代わりに **Fake HAL** を注入する。
Fake HAL は、HAL の呼び出し回数と最後の引数を記録し、読み出す電流をテストから自由に設定できる。

```mermaid
classDiagram
    direction LR
    class AppStateTest {
        <<GoogleTest fixture>>
        -FakeHal fake_
        -HalInverter hal_
        -VfConfig cfg_
        -AppContext app_
        +SetUp() void
        +Tick(n) void
    }
    class FakeHal {
        <<test double>>
        +float current_a
        +float last_voltage_v
        +float last_freq_hz
        +int pwm_calls
        +int shutdown_calls
    }
    class HalInverter {
        <<interface>>
        +set_pwm_voltage = FakeSetPwm
        +read_current_a = FakeReadCurrent
        +gate_shutdown = FakeGateShutdown
        +ctx = &fake_
    }
    class AppContext {
        <<テスト対象>>
    }
    AppStateTest *-- FakeHal
    AppStateTest *-- HalInverter
    AppStateTest *-- AppContext
    AppContext o-- HalInverter : app_init で注入
    HalInverter ..> FakeHal : ctx 経由で記録
```

```mermaid
sequenceDiagram
    autonumber
    participant GT as GoogleTest
    participant FX as AppStateTest（fixture）
    participant App as app_state（テスト対象）
    participant Fake as FakeHal
    GT->>FX: SetUp()
    FX->>App: app_init(&app_, &hal_, &cfg_)
    GT->>FX: TEST_F 本体
    FX->>Fake: current_a = 20.0（入力の設定）
    FX->>App: Tick(n) → app_tick × n
    App->>Fake: read_current_a / set_pwm_voltage / gate_shutdown
    Fake-->>App: current_a
    FX->>App: app_get_state() など（状態の確認）
    FX->>Fake: pwm_calls / shutdown_calls（呼び出しの確認）
```

共通の前提条件（特に断りがない限り）:

| 項目 | 値 |
|---|---|
| `v_per_hz` / `max_voltage_v` / `accel_rate_hz_s` / `oc_threshold_a` | 4.0 V/Hz / 200 V / 50 Hz/s / 15 A |
| 周期 `kDt` | 0.01 s（1 周期のランプ幅は 0.5 Hz） |
| 浮動小数の比較 | `EXPECT_FLOAT_EQ`（4 ULP 以内） |

## 4. テスト技法

### 4.1 同値分割と境界値（middleware）

| 対象 | 同値クラス | 代表値 / 境界値 | ケース |
|---|---|---|---|
| 過電流判定 `\|I\| > 15` | 負の過電流 / 正常 / 正の過電流 | −15.1、**−15.0**、−14.9、14.9、**15.0**、15.1 | UT-MW-12〜14 |
| 電圧クリップ | 負の周波数 / 比例領域 / 上限超え | −10 Hz → 0 V、25 Hz → 100 V、**50 Hz → 200 V**、80 Hz → 200 V | UT-MW-09〜11 |
| ランプ（加速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 目標 50 Hz（0.5 ずつ）/ 目標 0.3 Hz（0.3 で止まる） | UT-MW-02、03 |
| ランプ（減速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 10 → 9.5 Hz / 0.2 → 0 Hz | UT-MW-05、06 |
| ランプ（保持） | 残差 = 0 | 30 Hz → 30 Hz | UT-MW-07 |

太字はしきい値ちょうどの値。

### 4.2 状態遷移テスト（app）

状態遷移図の遷移（0 スイッチ）と、遷移しないことを確かめるべき組み合わせ（無効遷移）に、それぞれテストケースを割り当てる。

```mermaid
stateDiagram-v2
    [*] --> STOP
    STOP --> STOP : T0 指令なし（UT-APP-02）
    STOP --> RUN : T1 run_cmd（UT-APP-03, 07, 12）
    RUN --> RUN : T2 ランプ・V/f（UT-APP-04, 06, 13）
    RUN --> STOP : T3 0 Hz 到達（UT-APP-06, 07）
    STOP --> FAULT : T4 過電流（UT-APP-10, 11, 12）
    RUN --> FAULT : T5 過電流（UT-APP-08, 09）
    FAULT --> FAULT : T6 出力停止維持（UT-APP-11）
    FAULT --> STOP : T7 reset_fault（UT-APP-12）
```

| 遷移 / 無効遷移 | 内容 | ケース | 結果 |
|---|---|---|---|
| T0〜T7 | 上の図のすべての遷移 | 図中の ID | ✅ すべて網羅 |
| 無効 | FAULT 中の `app_start` | UT-APP-11 | ✅ |
| 無効 | RUN 中の `app_reset_fault` | UT-APP-13 | ✅ |
| 無効 | STOP 中の `app_reset_fault` / `app_stop` | — | ⚠ 個別のケースはない（分岐は UT-APP-13 で網羅済み）。今後追加を検討する |

### 4.3 デシジョンテーブル（`app_tick`）

| 条件 / 動作 | R1 | R2 | R3 | R4 | R5 | R6 | R7 |
|---|---|---|---|---|---|---|---|
| 状態 | STOP/RUN | FAULT | STOP | STOP | RUN | RUN | RUN |
| \|I\| > 15 A | Y | — | N | N | N | N | N |
| `run_cmd` | — | — | N | Y | Y | N | N |
| ランプ後 freq ≤ 0 | — | — | — | N | N | N | Y |
| **→ 遷移** | FAULT | なし | なし | RUN | なし | なし | STOP |
| **→ `gate_shutdown`** | ✔ | | | | | | ✔ |
| **→ `set_pwm_voltage`** | | | | ✔ | ✔ | ✔ | |
| ケース | UT-APP-08〜10 | UT-APP-11 | UT-APP-02 | UT-APP-03 | UT-APP-04 | UT-APP-06（減速中） | UT-APP-06（停止） |

## 5. テストケース

### 5.1 ミドルウェア層 `test_middleware_vf`（14 件）

| ID | テスト名（`VfTest.`） | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| UT-MW-01 | `InitStartsAtZero` | `vf_init` | freq = 0、target = 0 | 01 |
| UT-MW-02 | `RampUpIncreasesByAccelRateTimesDt` | 目標 50 Hz、ランプを 2 回 | 0.5 → 1.0 Hz | 02 |
| UT-MW-03 | `RampUpDoesNotOvershootTarget` | 目標 0.3 Hz、ランプを 1 回 | 0.3 Hz（行き過ぎない） | 02 |
| UT-MW-04 | `RampUpReachesTargetAfterOneSecond` | 目標 50 Hz、ランプを 120 回 | 50 Hz | 02 |
| UT-MW-05 | `RampDownDecreasesByAccelRateTimesDt` | freq を 10 Hz にして目標 0、ランプを 1 回 | 9.5 Hz | 02, 04 |
| UT-MW-06 | `RampDownDoesNotUndershootTarget` | freq を 0.2 Hz にして目標 0、ランプを 1 回 | 0 Hz（下回らない） | 02, 04 |
| UT-MW-07 | `RampHoldsWhenAtTarget` | freq = target = 30 Hz、ランプを 1 回 | 30 Hz | 02 |
| UT-MW-08 | `ResetClearsFrequencyAndTarget` | 運転後に `vf_reset` | freq = target = 0、設定値は保持 | 05, 07 |
| UT-MW-09 | `VoltageIsProportionalToFrequency` | 25 Hz | 100 V | 03 |
| UT-MW-10 | `VoltageIsClippedAtMax` | 50 Hz、80 Hz | どちらも 200 V | 03 |
| UT-MW-11 | `VoltageIsClippedAtZeroForNegativeFrequency` | −10 Hz | 0 V | 03 |
| UT-MW-12 | `OvercurrentPositive` | 15.1 A | true | 05 |
| UT-MW-13 | `OvercurrentNegative` | −15.1 A | true | 05 |
| UT-MW-14 | `NoOvercurrentWithinThreshold` | ±14.9 A、±15.0 A | すべて false | 05 |

### 5.2 アプリ層 `test_app_state`（14 件）

| ID | テスト名 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| UT-APP-01 | `InitialStateIsStop` | `app_init` 直後 | STOP、0 Hz | 01 |
| UT-APP-02 | `StopWithoutCommandDoesNothing` | 指令なしで 5 周期 | STOP、PWM の呼び出し 0 回 | 01 |
| UT-APP-03 | `StartTransitionsToRunAndOutputsVf` | `app_start(50)` の後 1 周期 | RUN、0.5 Hz、PWM（2.0 V, 0.5 Hz） | 01, 03 |
| UT-APP-04 | `RunReachesTargetWithClippedVoltage` | `app_start(50)` の後 120 周期 | RUN、50 Hz、200 V、遮断 0 回 | 02, 03 |
| UT-APP-05 | `CurrentIsSampledEveryTick` | 電流を 3.5 A にして 1 周期 | `app_get_current_a` = 3.5 | 08 |
| UT-APP-06 | `StopCommandDeceleratesThenStopsWithGateShutdown` | 10 Hz に到達 → `app_stop` → 1 周期 → さらに 19 周期 | 1 周期後: RUN・9.5 Hz・遮断 0 回。19 周期後: STOP・0 Hz・0 V・遮断 1 回 | 04 |
| UT-APP-07 | `CanRestartAfterStop` | 運転 → 停止 → 再び `app_start` | STOP の後、もう一度 RUN になる | 01, 04 |
| UT-APP-08 | `OvercurrentTripsImmediatelyWithGateShutdown` | RUN で 10 周期 → 電流 20 A で 1 周期 | FAULT、遮断 1 回、**その周期の PWM 呼び出しは増えない**、0 V、0 Hz | 05 |
| UT-APP-09 | `NegativeOvercurrentAlsoTrips` | RUN 中に −20 A | FAULT、遮断 1 回 | 05 |
| UT-APP-10 | `OvercurrentInStopAlsoTrips` | STOP 中に 16 A | FAULT、遮断 1 回 | 05 |
| UT-APP-11 | `FaultHoldsOutputOffAndIgnoresStart` | FAULT にした後、電流 0 A・`app_start(50)`・10 周期 | FAULT のまま、PWM の呼び出し 0 回、遮断は 1 回のまま（重複しない） | 06 |
| UT-APP-12 | `ResetFaultReturnsToStop` | FAULT → `app_reset_fault` → `app_start(50)` → 1 周期 | STOP の後、RUN・0.5 Hz | 07 |
| UT-APP-13 | `ResetFaultIsIgnoredWhenNotFaulted` | RUN で 10 周期 → `app_reset_fault` | RUN のまま、5.0 Hz（ランプは継続） | 07 |
| UT-APP-14 | `AppStateNameTest.ReturnsReadableNames` | 3 つの状態と範囲外の値（99） | `"STOP"`・`"RUN"`・`"FAULT"`・`"UNKNOWN"` | 09 |

### 5.3 アーキテクチャテスト

| ID | 名前 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| AT-01 | `arch.no_stdlib_in_upper_layers`（ctest） | `01_app`〜`03_hal` の `*.h`・`*.c` から `#include <...>` を抽出する | `<stdbool.h>` 以外が 0 件 | 10 |
| AT-02 | 禁止 include（手動の確認手順） | `app_state.c` に `#include "sim_motor.h"` を追加してビルドする | `No such file or directory` でコンパイルエラーになる | 10 |

### 5.4 シミュレーションテスト（標準シナリオ）

| ID | 確認時刻 | 期待値（CSV） | REQ |
|---|---|---|---|
| ST-01 | 0.00 s | `STOP,0.00,0.00,0.000` | 01 |
| ST-02 | 0.10 s | `RUN,0.50,2.00`（指令を受けた周期のうちに RUN） | 01, 03 |
| ST-03 | 1.09〜1.50 s | `RUN,50.00,200.00`、電流は 10 A に収束 | 02, 03 |
| ST-04 | 1.51 s | 13.000 A（しきい値以下なので RUN のまま） | 05 |
| ST-05 | 1.52 s | `FAULT,0.00,0.00,15.700` | 05 |
| ST-06 | 1.53〜2.50 s | FAULT のまま、電流は 0.9 倍ずつ減衰 | 06 |
| ST-07 | 全 251 行 | Rust 版 `sim_inv` の CSV とバイト単位で一致（`just parity`） | 11 |

## 6. 合格基準

| 項目 | 基準 | 現状 |
|---|---|---|
| テスト結果 | ctest 29 件（単体 28 ＋ アーキテクチャ 1）がすべて成功 | ✅ 29/29 |
| カバレッジ（app ＋ middleware、gcovr） | 行・関数・分岐すべて 100% | ✅ 行 108/108、関数 20/20、分岐 35/35 |
| 静的検査 | clang-format の差分 0、cppcheck の指摘 0、コンパイラ警告 0 | ✅ |
| 要求の網羅 | REQ-01〜11 のそれぞれに 1 件以上のケースがある | ✅（7 章） |

カバレッジ 100% は合格の必要条件にすぎない。分岐の判定順序や、同じ周期で PWM を出さないことは、呼び出し回数を確かめるテスト（UT-APP-08、11）で別に保証している。

## 7. トレーサビリティ（要求 → テスト）

| 要求 | 単体テスト | その他 |
|---|---|---|
| REQ-01 運転開始 | UT-MW-01、UT-APP-01〜03、07 | ST-01、02 |
| REQ-02 加減速 | UT-MW-02〜07、UT-APP-04 | ST-03 |
| REQ-03 V/f・クリップ | UT-MW-09〜11、UT-APP-03、04 | ST-02、03 |
| REQ-04 停止 | UT-MW-05、06、UT-APP-06、07 | — |
| REQ-05 過電流保護 | UT-MW-08、12〜14、UT-APP-08〜10 | ST-04、05 |
| REQ-06 FAULT の維持 | UT-APP-11 | ST-06 |
| REQ-07 異常リセット | UT-MW-08、UT-APP-12、13 | — |
| REQ-08 電流の計測 | UT-APP-05 | — |
| REQ-09 状態名 | UT-APP-14 | ST-01〜07（CSV の state 列） |
| REQ-10 依存ルール | — | AT-01、02、静的検査 |
| REQ-11 CSV 出力 | — | ST-07 |

## 8. 実行環境と手順

| 項目 | 内容 |
|---|---|
| ローカル | WSL2 Ubuntu 24.04（gcc 13、CMake 3.28）または Windows（Ninja） |
| CI | GitHub Actions `ci.yml`（ubuntu-24.04）。`main` への push と PR のたびに実行 |
| テストフレームワーク | GoogleTest v1.15.2（FetchContent で取得） |

```mermaid
flowchart LR
    A["just fmt-check"] --> B["just lint"] --> C["just test<br/>（ctest 29 件）"] --> D["just cov<br/>（gcovr 100%）"] --> E["just wave"] --> F["just docs"]
    C -.->|失敗| X["CI 失敗 → PR をマージ不可"]
    D -.->|未達| X
```

```sh
just all     # fmt-check → lint → test → cov → wave → docs
just test    # 単体テストとアーキテクチャテストだけを実行
just cov     # build-cov/html/index.html にカバレッジレポートを出力
```

### テストコードのコメント

各テストには、本書と同じ項目（ケース ID・目的・要求 / 技法・前提・手順・期待値）を Doxygen コメント（`@test`）で書いている。
`just docs` を実行すると、Doxygen の設計書に「テスト一覧」ページ（`test.html`）ができ、全 28 件のテストが一覧になる。
各テストのページには、そのテストが呼び出す製品コードの関数も表示される（`REFERENCES_RELATION`）。
GoogleTest の `TEST_F` / `TEST` マクロは、Doxyfile の `PREDEFINED` 設定で通常の関数として解釈させている。

## 9. 既知の課題と今後の追加候補

| 内容 | 対応案 |
|---|---|
| STOP 中の `app_reset_fault` / `app_stop` を確かめる個別のケースがない | UT-APP-15、16 として追加する |
| app 層でしきい値ちょうど（15.0 A）の電流を確かめるケースがない（middleware では UT-MW-14 で確認済み） | Rust 版の `current_at_threshold_does_not_trip` に相当するケースを追加する |
| シミュレーションテストの ST-01〜06 は、CSV と波形を目で確認している | 期待値を書いた CSV を用意し、ctest で比較して自動化する |
