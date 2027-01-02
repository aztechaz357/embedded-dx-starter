# テスト設計書 — embedded-inverter-blueprint-rs

| 項目 | 内容 |
|---|---|
| 対象 | `embedded-inverter-blueprint-rs`（汎用インバータ模擬ソフトウェア、Rust 2021） |
| 版 | 1.0（2026-12-14） |
| 関連文書 | [アーキテクチャ設計書](architecture-design.md) / [要求仕様書（USDM）](../../../spec/generated/requirements-spec.md)（要求・仕様 ID の定義元） / [トレーサビリティマトリクス](../../../spec/generated/traceability-matrix.md) / [C 言語版テスト設計書](../../../embedded-inverter-blueprint-c/docs/design/test-design.md) |

---

## 1. 目的

要求仕様書（USDM）で定めた仕様（`SPEC-xx-nnn`）が Rust 版の実装で満たされていることを、自動テストで繰り返し確認できるようにする。
あわせて、C 言語版と振る舞いが同じであることを、出力 CSV の一致で確かめる。

## 2. テストレベルと範囲

テストレベルは、[JSTQB Foundation Level シラバス V4.0](https://jstqb.jp/dl/JSTQB-SyllabusFoundation_VersionV40.J02.pdf) の 2.2.1 節の 5 つに分ける。
レベルは、テストケース ID の接頭辞と置き場所で分かる。どのレベルにも属さない ID や、置き場所と合わない ID は、`spec/tools/trace.py` がエラーにする（CI でも検査する）。

```mermaid
flowchart TB
    SA["静的な検査（テストレベルではない） SA<br/>rustfmt・clippy・クレートの依存・クロスビルド"]
    UT["コンポーネントテスト UT<br/>各クレートの mod tests、tests/component_*.rs"]
    IT["コンポーネント統合テスト IT<br/>tests/integration_*.rs"]
    ST["システムテスト ST・VB<br/>sim_inv 全体、ファームウェア全体（仮想評価ボード）"]
    SIT["システム統合テスト SIT<br/>波形表示ツール ⇔ sim_inv、波形表示ツール ⇔ ファームウェア"]
    AT["受け入れテスト AT<br/>操作者の使い方で、要求が満たされているか"]
    HW["実機でのテスト HW（未実施）"]
    SA --> UT --> IT --> ST --> SIT --> AT --> HW
```

| レベル | テスト対象 | 確かめること（目的） | テストベース | 環境・手段 | 実行 |
|---|---|---|---|---|---|
| コンポーネントテスト | 1 つのコンポーネント（クレート・モジュール） | 1 つの部品が、単独で仕様どおりに動く | 仕様（SPEC）、アーキテクチャ設計書の型と関数 | 標準のテストハーネスと `proptest`。HAL は Fake、実機の HAL の周辺回路は模擬に差し替える | `just test-component` |
| コンポーネント統合テスト | コンポーネントの間のインタフェース | つないだときに、値と呼び出しが正しく伝わる（つなぎ間違い、単位や順番の食い違い） | アーキテクチャ設計書の構造とシーケンス | 標準のテストハーネス。隣り合う部品は本物を使う | `just test-integration` |
| システムテスト | `sim_inv` 全体、評価ボードのファームウェア全体 | 入力から出力まで、仕様どおりに振る舞う（実時間の間隔などの非機能も） | 仕様（SPEC） | ビルドした `sim_inv` を起動し、期待値 CSV・モータの式・C 言語版の CSV と比べる。ファームウェアは Renode の仮想評価ボードで動かす | `just test-system`、`just parity`、`tools/virtual-board` の `just test-rs` |
| システム統合テスト | 別のシステムとの間のインタフェース（標準入出力・CSV ファイル・UART） | 波形表示ツールと、`sim_inv`・ファームウェアがつながる | 指令と CSV の形式（SPEC-SIM-003・007、SPEC-FW-002、SPEC-TOOL-006） | 相手も本物のプログラムを使う | `tools/waveform-viewer` の `pytest`、`tools/virtual-board` の `just test-integration-rs` |
| 受け入れテスト | 利用者から見た装置 | 操作者の要求が満たされ、使える状態にある | 要求（REQ）とその理由 | 操作の手順（`spec/acceptance/`）を `sim_inv` に与え、見える結果だけで判定する | `just test-acceptance` |

### 2.1 件数

<!-- usdm:test-levels:rs:start -->
| テストレベル | ID | 件数 | 内訳 |
|---|---|---|---|
| コンポーネントテスト | `UT-` | 153 | UT-APP 25、UT-AVEC 11、UT-CORE 5、UT-DRV 4、UT-IO 4、UT-LIB 5、UT-MON 3、UT-MW 23、UT-OPT 10、UT-PBT 6、UT-PMSM 8、UT-SCMD 9、UT-SDBG 1、UT-STM 14、UT-TASK 7、UT-VEC 18 |
| コンポーネント統合テスト | `IT-` | 36 | IT-CTRL 5、IT-HSIM 7、IT-SCMD 3、IT-SDBG 6、IT-STM 3、IT-SWCH 5、IT-TUNE 7 |
| システムテスト | `ST-`・`VB-`・`TN-`・`RT-` | 46 | ST 11、ST-RT 9、TN 10、VB 16 |
| システム統合テスト | `SIT-` | 18 | SIT-TOOL 18 |
| 受け入れテスト | `AT-` | 6 | AT 6 |
| 静的な検査（テストレベルではない） | `SA-` | 8 | SA 5、SA-ARCH 3 |

この表はテストコードの ID から `spec/tools/trace.py` が数えている。どのレベルにも属さない ID や、置き場所とレベルが違うテストがあると、生成と CI が失敗する。
<!-- usdm:test-levels:rs:end -->

システム統合テストは波形表示ツール（`tools/waveform-viewer`）にあり、C 言語版と Rust 版の両方につないで実行する。

### 2.2 分類の決め方

- **本物の部品を 2 つ以上つなぎ、そのつなぎ目を確かめるテスト**は、コンポーネント統合テストにする。
- **HAL を Fake に替えた Application 層のテスト**は、コンポーネントテストにする。確かめる対象は Application 層だけで、下の純粋な計算（Middleware 層・library）は製品のものをそのまま使う。
- **仮想評価ボードのテスト（`VB-`）**は、システムテストにする。対象はファームウェア全体で、基板とモータはその外側の環境である。
- **静的な検査（`SA-`）**は、プログラムを動かさないのでテストレベルには入れない。
- 分類を変えても、残ったテストの番号は振り直さない。欠けている番号は、下の表の ID に変わったもの。

| 変更前の ID | 変更後の ID | 理由 |
|---|---|---|
| UT-HSIM-01〜04 | IT-HSIM-01〜04 | HAL の実装と模擬モータのつなぎ目を確かめる |
| UT-STM-12・14・11 | IT-STM-01・02・03 | Application 層と実機の HAL をつなぐ |
| UT-SCMD-04・10 | IT-SCMD-01・02 | 指令を、本物の Application 層と模擬モータに反映する |
| ST-TOOL-01〜03 | SIT-TOOL-01〜03 | 波形表示ツールと `sim_inv` は別のシステムである |
| UT-ARCH-01・02 | SA-ARCH-01・02 | プログラムではなく `Cargo.toml` を調べる静的な検査である |
| AT-01・02a・02b・03・04 | SA-01・02a・02b・03・04 | 静的な検査である。`AT-` は受け入れテストに使う |

### 2.3 自動テストでは確かめられないこと

- **利用者による受け入れ**: `AT-` は、要求を操作者の使い方で繰り返し確かめるもので、利用者の判断の代わりにはならない。
- **実機**: PWM の波形・電流の計測値、制御周期のジッタと計算時間。計測する処理は 5.1.7 節、実時間モードの出力間隔は 5.3.2 節で確かめる。実機でのシステム統合テストと受け入れテストは**未実施**で、C 言語版のテスト設計書 10 章の手順で行う（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)）。

## 3. テスト構成（テストダブル）

`FakeHal` は `inv_app` のテストモジュールの中だけで定義する。`#[cfg(test)]` の内側にあるため、製品のバイナリには含まれない。
トレイト `HalInverter` を実装していない型は `InverterIo<H>` に渡せないので、Fake の作り忘れや引数の型の違いはコンパイル時に見つかる。

```mermaid
classDiagram
    direction LR
    class HalInverter {
        <<trait>>
        +set_pwm_voltage(&mut self, voltage_v: f64)
        +read_current_a(&self) f64
        +gate_shutdown(&mut self)
        +poll_hw_trip(&mut self) bool
    }
    class FakeHal {
        <<test double / #[cfg(test)]>>
        +f64 current_a
        +Option~f64~ last_voltage_v
        +usize pwm_calls
        +usize shutdown_calls
        +bool hw_input
        +bool hw_latched
    }
    class SimInverter {
        <<製品コード>>
    }
    class InverterIo~FakeHal~ {
        <<製品コード>>
        +hal() &FakeHal
        +hal_mut() &mut FakeHal
    }
    class InverterApp {
        <<テスト対象>>
        +io() &InverterIo
        +io_mut() &mut InverterIo
    }
    FakeHal ..|> HalInverter : impl
    SimInverter ..|> HalInverter : impl
    InverterApp *-- InverterIo : 所有
    InverterIo *-- FakeHal : 所有
```

```mermaid
sequenceDiagram
    autonumber
    participant T as #[test] 関数
    participant App as InverterApp<InverterIo<FakeHal>>
    participant Fake as FakeHal
    T->>App: app()（FakeHal::default() を注入して生成）
    T->>App: io_mut().hal_mut().current_a = 20.0（入力の設定）
    T->>App: tick(&mut a, n)（tick を n 回）
    App->>Fake: read_current_a / poll_hw_trip / set_pwm_voltage / gate_shutdown
    Fake-->>App: current_a
    T->>App: state() / freq_hz() など（状態の確認）
    T->>App: io().hal() の pwm_calls / shutdown_calls（呼び出しの確認）
```

共通の前提条件:

| 項目 | 値 |
|---|---|
| `ControlConfig` | `v_per_hz` = 4.0、`max_voltage_v` = 200.0、`accel_rate_hz_s` = 50.0、`oc_threshold_a` = 15.0 |
| 周期 `DT` | 0.01 s（1 周期のランプ幅は 0.5 Hz） |
| 浮動小数の比較 | `assert_close`（\|実測 − 期待\| < 1e-9） |

`ControlVf` のフィールドは非公開である。そのため C 言語版のように構造体へ直接値を書き込まず、公開 API（`set_target` ＋ `ramp_step`）を呼んで前提の状態を作る。

## 4. テスト技法

### 4.1 同値分割と境界値（middleware）

| 対象 | 同値クラス | 代表値 / 境界値 | ケース |
|---|---|---|---|
| 過電流判定 `\|I\| > 15` | 負の過電流 / 正常 / 正の過電流 / 無効（NaN） | −15.1、**−15.0**、−14.9、14.9、**15.0**、15.1、NaN | UT-MW-12〜15、UT-APP-11、UT-APP-20 |
| 過電流の連続の数（`OcFilter`、N = 3） | トリップしない（連続 0〜N − 1）/ トリップ（連続 N 以上）/ 途切れて 0 に戻る | 連続 **2** 回 / **3** 回・4 回（飽和）/ 2 回 → 正常 1 回 → 2 回 | UT-MW-16〜19、UT-APP-08、21、22 |
| 電圧クリップ | 負の周波数 / 比例領域 / 上限超え | −10 Hz → 0 V、25 Hz → 100 V、**50 Hz → 200 V**、80 Hz → 200 V | UT-MW-09〜11 |
| ランプ（加速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 目標 50 Hz（0.5 ずつ）/ 目標 0.3 Hz | UT-MW-03、04 |
| ランプ（減速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 10 → 9.5 Hz / 0.2 → 0 Hz | UT-MW-06、07 |
| ランプ（保持） | 残差 = 0 | 0 Hz → 0 Hz | UT-MW-08 |

太字はしきい値ちょうどの値。Application 層でもしきい値ちょうど（15.0 A）でトリップしないことを確かめている（UT-APP-11。C 言語版は UT-APP-17 で RUN 中に確かめる）。

### 4.2 状態遷移テスト（app）

```mermaid
stateDiagram-v2
    [*] --> Stop
    Stop --> Stop : T0 指令なし・15.0 A ちょうど（UT-APP-02, 11, 16, 17）
    Stop --> Run : T1 run_cmd（UT-APP-03, 07, 13, 16）
    Run --> Run : T2 ランプ・V/f、過電流 1〜2 周期（UT-APP-04, 06, 08, 14, 21）
    Run --> Stop : T3 0 Hz 到達（UT-APP-06, 07）
    Stop --> Fault : T4 過電流 3 周期連続・ハードウェア遮断（UT-APP-10, 12, 13, 18, 19, 20, 22）
    Run --> Fault : T5 過電流 3 周期連続・ハードウェア遮断（UT-APP-08, 09, 18, 20, 21, 22）
    Fault --> Fault : T6 出力停止維持（UT-APP-12）
    Fault --> Stop : T7 reset_fault（UT-APP-13）
```

| 遷移 / 無効遷移 | 内容 | ケース | 結果 |
|---|---|---|---|
| T0〜T7 | 上の図のすべての遷移 | 図中の ID | ✅ すべて網羅 |
| 無効 | Fault 中の `start()` | UT-APP-12 | ✅ |
| 無効 | Run 中の `reset_fault()` | UT-APP-14 | ✅ |
| 無効 | Stop 中の `reset_fault()` | UT-APP-16 | ✅ |
| 無効 | Stop 中の `stop()` | UT-APP-17 | ✅ |
| 無効 | 過電流が 1〜2 周期で途切れたときの Run → Fault | UT-APP-21 | ✅ |
| 無効 | 異常リセット直後、前の連続の数が残っての Stop → Fault | UT-APP-22 | ✅ |
| 範囲外の状態値 | C 言語版の `"UNKNOWN"` に相当 | — | 対象外。`enum` と網羅的な `match` により、範囲外の値は型として存在しない |

### 4.3 デシジョンテーブル（`InverterApp::tick`）

| 条件 / 動作 | R1 | R2 | R3 | R4 | R5 | R6 | R7 | R8 |
|---|---|---|---|---|---|---|---|---|
| 状態 | Stop/Run | Fault | Stop | Stop | Run | Run | Run | Run |
| `is_overcurrent` が 3 周期連続（`OcFilter::update` が true）、またはハードウェアの遮断 | true | — | false | false | false | false | false | false |
| `is_overcurrent` が 1〜2 周期連続 | — | — | false | false | false | false | false | true |
| `run_cmd` | — | — | false | true | true | false | false | true |
| ランプ後 freq ≤ 0 | — | — | — | false | false | false | true | false |
| **→ 遷移** | Fault | なし | なし | Run | なし | なし | Stop | なし |
| **→ `gate_shutdown`** | ✔ | | | | | | ✔ | |
| **→ `set_pwm_voltage`** | | | | ✔ | ✔ | ✔ | | ✔ |
| ケース | UT-APP-08〜10、18、19、21、22 | UT-APP-12 | UT-APP-02、11、16、17 | UT-APP-03、16 | UT-APP-04 | UT-APP-06（減速中） | UT-APP-06（停止） | UT-APP-08、21 |

## 5. テストケース

テストケースの表は、テストコードのコメント（`@test` / `@verifies` など）から `spec/tools/trace.py` で自動生成する。ケースを変更するときはテストコードのコメントを直す。

### 5.1 コンポーネントテスト（UT）

各クレートの `mod tests` と `tests/component_*.rs` に置く。

#### 5.1.1 Library `inv_library::tests`

C 言語版の `test_library_math` と同じケースで、正弦・平方根などを標準ライブラリの倍精度の値と比べる。

<!-- usdm:test-cases:rs:UT-LIB:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-LIB-01 | `abs_keeps_magnitude_and_nan`<br>絶対値は符号だけを外し、NaN は NaN のまま返す | 1. 2.5、−2.5、0、−∞、NaN の絶対値を、単精度と倍精度で求める | ・2.5、2.5、0、∞、NaN | SPEC-VEC-004<br>SPEC-PROT-010 |
| UT-LIB-02 | `wrap_pi_keeps_direction`<br>角度は、同じ向きを表す −π〜π の値に戻る | 1. 各角度を戻し、元の角度と正弦・余弦を比べる | ・絶対値が π 以下で、正弦・余弦が元の角度と一致する（誤差 1e-5 以内） | SPEC-VEC-004 |
| UT-LIB-03 | `sin_matches_reference`<br>正弦は −4π〜4π で誤差 1e-5 以下になる | 1. −4π〜4π の正弦を求め、倍精度の標準関数と比べる | ・誤差 1e-5 以下 | SPEC-VEC-004 |
| UT-LIB-04 | `sin_rejects_out_of_range`<br>正弦は、上限を超える角度と NaN では 0 を返す | 1. ±上限、上限の次の値、∞、NaN の正弦を求める | ・±上限では標準関数と一致する（誤差 2e-4 以内）。ほかは 0 | SPEC-VEC-004 |
| UT-LIB-05 | `sqrt_covers_full_range`<br>平方根は f32 の通常の数の全範囲で正しく、0 以下と NaN では 0 を返す | 1. 2^−126〜2^127 の 1 倍・1.3 倍・1.9 倍の平方根を求める<br>2. 0、負の値、NaN、∞ の平方根を求める | ・手順 1: 相対誤差 1e-6 以下<br>・手順 2: 0、0、0、∞ | SPEC-VEC-004 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-LIB:end -->

#### 5.1.2 Middleware 層 `inv_middleware::tests`

<!-- usdm:test-cases:rs:UT-MW:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-MW-01 | `new_starts_at_zero`<br>生成直後は周波数・目標とも 0 Hz | 前提: `ControlVf::new(cfg())` 直後 | ・`freq_hz()` = 0.0、`target_hz()` = 0.0<br>・`config()` が渡した `cfg()` と等しい | SPEC-CMD-001 |
| UT-MW-02 | `reset_clears_frequency_and_target_but_keeps_config`<br>リセットで周波数・目標が 0 に戻り、パラメータは保持される | 前提: 目標 50 Hz で 1 周期ランプ済み（0.5 Hz）<br>1. `reset()` を呼ぶ | ・`freq_hz()` = 0.0、`target_hz()` = 0.0<br>・`config().v_per_hz` = 4.0（保持） | SPEC-PROT-005 |
| UT-MW-03 | `ramp_up_increases_by_accel_rate_times_dt`<br>加速ランプは 1 周期に accel_rate × dt だけ増える | 前提: 周波数 0 Hz、目標 50 Hz<br>1. `ramp_step(DT)` を 2 回呼ぶ | ・1 回目の戻り値 = 0.5 Hz<br>・2 回目の戻り値 = 1.0 Hz | SPEC-VF-005 |
| UT-MW-04 | `ramp_up_does_not_overshoot_target`<br>加速ランプは目標を行き過ぎない | 前提: 周波数 0 Hz、目標 0.3 Hz<br>1. `ramp_step(DT)` を 1 回呼ぶ | ・戻り値 = 0.3 Hz（0.5 Hz にならない） | SPEC-VF-007 |
| UT-MW-05 | `ramp_up_reaches_target_after_one_second`<br>加速を続けると目標周波数に到達して保持する | 前提: 周波数 0 Hz、目標 50 Hz<br>1. `ramp_step(DT)` を 120 回呼ぶ（到達に必要な 100 回より多い） | ・`freq_hz()` = 50.0 Hz（誤差が蓄積しても目標でクランプされる） | SPEC-VF-005<br>SPEC-VF-007 |
| UT-MW-06 | `ramp_down_decreases_by_accel_rate_times_dt`<br>減速ランプは 1 周期に accel_rate × dt だけ減る | 前提: 目標 10 Hz で 20 周期ランプして 10 Hz（フィールドは非公開のため公開 API で状態を作る）<br>1. 目標を 0 Hz にする<br>2. `ramp_step(DT)` を 1 回呼ぶ | ・戻り値 = 9.5 Hz | SPEC-VF-006 |
| UT-MW-07 | `ramp_down_does_not_undershoot_target`<br>減速ランプは目標を下回らない | 前提: 目標 0.2 Hz で 1 周期ランプして 0.2 Hz<br>1. 目標を 0 Hz にする<br>2. `ramp_step(DT)` を 1 回呼ぶ | ・戻り値 = 0.0 Hz（−0.3 Hz にならない） | SPEC-VF-007 |
| UT-MW-08 | `ramp_holds_when_at_target`<br>目標に到達済みならランプは周波数を変えない | 前提: 周波数 0 Hz、目標 0 Hz<br>1. `ramp_step(DT)` を 1 回呼ぶ | ・戻り値 = 0.0 Hz | SPEC-VF-008 |
| UT-MW-09 | `voltage_is_proportional_to_frequency`<br>比例領域では電圧 = V/f 比 × 周波数 | 1. `calc_voltage(&cfg(), 25.0)` を呼ぶ | ・戻り値 = 100.0 V | SPEC-VF-001 |
| UT-MW-10 | `voltage_is_clipped_at_max`<br>電圧は上限 max_voltage_v でクリップされる | 1. `calc_voltage` を 50 Hz で呼ぶ<br>2. `calc_voltage` を 80 Hz で呼ぶ | ・どちらも 200.0 V（80 Hz でも 320 V にならない） | SPEC-VF-002 |
| UT-MW-11 | `voltage_is_clipped_at_zero_for_negative_frequency`<br>負の周波数では電圧は 0 V にクリップされる | 1. `calc_voltage` を −10 Hz で呼ぶ | ・戻り値 = 0.0 V（−40 V にならない） | SPEC-VF-003 |
| UT-MW-12 | `overcurrent_positive`<br>正方向の過電流を検出する | 1. `is_overcurrent(&cfg(), 15.1)` を呼ぶ | ・`true` | SPEC-PROT-002 |
| UT-MW-13 | `overcurrent_negative`<br>負方向の過電流も検出する | 1. `is_overcurrent(&cfg(), -15.1)` を呼ぶ | ・`true` | SPEC-PROT-002 |
| UT-MW-14 | `no_overcurrent_within_threshold`<br>しきい値以内（しきい値ちょうどを含む）は過電流ではない | 1. `is_overcurrent` を 14.9、−14.9、15.0、−15.0 A で呼ぶ | ・すべて `false` | SPEC-PROT-002 |
| UT-MW-15 | `nan_current_is_overcurrent`<br>電流が NaN のときは過電流と判定する | 1. `is_overcurrent(&cfg(), f64::NAN)` を呼ぶ | ・`true` | SPEC-PROT-010 |
| UT-MW-16 | `oc_filter_does_not_trip_before_n_consecutive`<br>過電流が N − 1 回連続してもトリップしない | 前提: `OcFilter::new()` 直後（連続の数 0）<br>1. `update(true)` を 2 回呼ぶ | ・どちらの戻り値も `false`<br>・`count()` = 2 | SPEC-PROT-011 |
| UT-MW-17 | `oc_filter_trips_on_n_consecutive_and_saturates`<br>過電流が N 回連続したらトリップし、続けて入れてもトリップを保つ | 前提: `OcFilter::new()` 直後（連続の数 0）<br>1. `update(true)` を 3 回呼ぶ<br>2. さらに 1 回呼ぶ | ・手順 1: 3 回目の戻り値 = `true`、`count()` = 3<br>・手順 2: 戻り値 = `true`、`count()` = 3 のまま（飽和） | SPEC-PROT-011 |
| UT-MW-18 | `oc_filter_normal_sample_resets_count`<br>途中で正常値に戻ると連続の数が 0 に戻る | 前提: `OcFilter::new()` 直後（連続の数 0）<br>1. 過電流を 2 回、正常を 1 回入れる<br>2. 過電流を 2 回入れる<br>3. 過電流を 1 回入れる | ・手順 1: 戻り値 = `false`、`count()` = 0<br>・手順 2: 戻り値 = `false`、`count()` = 2（過電流は計 4 回でも、連続していない）<br>・手順 3: 戻り値 = `true` | SPEC-PROT-011<br>SPEC-PROT-012 |
| UT-MW-19 | `oc_filter_reset_clears_count`<br>リセットで連続の数が 0 に戻り、数え直す | 前提: 過電流を 3 回入れてトリップした状態<br>1. `reset()` を呼ぶ<br>2. 過電流を 1 回入れる | ・手順 1: `count()` = 0<br>・手順 2: 戻り値 = `false`、`count()` = 1 | SPEC-PROT-012 |
| UT-MW-21 | `params_accept_range_ends_and_reject_outside`<br>設定値は範囲の端まで変えられ、その外と NaN は断る | 前提: 標準パラメータ（4 V/Hz、200 V、50 Hz/s、15 A、3 回）、`Stop`<br>1. 5 つの設定値それぞれに、範囲の最小と最大を指定する<br>2. 最小より小さい値、最大より大きい値、NaN、無限大を指定する | ・手順 1: すべて受け付け、読み出した値が指定した値と同じ<br>・手順 2: すべて `OutOfRange` で、値は手順 1 の最後（最大）のまま | SPEC-PARAM-001<br>SPEC-PARAM-002 |
| UT-MW-22 | `protection_values_need_stop`<br>保護と上限の値は `Stop` のときだけ変えられる | 1. `Stop` でないとして、電圧上限 100 V・しきい値 10 A・判定回数 2 回を指定する<br>2. `Stop` でないとして、V/f 比 5 と加減速 100 Hz/s を指定する | ・手順 1: すべて `NotStopped` で、値は変わらない<br>・手順 2: どちらも受け付ける | SPEC-PARAM-003 |
| UT-MW-23 | `protection_never_exceeds_initial_value`<br>保護の値は、下げた後でも起動したときの値までしか戻せない | 1. しきい値を 5 A に下げ、15 A に戻し、15.5 A を指定する | ・15.5 A だけ `OutOfRange` で、15 A のまま。範囲の最大は、いつも 15 A | SPEC-PARAM-003 |
| UT-MW-24 | `trip_count_must_be_integer`<br>整数でない判定回数は断る | 1. 判定回数に 2.5 と 2 を指定し、過電流を 2 回入れる | ・2.5 は `NotInteger`、2 は受け付ける。2 回目でトリップする | SPEC-PARAM-002 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-MW:end -->

#### 5.1.3 Middleware 層 ベクトル制御 `inv_middleware::vector::tests`

C 言語版の `test_middleware_vec` と同じケースである。期待値は `std` の倍精度の関数で計算して比べる。

<!-- usdm:test-cases:rs:UT-VEC:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-VEC-01 | `sin_cos_are_accurate_within_four_pi`<br>正弦・余弦の誤差は −4π〜4π で 1e-5 以下 | 1. −4π〜4π を 0.001 rad 刻みで `SinCos::new` を呼ぶ | ・`f64::sin`・`f64::cos` との差がすべて 1e-5 以下 | SPEC-VEC-004 |
| UT-VEC-02 | `out_of_range_angle_returns_zero`<br>範囲外の角度と NaN では 0 を返し、上限ちょうどは計算する | 1. `SinCos::new` を ±1024、±1025、NaN、±∞ で呼ぶ | ・±1024 rad: `f64::sin`・`f64::cos` との差が 1e-3 以下（大きな角度は f32 の丸めで精度が落ちる）<br>・±1025 rad・NaN・±∞: 正弦・余弦とも 0 | SPEC-VEC-004 |
| UT-VEC-03 | `magnitude_is_accurate`<br>ベクトルの大きさを相対誤差 1e-6 以下で求め、NaN では 0、範囲を超えると無限大を返す | 1. `magnitude` を (3, 4)、(0, 200)、(0.4472, 0)、(1e-3, 0)、(1.1e-19, 0)、(1.8e19, 0)、(1.2e19, 1.2e19) で呼ぶ<br>2. `magnitude` を (0, 0)、(NaN, 1)、(1e20, 0) で呼ぶ | ・手順 1: `f64::hypot` との相対誤差が 1e-6 以下（(3, 4) → 5、(0, 200) → 200 はちょうど）<br>・手順 2: 0、0、無限大 | SPEC-VEC-004 |
| UT-VEC-04 | `clarke_keeps_amplitude`<br>Clarke 変換は三相平衡の量を振幅を保って αβ 軸に移す | 1. 位相 0°（u = 1、v = w = −0.5）を `clarke` で変換する<br>2. 振幅 10・位相 90° の三相平衡の量を `clarke` で変換する | ・0°: α = 1、β = 0<br>・90°: α = 0、β = 10（振幅を保つ） | SPEC-VEC-001 |
| UT-VEC-05 | `inverse_clarke_restores_phases`<br>Clarke 変換の逆は αβ 軸の量を三相に戻す | 1. (α, β) = (1, 0) と (0, 1) を `inv_clarke` で変換する | ・(1, 0): u = 1、v = w = −0.5<br>・(0, 1): u = 0、v = √3/2、w = −√3/2 | SPEC-VEC-003 |
| UT-VEC-06 | `park_makes_synchronous_vector_dc`<br>回転子と同じ向きのベクトルは、どの角度でも d 軸だけの量になる | 1. 振幅 5・位相 θ の三相平衡の量を Clarke 変換し、角度 θ で `park` に渡す<br>2. 同じ量を角度 θ − π/2 で `park` に渡す（回転子が 90° 遅れている） | ・角度 θ: d = 5、q = 0<br>・角度 θ − π/2: d = 0、q = 5（電流が回転子より 90° 進むと q 軸になる） | SPEC-VEC-002 |
| UT-VEC-07 | `inverse_park_rotates_back`<br>Park 変換の逆は dq 軸の量を αβ 軸に戻す | 1. (d, q) = (0, 2) を角度 0 と π/2 で `inv_park` に渡す | ・角度 0: α = 0、β = 2<br>・角度 π/2: α = −2、β = 0 | SPEC-VEC-003 |
| UT-VEC-08 | `round_trip_restores_original`<br>三相 → αβ → dq → αβ → 三相 の往復変換で元の値に戻る | 1. `clarke` → `park` → `inv_park` → `inv_clarke` の順に変換する | ・各相の値が元の値と 1e-5 × 値の大きさ 以内で一致する | SPEC-VEC-001<br>SPEC-VEC-002<br>SPEC-VEC-003 |
| UT-VEC-09 | `init_and_reset_clear_state`<br>初期化とリセットで積分項・速度・前の角度が消え、パラメータは残る | 前提: `VectorController::new(vec_cfg())` 直後<br>1. 初期状態を確かめる<br>2. 電流制御（電圧を制限する大きさ）・速度の算出・速度制御を呼んでから、`reset()` を呼ぶ | ・手順 1・2: 積分項 = 0、速度 = 0、前の角度なし、電圧の制限の記録なし<br>・手順 2: パラメータ（`current_kp` = 6.0）は残る | SPEC-VEC-005 |
| UT-VEC-10 | `current_pi_adds_proportional_and_integral`<br>電流制御は 比例 ＋ 積分 で電圧を出し、出した後に積分項を足す | 1. 目標 (0, 2) A、計測 (1, 0) A で `current_pi` を 2 回呼ぶ | ・1 回目: vd = 6.0 × (−1) = −6.0 V、vq = 6.0 × 2 = 12.0 V<br>・積分項は 1 回ごとに d 軸 −0.06 V、q 軸 0.12 V（= 600 × 誤差 × 100 µs）ずつ増える<br>・2 回目: vd = −6.06 V、vq = 12.12 V | SPEC-VEC-005 |
| UT-VEC-11 | `decoupling_cancels_cross_terms`<br>非干渉化で、回転による d 軸・q 軸の電圧の干渉と誘起電圧を打ち消す | 1. 目標 = 計測 = (1, 2) A、ω = 100π で `current_pi` を呼ぶ | ・vd = −ω × L × iq = −π V<br>・vq = ω × (L × id ＋ 鎖交磁束) = 100π × 0.205 ≒ 64.40 V<br>・誤差が 0 なので、積分項は 0 のまま | SPEC-VEC-006 |
| UT-VEC-12 | `current_step_response_converges`<br>電流のステップ応答は、行き過ぎずに目標に収束する | 1. 目標 (0, 5) A で 200 周期（20 ms）動かす | ・q 軸電流は 5 ms で 5 A の 99% 以上に達し、5.05 A を超えない<br>・20 ms で q 軸電流と 5 A の差は 0.001 A 以下、d 軸電流は 0.001 A 以下 | SPEC-VEC-005 |
| UT-VEC-13 | `voltage_stays_inside_circle`<br>電圧ベクトルの大きさは上限の円に収まり、向きは変わらない | 1. 誤差の大きさ 10・33.3・33.4・100 A、向き 0〜350° で、それぞれ新しい制御器の `current_pi` を呼ぶ（ω = 0） | ・電圧の大きさは 200 V × (1 ＋ 1e-6) 以下<br>・比例だけの電圧（6.0 × 誤差）が 200 V を超える組（33.4・100 A）は、大きさがちょうど 200 V（誤差 1e-3 V 以内）で、向きが比例だけの電圧と同じ（外積が大きさの 1e-5 倍以内）。`voltage_limited` = true<br>・超えない組（10・33.3 A）は制限しない（`voltage_limited` = false） | SPEC-VEC-007 |
| UT-VEC-14 | `integral_holds_while_limited`<br>電圧を制限している間は積分項を増やさず、制限が外れると積分を再開する | 1. 目標 (0, 2) A で 1 回呼び、積分項を作る<br>2. 目標 (0, 100) A で 1000 回呼ぶ（比例だけで 600 V。ずっと制限される）<br>3. 目標 (0, 2) A に戻して 1 回呼ぶ | ・手順 2: 積分項は手順 1 の値（q 軸 0.12 V）のまま。`voltage_limited` = true<br>・手順 3: 電圧は手順 1 と同じ 12.0 ＋ 0.12 V で、積分項が再び増える。`voltage_limited` = false | SPEC-VEC-008 |
| UT-VEC-15 | `speed_from_angle_handles_wrap`<br>回転子の角度の変化から速度を求め、2π をまたいでも正しい | 1. 機械角 6.265 rad で呼ぶ（最初の呼び出し）<br>2. 機械角を 0.01 rad ずつ増やして 2 回呼ぶ（2 回目は 2π をまたいで 0.0018 rad 付近）<br>3. 機械角を 0.005 rad 減らして呼ぶ（逆転）<br>4. 機械角 NaN で呼び、続けて 0.003 rad で呼ぶ | ・手順 1: 0 Hz（前の角度がない）<br>・手順 2: どちらも 極対数 2 × 0.01 rad ÷ (2π × 100 µs) ≒ 31.83 Hz（誤差 0.05 Hz 以内）<br>・手順 3: ≒ −15.92 Hz（誤差 0.05 Hz 以内）。`speed_hz()` にも記録される<br>・手順 4: どちらも 0 Hz（前の角度が NaN） | SPEC-VEC-011 |
| UT-VEC-16 | `speed_pi_limits_current`<br>速度制御は q 軸電流の目標を上限で制限し、制限中は積分しない | 1. 目標 15 Hz・計測 10 Hz（誤差 5 Hz）で 1 回呼ぶ<br>2. 誤差 +100 Hz で呼ぶ<br>3. 誤差 −100 Hz で呼ぶ | ・手順 1: 0.8 × 5 = 4 A、積分項 = 5 × 5 × 100 µs = 0.0025 A<br>・手順 2: 10 A、手順 3: −10 A。どちらも積分項は 0.0025 A のまま | SPEC-VEC-013 |
| UT-VEC-17 | `param_range_and_condition`<br>ゲインはいつでも、上限の値は `Stop` のときだけ、始めの値より小さい側にだけ変えられる | 1. 6 つの設定値ごとに、`Stop` で、最小・最大・最小のすぐ下・最大のすぐ上・NaN を指定する<br>2. `Stop` でないときに、範囲の中の値を指定する<br>3. 上限の値を下げてから `reset` を呼び、範囲を読む | ・手順 1: 端の値は受け付け、読み出すと同じ値になる。外の値と NaN は断り、前の値のまま<br>・手順 2: 4 つのゲインは受け付け、q 軸電流の上限と電圧の上限は断る<br>・手順 3: 範囲の最大は、起動したときの値のまま | SPEC-PARAM-008 |
| UT-VEC-18 | `changing_integral_gain_does_not_jump`<br>積分ゲインを変えた瞬間に、出力が飛ばない | 1. 電流の誤差 1 A で 100 周期進め、積分項をためる<br>2. 誤差 0 A で計算し、`current_ki` を 600 から 3000 に変えて、もう一度計算する | ・2 つの q 軸の電圧は同じ（どちらも、たまった積分項だけ） | SPEC-PARAM-008 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-VEC:end -->

#### 5.1.4 Middleware 層 インバータの入出力 `inv_middleware::inverter_io::tests`

HAL に、呼ばれた順番と引数を記録する Fake を注入し、HAL の呼び出しの順番と引数を確かめる。

<!-- usdm:test-cases:rs:UT-IO:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-IO-01 | `measure_reads_current_then_trip`<br>V/f 制御の計測は、電流・ハードウェア遮断の順に 1 回ずつ読む | 1. 遮断なしで計測し、続けて遮断ありで計測する | ・電流 −3.5 A（符号付き）、遮断 = false → true、呼び出しは current → poll を 2 回 | SPEC-ARCH-001<br>SPEC-PROT-009 |
| UT-IO-02 | `output_and_shutdown_reach_hal`<br>V/f 制御の電圧指令と遮断を、そのまま HAL に伝える | 1. 120 V を指令し、続けて遮断する | ・引数 = 120、呼び出し = pwm → shutdown | SPEC-ARCH-001<br>SPEC-VF-004<br>SPEC-PROT-003 |
| UT-IO-03 | `vector_measure_reads_currents_angle_trip`<br>ベクトル制御の計測は、三相の電流・機械角・ハードウェア遮断の順に 1 回ずつ読む | 1. 遮断ありで計測する | ・電流 (1, 2, −3) A、機械角 0.5 rad、遮断 = true、呼び出し = currents → angle → poll | SPEC-ARCH-001<br>SPEC-VEC-010<br>SPEC-PROT-009 |
| UT-IO-04 | `vector_output_and_shutdown_reach_hal`<br>ベクトル制御の電圧指令と遮断を、そのまま HAL に伝える | 1. U・V・W = 10・20・−30 V を指令し、続けて遮断する | ・引数 = (10, 20, −30)、呼び出し = pwm → shutdown | SPEC-ARCH-001<br>SPEC-VEC-010<br>SPEC-PROT-003 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-IO:end -->

#### 5.1.5 Application 層 `inv_app::tests`

<!-- usdm:test-cases:rs:UT-APP:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-APP-01 | `initial_state_is_stop`<br>生成直後は Stop・0 Hz | 前提: `app()` 直後 | ・`state()` = `Stop`<br>・`freq_hz()` = 0.0 Hz | SPEC-CMD-001 |
| UT-APP-02 | `stop_without_command_does_nothing`<br>運転指令がなければ Stop のまま PWM を出さない | 前提: Stop、電流 0 A、運転指令なし<br>1. 5 周期進める | ・`state()` = `Stop`<br>・`pwm_calls` = 0 | SPEC-CMD-004 |
| UT-APP-03 | `start_transitions_to_run_and_outputs_vf`<br>運転指令を受けた周期のうちに Run になり V/f 出力を始める | 前提: Stop<br>1. `start(50.0)`<br>2. 1 周期進める | ・`state()` = `Run`、`freq_hz()` = 0.5 Hz<br>・`last_voltage_v` = 2.0 V（0.5 Hz × 4 V/Hz）<br>・`voltage_v()` = 2.0 V | SPEC-CMD-002<br>SPEC-CMD-003<br>SPEC-CMD-007<br>SPEC-VF-004 |
| UT-APP-04 | `run_reaches_target_with_clipped_voltage`<br>目標周波数に到達し、電圧は上限でクリップされる | 前提: Stop、`start(50.0)`<br>1. 120 周期進める（到達に必要な 100 周期より多い） | ・`state()` = `Run`、`freq_hz()` = 50.0 Hz<br>・`last_voltage_v` = 200.0 V<br>・`shutdown_calls` = 0 | SPEC-VF-002<br>SPEC-VF-004<br>SPEC-VF-005 |
| UT-APP-05 | `current_is_sampled_every_tick`<br>電流は毎周期 HAL から読み出される | 前提: Stop、Fake の電流 = 3.5 A<br>1. 1 周期進める | ・`current_a()` = 3.5 A | SPEC-PROT-001<br>SPEC-CMD-007 |
| UT-APP-06 | `stop_command_decelerates_then_stops_with_gate_shutdown`<br>停止指令で減速し、0 Hz 到達で Stop になってゲートを遮断する | 前提: `start(10.0)` で 20 周期運転し、10 Hz に到達済み<br>1. `stop()`<br>2. 1 周期進める（減速中の確認）<br>3. さらに 19 周期進める（10 Hz ÷ 0.5 Hz = 20 周期で 0 Hz） | ・手順 2 の後: `Run`、9.5 Hz、`shutdown_calls` = 0<br>・手順 3 の後: `Stop`、0.0 Hz、`voltage_v()` = 0.0 V、`shutdown_calls` = 1 | SPEC-CMD-005<br>SPEC-CMD-006 |
| UT-APP-07 | `can_restart_after_stop`<br>停止後に再び運転を開始できる | 前提: `start(1.0)` で 2 周期（1.0 Hz）<br>1. `stop()` して 2 周期（0 Hz に到達し Stop）<br>2. `start(1.0)` して 1 周期 | ・手順 1 の後: `Stop`<br>・手順 2 の後: `Run` | SPEC-CMD-002<br>SPEC-CMD-006 |
| UT-APP-08 | `overcurrent_trips_after_n_consecutive_ticks`<br>運転中の過電流が N 周期続くと Fault になり、その周期に PWM を出さない | 前提: `start(50.0)` で 10 周期運転（5 Hz）<br>1. Fake の電流を 20 A にして N − 1 = 2 周期進める。この時点の `pwm_calls` を記録<br>2. 1 周期進める（連続 N 周期目） | ・手順 1 の後: `Run` のまま、`shutdown_calls` = 0、`pwm_calls` は毎周期増える（計 12 回）<br>・手順 2 の後: `state()` = `Fault`<br>・`shutdown_calls` = 1<br>・`pwm_calls` が増えていない<br>・`voltage_v()` = 0.0 V、`freq_hz()` = 0.0 Hz（ランプはリセット） | SPEC-PROT-003<br>SPEC-PROT-004<br>SPEC-PROT-005<br>SPEC-PROT-011 |
| UT-APP-09 | `negative_overcurrent_also_trips`<br>負方向の過電流でもトリップする | 前提: `start(50.0)` で 5 周期運転<br>1. Fake の電流を −20 A にする<br>2. N = 3 周期進める | ・`state()` = `Fault`<br>・`shutdown_calls` = 1 | SPEC-PROT-002<br>SPEC-PROT-003 |
| UT-APP-10 | `overcurrent_in_stop_also_trips`<br>停止中の過電流でもトリップする | 前提: Stop、運転指令なし<br>1. Fake の電流を 16 A にする<br>2. N = 3 周期進める | ・`state()` = `Fault`<br>・`shutdown_calls` = 1 | SPEC-PROT-003 |
| UT-APP-11 | `current_at_threshold_does_not_trip`<br>しきい値ちょうど（15.0 A）ではトリップしない | 前提: Stop、運転指令なし<br>1. Fake の電流を 15.0 A にする<br>2. 1 周期進める | ・`state()` = `Stop` のまま | SPEC-PROT-002 |
| UT-APP-12 | `fault_holds_output_off_and_ignores_start`<br>Fault 中は運転指令を無視し、出力停止を維持する | 前提: 電流 20 A で N = 3 周期進めて Fault（`shutdown_calls` = 1）<br>1. Fake の電流を 0 A に戻す<br>2. `start(50.0)`<br>3. 10 周期進める | ・`state()` = `Fault` のまま<br>・`pwm_calls` = 0<br>・`shutdown_calls` = 1 のまま（重複して呼ばない） | SPEC-PROT-006<br>SPEC-PROT-007 |
| UT-APP-13 | `reset_fault_returns_to_stop`<br>異常リセットで Stop に戻り、再び運転できる | 前提: 電流 20 A で N = 3 周期進めて Fault、その後電流を 0 A に戻す<br>1. `reset_fault()`<br>2. `start(50.0)` して 1 周期 | ・手順 1 の後: `Stop`<br>・手順 2 の後: `Run`、0.5 Hz（0 Hz から再加速） | SPEC-PROT-008 |
| UT-APP-14 | `reset_fault_is_ignored_when_not_faulted`<br>Fault 以外での異常リセットは何もしない | 前提: `start(50.0)` で 10 周期運転（5 Hz）<br>1. `reset_fault()` | ・`state()` = `Run` のまま<br>・`freq_hz()` = 5.0 Hz のまま（ランプがリセットされない） | SPEC-PROT-008 |
| UT-APP-15 | `state_names_match_c_version`<br>状態名は C 言語版と同じ表記 | 1. `as_str()` を `Stop`、`Run`、`Fault` で呼ぶ | ・`"STOP"`、`"RUN"`、`"FAULT"` | SPEC-CMD-008 |
| UT-APP-16 | `reset_fault_is_ignored_in_stop`<br>Stop 中の異常リセットは何もしない | 前提: Stop、電流 0 A、運転指令なし<br>1. `reset_fault()` して 5 周期進める<br>2. `start(50.0)` の直後（まだ Stop）に `reset_fault()` して 1 周期進める | ・手順 1 の後: `Stop` のまま、`freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V、`pwm_calls` = 0、`shutdown_calls` = 0<br>・手順 2 の後: `Run`、0.5 Hz（運転指令が残っている） | SPEC-PROT-008 |
| UT-APP-17 | `stop_is_ignored_in_stop`<br>Stop 中の停止指令は何もしない | 前提: Stop、電流 0 A、運転指令なし<br>1. `stop()`<br>2. 5 周期進める | ・`state()` = `Stop` のまま<br>・`freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V<br>・`pwm_calls` = 0、`shutdown_calls` = 0 | SPEC-CMD-004 |
| UT-APP-18 | `hardware_trip_causes_fault`<br>ハードウェアが遮断したら、電流によらず Fault になる | 前提: 電流 0 A。遮断信号はすぐに戻り、記録だけが残っている<br>1. Stop で遮断を記録し、1 周期進める<br>2. 別のインスタンスを `start(50.0)` で 10 周期運転してから遮断を記録し、1 周期進める | ・どちらも `Fault`、`shutdown_calls` = 1、`freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V<br>・手順 2 の最後の周期に PWM を出さない | SPEC-PROT-009 |
| UT-APP-19 | `hardware_trip_persists_until_cause_is_removed`<br>原因が続いている間は、異常リセットをしても Fault に戻る | 前提: 遮断信号が続いていて Fault<br>1. `reset_fault()`、`start(50.0)` の後、1 周期進める<br>2. 遮断信号を戻して 1 周期進めてから、`reset_fault()`、`start(50.0)`、1 周期進める | ・手順 1: `Fault`、`pwm_calls` = 0<br>・手順 2: `Run`（Fault 中に記録が消えている） | SPEC-PROT-009 |
| UT-APP-20 | `nan_current_causes_fault_and_can_recover`<br>電流が NaN の状態が N 周期続いたら Fault になり、測れるようになれば復帰できる | 前提: `start(50.0)` で 10 周期運転、電流 0 A<br>1. Fake の電流を NaN にして N = 3 周期進める<br>2. 異常リセットだけを出して N = 3 周期進める<br>3. 電流を 0 A に戻し、異常リセットと運転指令を出して 1 周期進める | ・手順 1: `Fault`、0 Hz・0 V、`gate_shutdown` の呼び出し 1 回、`set_pwm_voltage` は N − 1 = 2 周期分だけ増える（12 回）<br>・手順 2: `Fault`（Stop でも検出する）<br>・手順 3: `Run`、周波数 = 0.5 Hz | SPEC-PROT-010<br>SPEC-PROT-008 |
| UT-APP-21 | `intermittent_overcurrent_does_not_trip`<br>途切れ途切れの過電流ではトリップしない | 前提: `start(50.0)` で 10 周期運転（5 Hz）<br>1. 20 A で N − 1 = 2 周期、0 A で 1 周期、20 A で N − 1 = 2 周期進める<br>2. 20 A のまま 1 周期進める | ・手順 1 の後: `Run` のまま、`shutdown_calls` = 0、`pwm_calls` は毎周期増える（計 15 回）<br>・手順 2 の後: `Fault`、`shutdown_calls` = 1 | SPEC-PROT-011<br>SPEC-PROT-012 |
| UT-APP-22 | `fault_transition_clears_overcurrent_count`<br>Fault への遷移で連続の数を 0 に戻し、リセット後は数え直す | 前提: `start(50.0)` で 10 周期運転（5 Hz）<br>1. 20 A で N − 1 = 2 周期進め、遮断の記録を付けて 1 周期進める<br>2. 異常リセットし、20 A のまま N − 1 = 2 周期進める<br>3. 1 周期進める | ・手順 1 の後: `Fault`（ハードウェアの遮断は連続を待たない）、`shutdown_calls` = 1<br>・手順 2 の後: `Stop` のまま（連続の数は 0 から数え直している）<br>・手順 3 の後: `Fault`、`shutdown_calls` = 2 | SPEC-PROT-012<br>SPEC-PROT-009 |
| UT-APP-25 | `trips_with_tightened_protection`<br>下げた過電流しきい値と判定回数で Fault になる | 前提: `Stop`、電流 0 A<br>1. `Stop` のまま、しきい値を 10 A、判定回数を 2 回にする<br>2. 50 Hz で運転し、10 A を 5 周期流す<br>3. 11 A を 1 周期流し、もう 1 周期流す | ・手順 1: どちらも受け付け、読み出した値も同じ<br>・手順 2: `Run` のまま。目標は 50 Hz、運転指令あり<br>・手順 3: 1 周期目は `Run`、2 周期目で `Fault` になりゲートを遮断する | SPEC-PARAM-001<br>SPEC-PARAM-003<br>SPEC-PARAM-006 |
| UT-APP-26 | `protection_is_locked_while_running_and_faulted`<br>Run と Fault の間は保護の値を変えられず、状態も変わらない | 前提: 50 Hz で運転中<br>1. しきい値 10 A と判定回数 2 回を指定する<br>2. 20 A を N = 3 周期流して `Fault` にし、しきい値 10 A と、加減速 100 Hz/s を指定する | ・手順 1: `NotStopped`。範囲には「`Stop` のときだけ」の印が付いている<br>・手順 2: しきい値は `NotStopped`、加減速は受け付ける。状態は `Fault` のまま、PWM は出ない | SPEC-PARAM-003 |
| UT-APP-27 | `changing_parameters_does_not_delay_trip`<br>設定値を変え続けても、過電流のトリップは遅れない | 前提: `Stop`（`Stop` でも過電流の判定は行う）<br>1. 20 A を 2 周期流す間、周期ごとにしきい値 15 A と判定回数 3 回を指定し直す<br>2. 判定回数を 1 回に下げ、もう 1 周期流す | ・手順 1: `Stop` のまま、判定が続いた回数は 2<br>・手順 2: `Fault` | SPEC-PARAM-003<br>SPEC-PROT-011 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-APP:end -->

#### 5.1.6 Application 層 ベクトル制御 `inv_app::vector::tests`

C 言語版の `test_app_vec` と同じケースで、`FakeVecHal` を注入した `VectorApp` を確かめる（C 言語版の 5.1.6 節を参照）。

<!-- usdm:test-cases:rs:UT-AVEC:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-AVEC-01 | `init_starts_stopped`<br>初期化すると STOP で、運転指令がなければ電圧を出さない | 1. `VectorApp::new` の直後の状態を見る<br>2. 指令なしで 10 周期進める | ・`Stop`、速度の目標 0 Hz、速度 0 Hz、電圧 0 V、電流 0 A<br>・`set_phase_voltages`・`gate_shutdown` は呼ばれない | SPEC-CMD-001 |
| UT-AVEC-02 | `run_outputs_q_axis_voltage`<br>運転指令で RUN になり、q 軸に電圧を出す（d 軸電流の目標は 0 A） | 1. 運転指令 10 Hz を与え、1 周期進める | ・`Run`、速度の目標 = 50 Hz/s × 100 µs = 0.005 Hz<br>・q 軸電流の目標 = 0.8 × 0.005 = 0.004 A、電圧 = 6.0 × 0.004 = 0.024 V（q 軸だけ）<br>・三相の電圧: U 相 0 V、V 相 = √3/2 × 0.024 V、W 相 = −√3/2 × 0.024 V（誤差 1e-7 V 以内）<br>・`set_phase_voltages` の呼び出し 1 回 | SPEC-CMD-002<br>SPEC-VEC-009<br>SPEC-VEC-010<br>SPEC-VEC-012 |
| UT-AVEC-03 | `measures_dq_current_and_speed_while_stopped`<br>三相の電流と機械角から、dq 軸の電流と速度を毎周期求める（STOP 中も） | 前提: `Stop`（運転指令なし）<br>1. 機械角 0.3 rad で 1 周期進める<br>2. 三相の電流を d 軸 1 A・q 軸 2 A に当たる値にし、機械角を 0.301 rad にして 1 周期進める | ・手順 2: dq 軸の電流 = (1, 2) A、電流の大きさ = √5 A（誤差 1e-5 A 以内）<br>・手順 2: 速度 = 2 × 0.001 rad ÷ (2π × 100 µs) ≒ 3.183 Hz（誤差 0.01 Hz 以内）<br>・`Stop` のまま、`set_phase_voltages` は呼ばれない | SPEC-VEC-010<br>SPEC-VEC-011<br>SPEC-VEC-017 |
| UT-AVEC-04 | `overcurrent_on_any_phase_trips`<br>三相のどれか 1 つでも過電流の周期が N 回続いたら FAULT にしてゲートを遮断する | 前提: 運転指令 10 Hz で 10 周期運転（`Run`）<br>1. W 相だけ −15 A（ちょうど）、ほかは 7.5 A にして 1 周期進める<br>2. W 相を −15.01 A にして N − 1 = 2 周期進める<br>3. さらに 1 周期進める<br>4. リセットし、V 相だけ NaN にして N = 3 周期進める（STOP 中）<br>5. リセットし、U 相だけ 16 A にして N = 3 周期進める（STOP 中） | ・手順 1: `Run` のまま<br>・手順 2: `Run` のまま、毎周期電圧を出す<br>・手順 3: `Fault`、速度の目標 0 Hz、電圧 0 V、`gate_shutdown` の呼び出し 1 回、この周期は電圧を出さない<br>・手順 4: `Fault`、`gate_shutdown` の呼び出し 2 回<br>・手順 5: `Fault`、`gate_shutdown` の呼び出し 3 回 | SPEC-VEC-016<br>SPEC-PROT-001<br>SPEC-PROT-003<br>SPEC-PROT-010<br>SPEC-PROT-011 |
| UT-AVEC-05 | `hw_trip_causes_fault`<br>ハードウェア遮断の記録で FAULT にする | 前提: 運転指令 10 Hz で 10 周期運転（`Run`）<br>1. `poll_hw_trip` が `true` を返すようにして 1 周期進める | ・`Fault`、`gate_shutdown` の呼び出し 1 回 | SPEC-PROT-009 |
| UT-AVEC-06 | `stop_ramps_down_then_gate_off`<br>停止指令で速度の目標を下げ、0 Hz に達したら STOP にしてゲートを遮断する | 前提: 運転指令 1 Hz で 300 周期運転（速度の目標が 1 Hz に達する）<br>1. 停止指令を与え、STOP になるまで 1 周期ずつ進める | ・200 周期（= 1 Hz ÷ 0.005 Hz）か、単精度の丸めで 1 周期遅れて 201 周期で STOP になる。それまでは RUN で、`gate_shutdown` は呼ばれない<br>・STOP になった周期: 速度の目標 0 Hz、電圧 0 V、`gate_shutdown` の呼び出し 1 回、この周期は電圧を出さない | SPEC-CMD-005<br>SPEC-CMD-006<br>SPEC-VEC-014 |
| UT-AVEC-07 | `fault_ignores_start_and_restart_clears_integrals`<br>FAULT 中は運転指令を無視し、リセット後の運転は積分項を消してから始める | 前提: 運転指令 10 Hz で 100 周期運転し（積分項がたまる）、ハードウェア遮断で `Fault`<br>1. 運転指令 10 Hz を与えて 1 周期進める<br>2. リセットし、運転指令 10 Hz を与えて 1 周期進める | ・手順 1: `Fault` のまま、電圧を出さない<br>・手順 2: `Run`、電圧は初めての運転の 1 周期目と同じ 0.024 V（誤差 1e-7 V 以内） | SPEC-PROT-006<br>SPEC-PROT-008<br>SPEC-VEC-005 |
| UT-AVEC-08 | `voltage_stays_inside_circle`<br>RUN 中の電圧は上限の円に収まる | 前提: 運転指令 10 Hz で `Run`<br>1. q 軸電流 −14 A（目標から大きく外れた値）を計測させて 300 周期進める | ・電圧ベクトルの大きさ = 200 V（誤差 1e-3 V 以内）<br>・三相の電圧の振幅 √(2/3 × (vu² + vv² + vw²)) も 200 V 以下（誤差 1e-3 V 以内） | SPEC-VEC-007<br>SPEC-VEC-010 |
| UT-AVEC-09 | `exposes_internal_values`<br>制御の内部の値を読める。Run でなければ、電流の目標と電圧指令は 0 | 1. 初期化の直後に読む<br>2. 10 Hz の運転指令を与え、1 周期進めて読む<br>3. しきい値を超える電流（20 A）を 1 周期、続けて `Fault` になるまで与えて読む<br>4. 作り直し、運転を始めてから、停止指令を与えて `Stop` になるまで進めて読む | ・手順 1: 目標・運転指令・回数・電圧指令はすべて 0<br>・手順 2: 目標 10 Hz、運転指令あり、q 軸電流の目標 0.004 A、q 軸の電圧 = 出力電圧 = 0.024 V<br>・手順 3: 1 周期目の回数は 1。`Fault` では電流の目標と電圧指令が 0<br>・手順 4: 電流の目標と電圧指令は 0、運転指令なし | SPEC-PARAM-009 |
| UT-AVEC-10 | `protection_params_only_while_stopped`<br>保護と上限の値は Stop のときだけ変えられ、変えた後の値で Fault になる | 1. `Stop` で過電流しきい値を 5 A、判定回数を 2 回、q 軸電流の上限を 4 A にする。16 A も指定する<br>2. 運転を始め、保護と上限の値、ゲインと加減速レートを変えようとする<br>3. 6 A を流して `Fault` にし、しきい値を 15 A に戻そうとする | ・手順 1: 5 A・2 回・4 A は受け付け、16 A は範囲の外<br>・手順 2: 保護と上限の値は断り、ゲインと加減速レートは受け付ける<br>・手順 3: 2 回目の判定で `Fault` になり、しきい値の変更は断る | SPEC-PARAM-003<br>SPEC-PARAM-008 |
| UT-AVEC-11 | `electrical_angle_is_wrapped`<br>電気角を、0〜2π に戻して返す | 前提: 初期化した直後。極対数 2<br>1. 何もせずに電気角を読む<br>2. 機械角 0.3・3.0・4.0・−0.5 rad で、それぞれ 1 周期進めて読む<br>3. 機械角 513 rad（電気角 1026 rad。上限 1024 rad を超える）と NaN で、それぞれ 1 周期進めて読む | ・手順 1: 0 rad<br>・手順 2: 0.6、6.0、8 − 2π ≒ 1.7168、2π − 1 ≒ 5.2832 rad（誤差 1e-5 rad 以内）<br>・手順 3: どちらも 0 rad | SPEC-PARAM-009 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-AVEC:end -->

#### 5.1.7 制御周期の割り込みと共有 `inv_app::control_task::tests`

割り込み禁止は、`critical-section` の `std` 実装（全スレッド共通のロック）で代用する。排他されていない読み書きがないことは、`unsafe` を禁止したうえで `static` に置けることから、コンパイラが保証する。

<!-- usdm:test-cases:rs:UT-TASK:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-TASK-01 | `one_interrupt_runs_one_tick`<br>割り込み 1 回で制御周期の処理を 1 回行う | 1. 50 Hz の運転指令を出す<br>2. 割り込みを 3 回起こす<br>3. 電流を 20 A にして割り込みを `OC_TRIP_COUNT`（3）回起こす | ・手順 1: `Stop` のまま、PWM の指令 0 回<br>・手順 2: `Run`、1.5 Hz・6 V、PWM の指令 3 回、HAL の実装の周波数 1.5 Hz<br>・手順 3: `Fault`、HAL の実装の電圧 0 V | SPEC-TASK-001 |
| UT-TASK-02 | `does_nothing_until_installed`<br>アプリケーションを登録するまでは何もしない | 1. 登録する前に割り込みを 2 回起こし、`with` を呼ぶ<br>2. 登録してから割り込みを 1 回起こす<br>3. もう一度登録する | ・手順 1: `with` は `None` を返し、計測結果もない<br>・手順 2: 登録する前の割り込みからの間隔は数えない<br>・手順 3: 前のアプリケーションが返る | SPEC-TASK-005 |
| UT-TASK-03 | `measures_jitter_and_execution_time`<br>割り込みの間隔のずれと処理時間を計測する | 1. 1 回目の割り込みを起こす（処理時間 40）<br>2. 間隔 1000・1030・950・1000 カウントで割り込みを起こす（処理時間 40）<br>3. 間隔 1000 で割り込みを起こす（処理時間 25） | ・手順 1: 計測結果はまだない<br>・手順 3: 間隔は最小 950・最大 1030、ジッタ 50、処理時間の最大 40 | SPEC-TASK-002 |
| UT-TASK-04 | `counter_wraps_around`<br>カウンタが一周しても正しく計測する | 1. カウンタが一周する 400 カウント前と、その 1000 カウント後に割り込みを起こす（1 回目は処理中に一周する） | ・間隔は最小・最大とも 1000、ジッタ 0、処理時間 500 | SPEC-TASK-002 |
| UT-TASK-05 | `timing_can_be_reset`<br>計測をやり直せる | 1. 間隔 5000 で割り込みを起こしてから、計測をやり直す<br>2. さらに 7000 カウント後と、その 1010 カウント後に割り込みを起こす | ・手順 1: 計測結果はまだない<br>・手順 2: 間隔は最小・最大とも 1010、ジッタ 10、処理時間 3 | SPEC-TASK-002 |
| UT-TASK-06 | `keeps_outer_critical_section`<br>割り込み禁止区間の中から呼んでも、禁止区間は続く | 1. 割り込み禁止区間の中で別のスレッドを起動し、そのスレッドも禁止区間に入ろうとする<br>2. 最初の禁止区間の中から `with`・`timing`・`on_timer` を呼び、20 ms 待つ | ・手順 2 の間、別のスレッドは禁止区間に入れない | SPEC-TASK-004 |
| UT-TASK-07 | `concurrent_access_is_consistent`<br>割り込みとメイン処理が同時に動いても、途中の状態を読まない | 前提: 割り込みはスレッドで代用する<br>1. 制御周期の処理を 20000 回、別のスレッドで続けて行う<br>2. その間、PWM の更新割り込みの代わりのスレッドで、HAL の実装に渡った電圧と周波数を読む<br>3. その間、メイン処理から運転・停止・状態と計測結果の読み出し・計測のやり直しを繰り返す | ・読んだ値は、いつも 電圧 = 周波数 × 4 V/Hz（上限 200 V）を満たす | SPEC-TASK-003 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-TASK:end -->

#### 5.1.8 HAL 層 実機の実装 `inv_hal_stm32`

PWM・ゲートの端子・ADC・遮断の記録を模擬に差し替え、書き込まれた値を確かめる。周辺回路の操作が失敗したときの動作も確かめる。

<!-- usdm:test-cases:rs:UT-STM:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-STM-01 | `duty_makes_commanded_line_voltage`<br>線間電圧の実効値と相順が指令どおりになる | 1. 直流 300 V、指令 200 V で、位相を 1 度ずつ変えてデューティ比を計算する | ・U-V・V-W・W-U 間の電圧の実効値 = 200 V（誤差 0.1 V 以内）<br>・U-V 間の電圧 = 200√2 × sin(位相 + 30°)、V-W 間はその 120° 遅れ（誤差 0.1 V 以内） | SPEC-HW-002 |
| UT-STM-02 | `duty_is_limited`<br>デューティ比は上限・下限を超えない | 1. 直流 300 V、上限 0.95、指令 1000 V で、位相を 1 度ずつ変えてデューティ比を計算する | ・全相が 0.05 以上 0.95 以下で、上限と下限の両方に達する | SPEC-HW-005 |
| UT-STM-03 | `peak_current_covers_all_phases`<br>どの瞬間に測っても、電流の計測値は振幅の 86.6% 以上になる | 1. 振幅 10 A の三相電流の U・V 相を、位相を 1 度ずつ変えて渡す | ・絶対値が 8.66 A 以上で、三相の絶対値の最大と一致する（誤差 0.001 A 以内）<br>・符号も含めて、三相のどれかと一致する | SPEC-HW-007 |
| UT-STM-04 | `gate_stays_off_until_first_command`<br>最初の電圧指令まではゲートが遮断されている | 1. 組み立てて、更新割り込みの処理を 1 回行う<br>2. 電圧を指令する | ・手順 1 では一度もゲートが有効にならず、三相のデューティ比は等しい<br>・手順 2 でゲートが有効になる | SPEC-HW-009 |
| UT-STM-05 | `pwm_update_advances_phase`<br>指令した周波数で位相が進み、デューティ比が PWM に出る | 1. 200 V・50 Hz を指令し、0.1 秒分（1000 回）更新割り込みの処理を行う | ・U-V 間の電圧が負から正に変わる回数が 5 回（50 Hz × 0.1 s）<br>・U-V 間の電圧の最大が 200√2 V（誤差 0.5 V 以内） | SPEC-HW-002 |
| UT-STM-06 | `outputs_zero_voltage_without_frequency`<br>周波数を渡さなければ 0 V のまま | 1. 200 V だけを指令して、更新割り込みの処理を 10 回行う<br>2. 50 Hz を渡して、更新割り込みの処理を 1 回行う | ・手順 1 では三相のデューティ比が等しい（線間電圧 0 V）<br>・手順 2 では三相のデューティ比が異なる | SPEC-HW-012 |
| UT-STM-07 | `gate_shutdown_is_immediate_and_held`<br>ゲート遮断はその場で効き、次の指令まで続く | 1. 200 V・50 Hz で 100 回更新してから、ゲートを遮断する<br>2. 更新割り込みの処理を行う<br>3. もう一度 200 V・50 Hz を指令し、更新割り込みの処理を行う | ・手順 1 の直後にゲートが遮断され、三相のデューティ比が等しい<br>・手順 2 の後も遮断のまま<br>・手順 3 でゲートが有効になり、位相 0 から出力を始める | SPEC-HW-008 |
| UT-STM-08 | `read_current_converts_adc_counts`<br>ADC の値を電流に換算する | 1. (U, V) = (0, 0)、(12, -6)、(3, -14)、(8, 8) A にあたる ADC 値を設定し、電流を読む | ・0、12、-14、-16 A（誤差 0.001 A 以内） | SPEC-HW-007 |
| UT-STM-09 | `invalid_command_outputs_zero_voltage`<br>異常な指令では 0 V になる | 1. 200 V・50 Hz で 30 回更新してから、異常な電圧または周波数を指令して 1 回更新する<br>2. 200 V・5000 Hz（上限ちょうど）を指令して 1 回更新する | ・手順 1: 三相のデューティ比が等しい（線間電圧 0 V）<br>・手順 2: 三相のデューティ比が異なる（指令として受け付ける） | SPEC-HW-011 |
| UT-STM-10 | `init_failure_keeps_gate_off`<br>組み立てに失敗したら、ゲートは遮断のまま | 前提: 直前までゲートが有効だった状態から始める<br>1. 標準の設定から 1 項目だけを範囲外の値に変えて組み立てる<br>2. PWM の周期が 99 カウント、電流計測の失敗、PWM の故障のそれぞれで組み立てる | ・すべて対応する `InitError` を返し、ゲートは遮断のまま | SPEC-HW-013 |
| UT-STM-13 | `command_does_not_override_hardware_trip`<br>ハードウェアが遮断したら、電圧の指令ではゲートを有効に戻さない | 1. 運転中に遮断信号を入れ、電圧を指令する<br>2. ゲートの遮断を指示してから、電圧を指令する<br>3. 遮断信号が続いたまま記録を 2 回読み、電圧を指令する<br>4. 遮断信号を戻して記録を 2 回読み、電圧を指令する | ・手順 1〜3: ゲートは遮断のまま。手順 3 で読んだ記録は 2 回とも遮断あり<br>・手順 4: 記録は 1 回目だけ遮断あり。指令でゲートが有効になる | SPEC-HW-016 |
| UT-STM-15 | `dead_time_is_never_shorter_than_requested`<br>デッドタイムは指定より短くならない | 1. 1 GHz（1 カウント = 1 ns）で 1〜1008 ns を変換し、設定値をカウントに戻す<br>2. 0 ns と 1009 ns を変換する<br>3. 170 MHz で 1000 ns を変換する | ・手順 1: 指定以上で、指定より 16 カウント以上は長くならない<br>・手順 2: `None`<br>・手順 3: 0x95（170 カウント） | SPEC-HW-004 |
| UT-STM-16 | `output_failure_shuts_down_and_stays_off`<br>PWM やゲートの操作に失敗したら、その場で遮断し、有効に戻さない | 1. 運転中に U・V・W 相のどれか 1 つを書けなくして、更新割り込みの処理を 1 回行う<br>2. 故障が直ったことにして、電圧を指令する<br>3. 停止中にゲートを有効にする操作を失敗させ、電圧を指令する。直ったことにして、もう一度指令する<br>4. 運転中にゲートを遮断する操作を失敗させ、遮断を指示する | ・手順 1: ゲートが遮断される。電流の計測値は無限大（Application 層が過電流と判定する値）<br>・手順 2・3: ゲートは遮断のまま<br>・手順 4: 線間電圧が 0 V になり、電流の計測値は無限大 | SPEC-HW-017 |
| UT-STM-18 | `measure_does_not_disturb_protection`<br>今の値をまとめて読んでも、計測と保護に影響しない | 1. 組み立てた直後に読む<br>2. 200 V・50 Hz で 30 回更新し、U 相 3 A・V 相 -5 A の電流を読んでから、ADC を失敗させて値を読む<br>3. ハードウェアの遮断を起こして読む<br>4. 計測が失敗する状態で電流を読んでから、値を読む | ・手順 1: ゲートは遮断、電流・電圧・位相は 0、デューティ比は 0.5<br>・手順 2: 電流は 3・-5・2 A（ADC を読み直さない）。デューティ比は PWM に書いた値、電圧の和は 0 で、U-V 間の電圧はデューティ比の差 × 320 V。位相は 30 × 50 / 10000 回転<br>・手順 3: ゲートは遮断、電圧は 0<br>・手順 4: 電流の大きさは三相とも無限大 | SPEC-HW-018 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-STM:end -->

#### 5.1.9 Hardware 層 `inv_hardware_sim::tests`

<!-- usdm:test-cases:rs:UT-DRV:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-DRV-01 | `current_converges_to_v_over_r`<br>一定電圧を加え続けると電流は V/R に収束する | 前提: R = 20 Ω、L = 0.5 H、`apply_voltage(200.0)`（ゲート ON）<br>1. `step(0.001)` を 1000 回呼ぶ（1 s = 時定数 L/R = 25 ms の 40 倍） | ・`current_a()` が 10.0 A に一致（誤差 1e-6 未満） | SPEC-SIM-001 |
| UT-DRV-02 | `open_gate_removes_voltage`<br>ゲート遮断後は印加電圧 0 V で電流が減衰する | 前提: R = 5 Ω、L = 0.5 H、100 V で 1 ステップ通電（電流 > 0）<br>1. `open_gate()`<br>2. `step(0.01)` を 1 回呼ぶ | ・`gate_on()` = `false`<br>・電流が遮断前より小さい | SPEC-SIM-001 |
| UT-DRV-03 | `set_resistance_changes_load`<br>負荷抵抗を変更できる | 前提: R = 20 Ω<br>1. `set_resistance(5.0)` | ・`resistance_ohm()` = 5.0 Ω | SPEC-SIM-002 |
| UT-DRV-04 | `limit_keeps_integration_stable`<br>使える抵抗とインダクタンスの端では、電流が振動も発散もしない | 前提: L = 0.5 H、刻み 10 ms<br>1. 最大の抵抗を求める<br>2. 50 Ω で 200 V を 100 ステップ掛ける<br>3. 110 Ω にして 100 ステップ進める<br>4. 最小のインダクタンスを求めて設定し、200 ステップ進める | ・手順 1: 50 Ω（誤差 1e-9 未満）<br>・手順 2: どのステップでも 4 A（V ÷ R）を超えず、最後は 4 A<br>・手順 3: 1000 A を超える（発散する）<br>・手順 4: 1.1 H で、電流は 200 V ÷ 110 Ω になる | SPEC-PARAM-004<br>SPEC-PARAM-005 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-DRV:end -->

C 言語版の `test_hardware_sim_motor` と同じケースで、シミュレーションの物理モデルそのものを確かめる。

#### 5.1.10 Hardware 層 仮想 PMSM `inv_hardware_sim::pmsm::tests`

C 言語版の `test_hardware_sim_pmsm` と同じケースで、仮想 PMSM の式を確かめる（C 言語版の 5.1.10 節を参照）。

<!-- usdm:test-cases:rs:UT-PMSM:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-PMSM-01 | `init_starts_at_rest`<br>初期化すると停止・電流 0 A・機械角 0 rad・ゲート遮断になる | 1. `SimPmsm::new` の直後に、三相の電流と機械角を読む | ・三相の電流 0 A、機械角 0 rad、発生トルク 0 N·m、ゲート遮断 | SPEC-VEC-018 |
| UT-PMSM-02 | `voltage_input_uses_rotor_frame`<br>三相の電圧を、回転子の角度に合わせて dq 軸の電圧として受け取る | 前提: 停止中（ω = 0）、電流 0 A、機械角 π/4 rad<br>1. U 相 0 V・V 相 5√3 V・W 相 −5√3 V（d 軸 10 V・q 軸 0 V に当たる）を与え、1 ステップ進める | ・d 軸電流 = 10 V × 100 µs ÷ 5 mH = 0.2 A、q 軸電流 = 0 A（誤差 1e-5 A 以内） | SPEC-VEC-018 |
| UT-PMSM-03 | `phase_currents_follow_rotor_angle`<br>dq 軸の電流を、回転子の角度に合わせて三相の電流として返す | 前提: d 軸電流 0 A、q 軸電流 2 A、機械角 π/4 rad<br>1. 三相の電流と機械角を読む | ・U 相 −2 A、V 相 1 A、W 相 1 A（誤差 1e-5 A 以内。q 軸は d 軸より電気角で π/2 進む）<br>・機械角 π/4 rad | SPEC-VEC-018 |
| UT-PMSM-04 | `angle_wraps_and_tracks_speed`<br>機械角は速度で進み、0〜2π に収まる | 前提: ゲート遮断（電流 0 A）、負荷 0 N·m<br>1. 機械角 6.275 rad・速度 100 rad/s で 1 ステップ進める<br>2. 機械角 0.005 rad・速度 −100 rad/s で 1 ステップ進める | ・手順 1: 機械角 = 6.275 + 0.01 − 2π ≒ 0.0018 rad。速度は摩擦の分だけ小さくなる（100 − 100 µs × 0.1 ÷ 0.005 = 99.998 rad/s）<br>・手順 2: 機械角 = 0.005 − 0.01 + 2π ≒ 6.2782 rad | SPEC-VEC-018 |
| UT-PMSM-05 | `steady_state_matches_theory`<br>定常状態の電流・トルク・速度が、モータの式から計算した値と一致する | 前提: 停止中から始める<br>1. 負荷を 1 N·m にし、毎ステップ、今の機械角で上の dq 軸の電圧を三相に直して与え、2 s 進める | ・速度 = 50π rad/s（誤差 0.1% 以内）<br>・q 軸電流 = 1.9285 A（誤差 2e-3 A 以内）、d 軸電流 = 0 A（誤差 5e-3 A 以内）<br>・発生トルク = 負荷 ＋ 摩擦 = 1 + B ω（誤差 1e-3 N·m 以内）<br>・三相の電流から求めた振幅 √(2/3 × (iu² + iv² + iw²)) = q 軸電流（誤差 2e-3 A 以内）単精度の速度（約 157 rad/s）は、1 ステップの増分が 1.5e-5 rad/s（最小の刻みの半分）より小さいと変わらなくなる。このため速度は理論値の 0.01% 手前で止まり、q 軸の電圧方程式を通して d 軸電流に約 0.002 A の差が残る。 | SPEC-VEC-021 |
| UT-PMSM-06 | `gate_off_zero_current_and_coasts`<br>ゲートを遮断すると電流は 0 A になり、摩擦と負荷で減速して止まる | 前提: 速度 100 rad/s、d 軸電流 1 A、q 軸電流 2 A、負荷 1 N·m、ゲート有効<br>1. `open_gate` を呼び、1 ステップ進める<br>2. 続けて 1 s 進める | ・手順 1: d 軸・q 軸電流 0 A、三相の電流 0 A、発生トルク 0 N·m、ゲート遮断<br>・手順 1: 速度 = 100 − 100 µs × (B × 100 + 1) ÷ J = 99.978 rad/s（誤差 1e-4 以内）<br>・手順 2: 途中の速度は −0.022 rad/s（負荷が 1 ステップだけ逆向きに効いた分）を下回らず、最後は 0.022 rad/s 以下 | SPEC-VEC-019<br>SPEC-VEC-020 |
| UT-PMSM-07 | `load_acts_only_while_forward`<br>負荷トルクは正の向きに回っている間だけ働く | 前提: ゲート遮断（電流 0 A）<br>1. 停止中に負荷を 1 N·m にして、1000 ステップ進める<br>2. 速度 10 rad/s で負荷 0 N·m と 2 N·m のときに 1 ステップずつ進め、速度の減り方を比べる | ・手順 1: 速度 0 rad/s、機械角 0 rad のまま<br>・手順 2: 負荷 2 N·m のほうが 100 µs × 2 ÷ J = 0.04 rad/s だけ多く減る（誤差 1e-5 以内） | SPEC-VEC-020 |
| UT-PMSM-08 | `config_change_keeps_state_and_pole_pairs`<br>定数を変えても、その瞬間の電流・速度・角度と、極対数は変わらない | 1. q 軸に 5 V を 100 周期かけて回す<br>2. 巻線抵抗を 2 Ω、極対数を 3 にした定数を渡す | ・三相の電流・速度・機械角は、変える前と同じ。巻線抵抗は 2 Ω、極対数は 2 のまま | SPEC-PARAM-010 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-PMSM:end -->

#### 5.1.11 起動オプション `app_main::options::tests`

<!-- usdm:test-cases:rs:UT-OPT:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-OPT-01 | `no_option_keeps_batch_mode`<br>オプションなしは今までどおりの一括出力（251 行） | 1. オプションなしで解析する<br>2. `last_step` を呼ぶ | ・realtime = false、duration_s = 2.5<br>・最後の周期 = 250（0〜2.5 s の 251 行） | SPEC-SIM-005<br>SPEC-SIM-006 |
| UT-OPT-02 | `realtime_defaults_to_standard_scenario_length`<br>`--realtime` だけなら標準シナリオの長さで実時間出力する | 1. `--realtime` で解析する | ・realtime = true、最後の周期 = 250 | SPEC-SIM-005<br>SPEC-SIM-006 |
| UT-OPT-03 | `duration_accepts_both_forms`<br>`--duration` は 2 つの書き方で指定でき、周期数に四捨五入される | 1. `--realtime --duration 0.5` で解析する<br>2. `--duration=10 --realtime` で解析する（順序を入れ替える） | ・手順 1: 最後の周期 = 50<br>・手順 2: 最後の周期 = 1000 | SPEC-SIM-006 |
| UT-OPT-04 | `zero_duration_runs_until_stopped`<br>実行時間 0 は止められるまで続ける | 1. `--realtime --duration 0` で解析する | ・最後の周期 = `None`（終わりなし） | SPEC-SIM-006 |
| UT-OPT-05 | `duration_requires_realtime`<br>`--duration` は `--realtime`（または `--commands`）なしでは使えない | 1. `--duration 1` で解析する | ・エラーになり、理由に `--realtime` を含む | SPEC-SIM-005 |
| UT-OPT-06 | `rejects_invalid_values_and_unknown_options`<br>不正な実行時間・不明なオプションはエラーになる | 1. `--duration` の値を、なし・"-1"・"abc"・"1s"・"" にして解析する<br>2. `--fast`（不明なオプション）で解析する | ・すべてエラー<br>・不明なオプションの理由にオプション名を含む | SPEC-SIM-006 |
| UT-OPT-07 | `help_prints_usage`<br>`--help` で使い方を出す | 1. `--help` と `-h` で解析する | ・どちらも `Parsed::Help`<br>・使い方に `--realtime` と `--duration` を含む | SPEC-SIM-005 |
| UT-OPT-08 | `accepts_commands_file_and_manual`<br>指令ファイルとシナリオなしを指定できる | 1. オプションなしで解析する<br>2. `--commands cmds.txt` で解析する<br>3. `--realtime --commands=cmds.txt` で解析する<br>4. `--realtime --manual` で解析する<br>5. `--commands cmds.txt --duration 4`（実時間モードなし）で解析する | ・手順 1: `commands_path` は `None`、`manual` は false<br>・手順 2・3: `commands_path` は "cmds.txt"<br>・手順 4: `manual` は true<br>・手順 5: 最後の周期は 400 番（指令ファイルなら一気に計算する時間も変えられる） | SPEC-SIM-007<br>SPEC-SIM-008 |
| UT-OPT-09 | `rejects_invalid_commands_and_manual`<br>指令ファイル・シナリオなしの誤った指定はエラーになる | 1. `--commands`（ファイルなし）、`--commands=`（空）で解析する<br>2. `--manual`（`--realtime` なし）で解析する<br>3. `--realtime --manual --commands cmds.txt` で解析する | ・すべてエラー<br>・手順 3 の理由に `--manual` を含む | SPEC-SIM-007 |
| UT-OPT-10 | `selects_control_mode`<br>`--control` で制御方式を選び、既定は V/f 制御 | 1. オプションなし、`--control vf`、`--control vector`、`--control=vector` で解析する<br>2. `--control vector` に `--realtime` を加えて解析する<br>3. `--control dq`、`--control`（値なし）で解析する | ・手順 1: 制御方式は vf、vf、vector、vector<br>・手順 2: vector で実時間モード<br>・手順 3: エラー。理由に "--control" を含む | SPEC-VEC-015 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-OPT:end -->

#### 5.1.12 指令 `inv_command::tests`・`app_main::command::tests`

指令（`run <Hz>` / `stop` / `reset` / `load <Ω>` / `torque <N·m>` / `quit`）の解析と、時刻付きの指令ファイルを確かめる（C 言語版 UT-SCMD と同じケース）。指令の反映は 5.2.4 節で確かめる。

<!-- usdm:test-cases:rs:UT-SCMD:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-SCMD-01 | `parses_all_commands`<br>5 種類の指令を読める | 1. "run 50"、"stop"、"reset"、"load 5"、"quit" を解析する<br>2. 前後の空白と CR 付きの " run 12.5\r\n" を解析する | ・すべて読めて、種類と値が合う<br>・手順 2 は `Run(12.5)` | SPEC-SIM-007<br>SPEC-SIM-008 |
| UT-SCMD-02 | `empty_lines_are_skipped`<br>空の行は指令なしとして読み飛ばす | 1. ""、"\n"、" \t\r\n" を解析する | ・すべて `Ok(None)` | SPEC-SIM-007 |
| UT-SCMD-03 | `rejects_malformed_commands`<br>形式の違う指令は理由を付けて拒否する | 1. 形式の違う行と範囲の外の値を解析する<br>2. 範囲の端の値を解析する | ・手順 1: すべてエラー。不明な指令の理由に指令名を含む<br>・手順 2: run 400、load 0.1、load 1000、127 byte の行（空白で埋めた "stop"）は読める | SPEC-SIM-007 |
| UT-SCMD-05 | `script_yields_commands_by_step`<br>時刻付きの指令ファイルを周期の順に取り出す | 1. "# コメント"、空行、"0.10 run 50"、"1.5 load 5"、"1.50 stop"、" 2 quit" を読む<br>2. 周期 9・10・11・150（2 回）・150・200 で `next` を呼ぶ | ・読めて、指令は 4 つ<br>・周期 9 はなし、10 は run 50、11 はなし<br>・周期 150 は load 5、stop の順に返し、3 回目はなし<br>・周期 200 は quit | SPEC-SIM-008 |
| UT-SCMD-06 | `script_rejects_invalid_lines`<br>誤った指令ファイルは行の番号を付けて拒否する | 1. 誤りを 1 つ含むファイルをそれぞれ読む | ・すべてエラー<br>・時刻が戻るファイル（2 行目）の理由は "2 行目" で始まる | SPEC-SIM-008 |
| UT-SCMD-07 | `empty_script_has_no_commands`<br>空の指令ファイルは指令なしになる | 1. "# nothing\n" を読み、周期 0 で `next` を呼ぶ | ・読めて、指令は 0 個、取り出せる指令はない | SPEC-SIM-008 |
| UT-SCMD-08 | `line_buffer_splits_lines`<br>届いた文字を 1 行ずつにまとめる | 1. "run 50\n"、"stop\r\n"、0xFF の行、128 byte の行、129 byte の行、300 byte の行、"reset\n" を続けて入れる | ・行は "run 50"、"stop"、""（CR と LF の間）、`NotText`、128 byte の行、`TooLong` が 2 回、"reset" の順になる | SPEC-FW-002 |
| UT-SCMD-09 | `parses_torque_within_range`<br>torque で負荷トルクを指定し、範囲の外と値なしは拒否する | 1. "torque 1.5"、"torque 0"、"torque 10" を解析する<br>2. "torque -0.1"、"torque 10.1"、"torque"、"torque abc"、"torque 1 2" を解析する | ・手順 1: `Torque(1.5)`・`Torque(0.0)`・`Torque(10.0)`<br>・手順 2: エラー。範囲の外は理由に "0〜10 N·m"、ほかは "torque には" を含む | SPEC-VEC-023 |
| UT-SCMD-11 | `keeps_debug_command_text`<br>設定値と変数の指令は、行をそのまま取り出す | 1. "params"、"set v_per_hz 5"、"vars"、"watch freq_hz,run_cmd"、"period 1" を読む<br>2. "stop"、空の行、128 文字の "set …" を読む<br>3. 指令ファイル "0.2 set v_per_hz 5" を読む<br>4. 511 byte と 512 byte の watch を読む | ・手順 1: `Debug` で、中身は元の行と同じ<br>・手順 2: stop は `Command`、空の行はなし、長い行はエラー<br>・手順 3: 周期 20 に、`Debug` として取り出せる<br>・手順 4: 511 byte は受け付け、512 byte はエラー（すべての信号を 1 行で選べる） | SPEC-PARAM-001<br>SPEC-PARAM-006 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-SCMD:end -->

設定値の一覧と返事に使う数の書き方（`app_main::debug::tests`。C 言語版は標準の `printf` を使うので、Rust 版だけのケース）:

<!-- usdm:test-cases:rs:UT-SDBG:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-SDBG-01 | `formats_like_c`<br>数の書き方が C 言語の `%g` と同じ | 1. それぞれの値を文字列にする | ・C 言語の `printf("%g")` の結果と同じ | SPEC-PARAM-001 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-SDBG:end -->

#### 5.1.13 Middleware 層の性質ベーステスト `crates/02_middleware/tests/component_properties.rs`

決まった値ではなく、どんな入力でも成り立つべき性質を `proptest` のランダムな入力で確かめる。1 つの性質につき 256 通りで、`cargo test`（CI の `just test`）で毎回実行する。

- 回数を増やすとき: `PROPTEST_CASES=100000 cargo test --release -p inv_middleware --test component_properties`
- 失敗したとき: できるだけ単純な入力まで縮めて表示し、その種を `crates/02_middleware/tests/component_properties.proptest-regressions` に保存する。このファイルをコミットすると、次回から必ず同じ入力も試される。CI で失敗したときは、ログに表示される `cc …` の行をこのファイルに書き写す

<!-- usdm:test-cases:rs:UT-PBT:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-PBT-01 | `ramp_stays_between_previous_frequency_and_target`<br>ランプは目標を行き過ぎず、目標から遠ざからない | 1. ランダムなパラメータと周期で、目標を 1〜7 回変えながら `ramp_step` を繰り返す | ・どの周期でも、更新後の周波数は更新前の周波数と目標の間（両端を含む）にある<br>・目標に一致した後は、目標が変わるまで動かない | SPEC-VF-007<br>SPEC-VF-008 |
| UT-PBT-02 | `ramp_changes_by_accel_rate_times_dt`<br>1 周期の変化量は accel_rate × dt で、目標の手前だけ残りの分になる | 1. ランダムなパラメータと周期で、目標を 1〜7 回変えながら `ramp_step` を繰り返す | ・どの周期でも、変化量の大きさ = min(`accel_rate_hz_s` × `dt`, 目標までの残り)（誤差 1e-9 Hz 以内） | SPEC-VF-005<br>SPEC-VF-006 |
| UT-PBT-03 | `ramp_reaches_target_in_expected_steps`<br>ランプは計算どおりの周期数で目標にちょうど到達する | 1. ランダムな周波数まで加速してから、別のランダムな目標に変える<br>2. それぞれ 距離 ÷ (`accel_rate_hz_s` × `dt`) を切り上げた数 ＋ 1 周期だけ進める | ・どちらも周波数が目標と完全に一致する | SPEC-VF-007<br>SPEC-VF-008 |
| UT-PBT-04 | `voltage_is_always_within_limits`<br>電圧はどんな周波数でも 0 以上、上限以下に収まる | 前提: NaN は対象外（周波数はランプの計算結果で、NaN にならない）<br>1. ランダムなパラメータと、NaN 以外のすべての `f64` から選んだ周波数で `calc_voltage` を呼ぶ | ・0 ≦ 電圧 ≦ `max_voltage_v` | SPEC-VF-002<br>SPEC-VF-003 |
| UT-PBT-05 | `voltage_follows_vf_curve`<br>電圧は上限までは周波数に比例し、上限を超えると一定になる | 1. 折れ点の周波数の 0〜3 倍の周波数で `calc_voltage` を呼ぶ | ・折れ点より下: 電圧 ÷ 周波数 = `v_per_hz`（相対誤差 1e-12 以内）<br>・折れ点より上: 電圧 = `max_voltage_v` | SPEC-VF-001<br>SPEC-VF-002 |
| UT-PBT-06 | `overcurrent_is_symmetric_with_exact_threshold`<br>過電流の判定は電流の向きによらず、しきい値を境に切り替わる | 1. ランダムなしきい値と、NaN 以外のすべての `f64` から選んだ電流で `is_overcurrent` を呼ぶ<br>2. しきい値ちょうどの電流と、それより 1 段だけ大きい `f64` の電流で、正負とも呼ぶ | ・手順 1: 電流の符号を変えても結果が同じで、\|電流\| > しきい値 と一致する<br>・手順 2: しきい値ちょうどは `false`、1 段大きい電流は `true` | SPEC-PROT-002 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-PBT:end -->

#### 5.1.14 信号の一覧と選択（Monitor オブジェクト） `monitor`

<!-- usdm:test-cases:rs:UT-MON:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-MON-01 | `reads_selected_signals_in_order`<br>選んだ信号の、そのときの値を、選んだ順に読む | 1. 作った直後の、選んだ数を調べる<br>2. count,gate を選んで読み、元の値を変えてもう一度読む<br>3. volt に選び直して読む<br>4. 選択をやめる | ・手順 1・4: 0 個<br>・手順 2: 7・1、続けて 8・0<br>・手順 3: 1 個で、1.5 | SPEC-PARAM-006<br>SPEC-PARAM-007 |
| UT-MON-02 | `rejects_and_keeps_selection`<br>選べない指定は、理由と名前を返し、前の選択を変えない | 1. volt を選ぶ<br>2. 知らない名前・名前の一部・空の名前・重複・3 個を指定する<br>3. 上限を `MONITOR_MAX` + 1 にして作る | ・手順 2: 断った理由と名前が返り、volt を選んだまま<br>・手順 3: 上限は `MONITOR_MAX` になる | SPEC-PARAM-007 |
| UT-MON-03 | `kinds_have_names`<br>信号の種類の名前 | 1. 3 つの種類の名前を調べる | ・digital・analog・variable | SPEC-PARAM-006 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-MON:end -->

#### 5.1.15 Application 層 制御方式に共通の本体 `inv_app::inverter_core::tests`

C 言語版の `test_inverter_core` と同じケースで、`InverterCore` だけを動かして確かめる（C 言語版の 5.1.15 節を参照）。

<!-- usdm:test-cases:rs:UT-CORE:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| UT-CORE-01 | `step_tells_what_to_do_each_cycle`<br>運転の始まり・継続・停止で、制御方式が行うことを 1 周期ごとに返す | 1. 指令なしで 1 周期進める<br>2. 運転指令 1 Hz を与え、2 周期進める<br>3. 停止指令を与え、3 周期進める | ・手順 1: `Idle`<br>・手順 2: `Start(0.5)`、`Output(1.0)`<br>・手順 3: `Output(0.5)`、`Shutdown`（状態は `Stop`）、`Idle` | SPEC-CMD-002<br>SPEC-CMD-003<br>SPEC-CMD-004<br>SPEC-CMD-005<br>SPEC-CMD-006 |
| UT-CORE-02 | `zero_target_with_command_keeps_running`<br>運転指令があれば、目標が 0 Hz でも停止しない | 1. 運転指令 0 Hz を与え、2 周期進める | ・`Start(0.0)`、`Output(0.0)`。状態は `Run` のまま | SPEC-CMD-006 |
| UT-CORE-03 | `protect_trips_once_after_n_consecutive`<br>過電流が N 回続いた周期に 1 回だけ、遮断を求める | 前提: 運転指令 50 Hz で 2 周期運転（1.0 Hz）<br>1. 過電流で 2 回、正常で 1 回、過電流で 2 回判定する<br>2. もう 1 回、過電流で判定する<br>3. `Fault` のまま、過電流とハードウェア遮断で判定し、1 周期進める | ・手順 1: すべて `false`<br>・手順 2: `true`。状態は `Fault`、運転指令なし、周波数と目標は 0 Hz、過電流の連続の数は 0<br>・手順 3: `false`、`Idle` | SPEC-PROT-003<br>SPEC-PROT-005<br>SPEC-PROT-007<br>SPEC-PROT-011<br>SPEC-PROT-012 |
| UT-CORE-04 | `hardware_trip_faults_immediately`<br>ハードウェア遮断は、`Stop` でも 1 回で `Fault` にする | 1. `Stop` で、過電流なし・ハードウェア遮断ありで判定する | ・`true`。状態は `Fault` | SPEC-PROT-009 |
| UT-CORE-05 | `fault_ignores_start_until_reset`<br>`Fault` 中は運転指令を無視し、リセットで `Stop` に戻る | 1. 運転中（50 Hz、1 周期）に異常リセットする<br>2. ハードウェア遮断で `Fault` にし、運転指令を与える<br>3. 異常リセットし、1 周期進める | ・手順 1: `Run` のまま、運転指令も残る<br>・手順 2: `Fault` のまま、運転指令なし<br>・手順 3: `Stop`、`Idle` | SPEC-PROT-006<br>SPEC-PROT-008 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-CORE:end -->

### 5.2 コンポーネント統合テスト（IT）

各クレートの `tests/integration_*.rs` に置く。下の層から順に本物をつなぎ（ボトムアップ）、つなぎ目で値と呼び出しが正しく伝わることを確かめる。ケースは C 言語版と同じ。

#### 5.2.1 HAL 層の模擬インバータ ＋ 模擬モータ `03_hal_sim/tests/integration_hal_sim.rs`

HAL のトレイトを通して模擬モータ・仮想 PMSM を動かし、つなぎ間違いがないことを確かめる。

<!-- usdm:test-cases:rs:UT-HSIM:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:UT-HSIM:end -->

#### 5.2.2 Application 層 〜 模擬モータ `app_main/tests/integration_control.rs`

本物の Application 層・Middleware 層・HAL 層・模擬モータをつないで閉ループにし、V/f 制御・ベクトル制御・制御周期の割り込みの経路を確かめる。
期待値は、モータの式から求めた定常状態の値を使う。

<!-- usdm:test-cases:rs:IT-CTRL:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-CTRL-01 | `voltage_goes_down_and_current_comes_back`<br>V/f 制御の電圧が模擬モータに届き、流れた電流が Application 層に戻る | 1. 50 Hz の運転指令を出し、200 周期（2 s）進める | ・`Run` で 50 Hz・200 V<br>・Application 層の電流は 200 ÷ 20 = 10 A（誤差 0.01 A 以内） | SPEC-ARCH-001<br>SPEC-VF-004<br>SPEC-PROT-001 |
| IT-CTRL-02 | `overcurrent_stops_the_motor_and_can_recover`<br>負荷の急変で流れた過電流で止まり、模擬モータの電流も止まる | 1. 50 Hz で 200 周期運転し、負荷抵抗を 5 Ω にして 100 周期進める<br>2. 負荷抵抗を 20 Ω に戻し、リセットと 30 Hz の運転指令を出して 200 周期進める | ・手順 1: `Fault` で、遮断が届いて模擬モータの電流は減衰し 0.1 A 未満<br>・手順 2: `Run` で、電流は 4 × 30 ÷ 20 = 6 A（誤差 0.01 A 以内） | SPEC-PROT-003<br>SPEC-PROT-008<br>SPEC-PROT-011 |
| IT-CTRL-03 | `speed_and_current_settle_to_the_motor_equation`<br>ベクトル制御の閉ループで、速度と電流がモータの式の値に落ち着く | 1. 負荷 1 N·m で 30 Hz の運転指令を出し、2 s 進める | ・`Run` で、計測した速度は 30 Hz（誤差 0.05 Hz 以内）<br>・q 軸電流は (1 + 0.001 × 30π) ÷ 0.6 A、d 軸電流は 0 A（誤差 0.01 A 以内） | SPEC-VEC-009<br>SPEC-VEC-010<br>SPEC-VEC-013<br>SPEC-VEC-021 |
| IT-CTRL-04 | `stop_opens_the_motor_gate`<br>停止指令で減速し、STOP になると仮想 PMSM の電流が止まる | 1. 20 Hz で 1 s 運転し、停止指令を出して 0.5 s 進める | ・`Stop` で、三相の電流はどれも 0 A（ゲート遮断中は電流が流れない） | SPEC-VEC-014<br>SPEC-VEC-019 |
| IT-CTRL-05 | `timer_interrupt_drives_the_motor`<br>制御周期の割り込みから、模擬モータまで一続きに動く | 1. 25 Hz の運転指令を出し、割り込みを 200 回起こす<br>2. 停止指令を出し、割り込みを 100 回起こす | ・手順 1: `Run`・25 Hz・100 V で、電流は 100 ÷ 20 = 5 A（誤差 0.01 A 以内）<br>・手順 2: `Stop` で、模擬モータの電流は 0.1 A 未満 | SPEC-TASK-001<br>SPEC-ARCH-001 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-CTRL:end -->

#### 5.2.3 Application 層 ＋ 実機の HAL `03_hal_stm32/tests/integration_app.rs`

周辺回路だけを模擬に差し替え、Application 層から実機の HAL までをつなぐ。

<!-- usdm:test-cases:rs:IT-STM:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-STM-01 | `works_with_app_layer`<br>Application 層と組み合わせて、運転・過電流トリップ・遮断ができる | 1. `start(50.0)` の後、`tick` と `set_frequency` を 10 回行う<br>2. 電流を U = 16 A（しきい値 15 A）にして `tick` を `OC_TRIP_COUNT`（3）回行う | ・手順 1: `Run` になり、ゲートが有効で、線間電圧が出ている<br>・手順 2: `Fault` になり、ゲートが遮断され、線間電圧が 0 V になる | SPEC-HW-001<br>SPEC-HW-008 |
| IT-STM-02 | `hardware_trip_causes_fault_and_can_recover`<br>ハードウェアの遮断で Application 層が Fault になり、原因がなくなれば復帰できる | 前提: Application 層に注入し、50 Hz に向けて運転中（電流 0 A）<br>1. 遮断信号を入れて `tick` を 1 回行う<br>2. 遮断信号が続いたまま、`reset_fault`・`start`・`tick` を行う<br>3. 遮断信号を戻して `tick`・`reset_fault`・`start`・`tick` を行う | ・手順 1・2: `Fault`、ゲートは遮断のまま<br>・手順 3: `Run`、ゲートが有効 | SPEC-HW-016<br>SPEC-PROT-009 |
| IT-STM-03 | `hardware_failure_trips_app`<br>運転中に周辺回路が故障したら、Application 層が FAULT で止まる | 前提: Application 層に注入し、50 Hz の運転中<br>1. 電流計測・PWM（U・V・W 相のそれぞれ）・ゲートの遮断のどれか 1 つを故障させ、更新割り込みの処理と `tick` を行う（故障は電流を測れない＝過電流として Application 層に伝わるため、`tick` は `OC_TRIP_COUNT`（3）回行う）<br>2. PWM とゲートの故障では、故障が直ったことにして `reset_fault`・`start`・`tick`（`OC_TRIP_COUNT` 回）を行う | ・手順 1: `Fault` になり、HAL の実装はゲートを遮断する（遮断の操作ができないときは、線間電圧を 0 V にする）。PWM の故障では `tick` を待たずに遮断する<br>・手順 2: 再び `Fault` になり、その間もゲートを有効にしない（運転を再開しない） | SPEC-HW-014<br>SPEC-HW-017 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-STM:end -->

#### 5.2.4 指令 ＋ Application 層 ＋ 模擬モータ `app_main::command::integration_tests`

バイナリクレートの中の関数を使うので、`tests/` ではなく `src/command.rs` の中に置く。

<!-- usdm:test-cases:rs:IT-SCMD:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-SCMD-01 | `applies_commands_to_app_and_motor`<br>指令を制御ソフトとシミュレーションに反映する | 前提: 本物の Application 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（`sim_inv` と同じ構成）<br>1. run 50 を反映して 1 周期進める<br>2. load 1 を反映し、過電流になるまで周期を進める<br>3. reset を反映する<br>4. run 30 を反映して 20 周期進め、stop を反映してさらに 20 周期進める<br>5. quit を反映する | ・手順 1: Run<br>・手順 2: Fault（負荷抵抗が下がって電流が増えた）<br>・手順 3: Stop<br>・手順 4: stop の後、周波数が下がっている（運転指令が取り消された）<br>・手順 5: 状態は変わらない（終了は呼び出し側で行う） | SPEC-SIM-007 |
| IT-SCMD-02 | `applies_commands_to_vector_app_and_pmsm`<br>ベクトル制御では指令を `VectorApp` と仮想 PMSM に反映し、load は無視する | 前提: 本物の Application 層（`VectorApp`）に仮想 PMSM を DI でつなぐ（`sim_inv --control vector` と同じ構成）。比べるために、V/f 制御の Application 層と模擬モータ（20 Ω）も用意する<br>1. run 20、torque 1.5 をベクトル制御に反映して 1 周期進める<br>2. load 1 をベクトル制御に、torque 3 を V/f 制御に反映する<br>3. 仮想 PMSM に大きな電圧を直接加えて電流を 15 A より大きくし、1 周期進めてから reset を反映する<br>4. run 30、続けて stop、quit を反映する | ・手順 1: Run、仮想 PMSM の負荷トルク 1.5 N·m<br>・手順 2: 仮想 PMSM の負荷トルクは 1.5 N·m のまま、模擬モータの抵抗は 20 Ω のまま<br>・手順 3: Fault の後、Stop<br>・手順 4: 運転指令が取り消され、状態は Stop のまま | SPEC-SIM-007<br>SPEC-VEC-023 |
| IT-SCMD-03 | `rejects_load_that_diverges`<br>計算が発散する負荷抵抗は反映しない | 前提: 本物の Application 層に模擬モータ（20 Ω、0.5 H）をつなぐ<br>1. load 1000、load 50.1 を反映する<br>2. load 50 を反映する | ・手順 1: どちらも `false` で、抵抗は 20 Ω のまま<br>・手順 2: `true` で、抵抗は 50 Ω | SPEC-PARAM-005 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-SCMD:end -->

#### 5.2.5 設定値の指令 ＋ Application 層 ＋ 模擬モータ `app_main::debug::integration_tests`

<!-- usdm:test-cases:rs:IT-SDBG:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-SDBG-01 | `lists_parameters`<br>params で設定値の一覧を返す | 前提: 本物の Application 層に模擬モータ（20 Ω、0.5 H）をつなぐ（`sim_inv` と同じ構成）<br>1. params を実行する | ・7 つの設定値が 1 行ずつ出て、最後に "# end params"。負荷抵抗の最大は 50 Ω、インダクタンスの最小は 0.2 H | SPEC-PARAM-001 |
| IT-SDBG-02 | `set_reaches_app_and_motor`<br>set が制御ソフトと模擬モータの両方に届く | 1. `accel_rate_hz_s` を 80、`oc_trip_count` を 2、`motor_r_ohm` を 10、`motor_l_h` を 0.7 にする | ・返事は "# ok set <名前> <値> 1.23" で、制御ソフトと模擬モータの値も同じ | SPEC-PARAM-001<br>SPEC-PARAM-004 |
| IT-SDBG-03 | `rejects_with_reason`<br>受け付けない set は、理由を返して何も変えない | 1. 知らない名前・数でない値・範囲の外・整数でない値・値なし・余分な値・発散する組み合わせ・NaN を指定する<br>2. 運転を始め、`oc_threshold_a` 10 を指定する<br>3. params の後に余分な語を付ける | ・すべて "# error" で始まり、理由の言葉を含む。params の結果は、始めと同じ | SPEC-PARAM-002<br>SPEC-PARAM-003<br>SPEC-PARAM-005 |
| IT-SDBG-04 | `vector_control_parameters`<br>ベクトル制御の設定値を一覧で返し、制御ソフトと仮想 PMSM に届ける | 1. ベクトル制御で、params を実行する<br>2. 置き場所ごとに値を変え、仮想 PMSM と制御ソフトの値を読む<br>3. V/f 制御だけの設定値・範囲の外の値を指定する<br>4. 運転を始めてから、過電流しきい値を指定する | ・手順 1: 15 の設定値と "# end params"。モータの定数の範囲は、標準の値の 1/4〜4 倍<br>・手順 2: 指定した値になる。極対数は 2 のまま<br>・手順 3・4: 理由を返して断る | SPEC-PARAM-001<br>SPEC-PARAM-008<br>SPEC-PARAM-010 |
| IT-SDBG-05 | `vector_control_stays_finite_at_range_corners`<br>ベクトル制御の設定値が範囲の端のどの組み合わせでも、計算が発散しない | 1. 9 つの設定値を範囲の端にし、加減速レート 200 Hz/s で 100 Hz まで 0.3 s 運転する<br>2. 途中の 0.15 s で負荷トルク 10 N·m をかける | ・設定はすべて受け付けられる<br>・電流の大きさは、いつも有限で 30 A 以下（過電流は 15 A で見つけて止めるので、超えるのは判定の 3 回の間だけ） | SPEC-PARAM-010 |
| IT-SDBG-06 | `switches_control_only_when_stopped`<br>制御方式は STOP のときだけ切り替わり、それぞれの設定値は残る | 1. `v_per_hz` を 5 にし、`control_mode` に 2・0.5・nan を指定する<br>2. `control_mode` を 1 にし、`current_kp` を 8 にする<br>3. ベクトル制御で運転を始め、`control_mode` に 0 を指定する<br>4. 止めてから `control_mode` を 0 にし、もう一度 1 にする<br>5. V/f 制御を FAULT にし、`control_mode` に 1 を指定する | ・手順 1・3・5: 理由を返して断り、制御方式は変わらない<br>・手順 2・4: 新しい CSV のヘッダが出て切り替わり、`v_per_hz` は 5、`current_kp` は 8 のまま | SPEC-PARAM-013 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-SDBG:end -->

#### 5.2.6 変数の指令 ＋ Application 層 ＋ 模擬モータ `app_main::watch::integration_tests`

<!-- usdm:test-cases:rs:IT-SWCH:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-SWCH-01 | `lists_variables`<br>vars で変数の一覧を返す | 1. V/f 制御で vars を実行する<br>2. vars all、params、空の行を実行する | ・手順 1: 10 の信号が 1 行ずつ出て、"# max 32"、最後に "# end vars"<br>・手順 2: vars all は "# error vars"、params は変数の指令ではないので何もしない | SPEC-PARAM-006 |
| IT-SWCH-02 | `prints_selected_values_in_order`<br>選んだ変数の今の値を、選んだ順に出す | 1. 何も選ばずに出す<br>2. 10 すべてを選んで出す<br>3. 50 Hz で運転し、1 周期進めてから出す<br>4. しきい値を 1 A に下げて運転し直し、電流が 1 A を超えた周期で出す<br>5. watch off の後に出す<br>6. 負荷抵抗を 0.5 Ω に下げ、FAULT になってから状態・異常・ゲートを出す | ・手順 1・5: 何も出ない<br>・手順 2: 抵抗だけ 20、ほかは 0<br>・手順 3: 周波数 0.5、電圧 2、電流 0、目標 50、運転指令 1、判定 0 回、ゲート 1、抵抗 20、状態 1（RUN）、異常 0<br>・手順 4: 判定が続いた回数は 1<br>・手順 6: 状態 2（FAULT）、異常 1、ゲート 0 | SPEC-PARAM-006<br>SPEC-PARAM-007 |
| IT-SWCH-03 | `rejects_with_reason_and_keeps_selection`<br>受け付けない watch は、理由を返して選択を変えない | 1. `target_hz` を選ぶ<br>2. 知らない名前・名前の一部・空の名前・重複・名前なし・余分な語を指定する | ・すべて "# error watch" と理由が返り、選択は変わらない | SPEC-PARAM-007 |
| IT-SWCH-04 | `vector_control_variables`<br>ベクトル制御の変数の一覧と値 | 1. ベクトル制御で vars を実行する<br>2. 電圧の上限を 10 V、負荷トルクを 1 N·m にし、30 Hz の運転を始めて 0.2 s 進める<br>3. 31 の信号を 1 つずつ選んで出す<br>4. 31 の信号を 1 行で全部選んで出す | ・手順 1: 31 の信号と、"# max 32"、選べる間隔 10 ms・1 ms、最後に "# end vars"<br>・手順 3: どの値も、制御ソフトと仮想 PMSM から読んだ値と同じ（誤差 1e-4 以内）。電圧は上限に収めている。三相の電圧から求めた大きさは、制御ソフトの電圧ベクトルの大きさと同じ（誤差 1e-3 V 以内）<br>・手順 4: 手順 3 の値が、選んだ順に 1 行に並ぶ | SPEC-PARAM-009<br>SPEC-PARAM-011 |
| IT-SWCH-05 | `selects_period`<br>計測の間隔を選ぶ。V/f 制御では 1 ms を断る | 1. V/f 制御で、period 10・period 1 を実行する<br>2. ベクトル制御で、period 1、続けて period 5・period・period 10 を実行する | ・V/f 制御: 10 は受け付け、1 は断る。変数の行の時刻は小数点以下 2 桁<br>・ベクトル制御: 1 は受け付け、時刻は小数点以下 3 桁になる。5 と値なしは断り、3 桁のまま。10 で 2 桁に戻る | SPEC-PARAM-011 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-SWCH:end -->

#### 5.2.7 調整用のファームウェアの指令 ＋ Application 層 `crates/tune/tests/integration_tune.rs`

C 言語版と同じケースを確かめる。返事の期待値は、シミュレータの返事と同じ文にしてある。IT-TUNE-06 は Rust 版だけ（指令の見分け方。C 言語版では指令の解析が行う）。

<!-- usdm:test-cases:rs:IT-TUNE:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| IT-TUNE-01 | `lists_parameters_and_variables`<br>設定値と変数の一覧を返す | 1. params と vars を実行する | ・設定値 5 つと "# end params"、変数 19 と "# max 4" と "# end vars"。モータの定数はない | SPEC-FW-012<br>SPEC-FW-014 |
| IT-TUNE-02 | `set_replies_like_simulator`<br>set の返事が、シミュレータと同じ文になる | 1. STOP で、範囲の端・その外・小数・数でない値・知らない名前・値の数の違う指令を実行する<br>2. RUN にして、いつでも変えられる値と、STOP だけの値を変える | ・手順 1・2: シミュレータと同じ返事になり、断った値は反映されない | SPEC-FW-012<br>SPEC-FW-013 |
| IT-TUNE-03 | `protection_only_gets_stricter`<br>保護の値は、STOP のときだけ、安全な側にだけ変わる | 1. STOP で、しきい値を 16 A、次に 2 A にする<br>2. 50 Hz で運転して RUN にし、しきい値を 15 A に戻す指令を出す<br>3. FAULT になるまで、100 周期を上限に続ける | ・手順 1: 16 A は断り、2 A は受け付ける<br>・手順 2: 断り、しきい値は 2 A のまま<br>・手順 3: FAULT になる。そのときの電流は 2 A を超え、標準の 15 A より小さい | SPEC-FW-013 |
| IT-TUNE-04 | `selects_up_to_four_variables`<br>変数を 4 個まで選び、断ったときは前の選択を残す | 1. RUN にして、変数を 4 個選び、値の行を作る<br>2. 5 個・知らない名前・重複・名前なし・空白で区切った名前を指定する<br>3. watch off、period 10・1・値なしを実行する | ・手順 1: 選んだ順に値が並ぶ<br>・手順 2: 理由を返し、選択は変わらない<br>・手順 3: 選択が空になり、行を書かない。間隔は 10 だけ受け付ける | SPEC-FW-014 |
| IT-TUNE-05 | `row_is_always_numeric_and_short`<br>どの値も数として送り、1 行の長さが UART で送れる量に収まる | 1. 電流センサが読めない状態で制御周期の処理を 1 回行い、電流の行を作る<br>2. 変数を 4 個選び、時刻 99999.99 s の行の長さを、CSV の行（最大 48 文字）に足す | ・手順 1: 電流は 999.9990<br>・手順 2: 10 ms に送れる 115 文字より短い | SPEC-FW-014 |
| IT-TUNE-06 | `recognizes_only_tuning_commands`<br>この部品が扱う指令だけを見分ける | 1. 設定値と変数の指令、運転の指令、似た語、空の行を調べる | ・設定値と変数の指令だけが当てはまる | SPEC-FW-012 |
| IT-TUNE-07 | `sends_inverter_signals`<br>実機インバータの値と状態を、決まった単位で送る | 1. 運転中の値を用意し、足した 13 の変数を 4 個ずつ選んで、値の行を作る<br>2. 電流を計測できず FAULT になったときの値で、ゲート・状態・異常停止・W 相の電流の行を作る | ・手順 1: デューティ比は % に換算し、ほかはそのままの値になる<br>・手順 2: ゲートは 0、状態は 2、異常停止は 1、電流は -999.9990 | SPEC-FW-014 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:IT-TUNE:end -->

### 5.3 システムテスト（ST・VB）

`sim_inv` のテストは `app_main/tests/system_*.rs` に置く。

#### 5.3.1 標準シナリオ・ベクトル制御 `system_scenario.rs`・`system_vector.rs`

`app_main/tests/system_scenario.rs`（6 件）が `sim_inv` をオプションなしで起動し、出力を期待値 [standard-scenario.csv](../../../spec/expected/standard-scenario.csv) と文字列で比べる。期待値は C 言語版と Rust 版に共通で、USDM の仕様の式から `sim_inv` とは別に計算した値である。ST-01〜06 の区間を合わせると、全 251 行になる。

`app_main/tests/system_vector.rs`（3 件）は `sim_inv --control vector` を起動し、仮想 PMSM をベクトル制御で動かした CSV を、モータの式から求めた定常状態の値と状態遷移の時刻で確かめる（ST-07〜09。C 言語版の 5.3.1 節と同じケース）。

<!-- usdm:test-cases:rs:ST-0:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| ST-01 | `stops_before_run_command`<br>起動から運転指令の前までは STOP で出力しない | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・ヘッダは time_s,state,freq_hz,voltage_v,current_a<br>・0.00〜0.09 s の 10 行が期待値と一致する（0.00 s は STOP,0.00,0.00,0.000） | SPEC-CMD-001<br>SPEC-SIM-002<br>SPEC-SIM-003 |
| ST-02 | `accelerates_after_run_command`<br>0.10 s の運転指令で RUN になり V/f で加速する | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・0.10〜1.08 s の 99 行が期待値と一致する（0.10 s は RUN,0.50,2.00,0.000） | SPEC-CMD-002<br>SPEC-CMD-003<br>SPEC-VF-001<br>SPEC-VF-005<br>SPEC-SIM-001<br>SPEC-SIM-002 |
| ST-03 | `holds_target_and_settles`<br>50 Hz・200 V に到達し、電流が 10 A に収束する | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・1.09〜1.50 s の 42 行が期待値と一致する（1.09 s で RUN,50.00,200.00、1.50 s の電流は 10.000 A） | SPEC-VF-002<br>SPEC-VF-007<br>SPEC-SIM-001 |
| ST-04 | `keeps_running_until_overcurrent_persists`<br>負荷急変の後、15 A を超えても 2 周期までは RUN のまま | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・1.51〜1.53 s の 3 行が期待値と一致する（1.51 s は RUN,50.00,200.00,13.000、1.53 s は RUN,50.00,200.00,18.130） | SPEC-PROT-002<br>SPEC-PROT-011<br>SPEC-SIM-001<br>SPEC-SIM-002 |
| ST-05 | `trips_on_overcurrent`<br>15 A を超えた状態が 3 周期続いた周期のうちに FAULT になり出力を止める | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・1.54 s の行が期待値と一致する（FAULT,0.00,0.00,20.317） | SPEC-PROT-002<br>SPEC-PROT-003<br>SPEC-PROT-005<br>SPEC-PROT-011 |
| ST-06 | `holds_fault_while_current_decays`<br>FAULT を保ち、電流が 0.9 倍ずつ減って 2.50 s で終わる | 1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる | ・1.55〜2.50 s の 96 行が期待値と一致する（1.55 s は FAULT,0.00,0.00,18.285）<br>・行はヘッダ ＋ 251 行で終わる | SPEC-PROT-007<br>SPEC-SIM-001<br>SPEC-SIM-002 |
| ST-07 | `standard_scenario_accelerates`<br>ベクトル制御の標準シナリオで、速度の目標まで加速する | 1. `sim_inv --control vector` を実行する | ・ヘッダは time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a で、0.00〜2.50 s の 251 行<br>・0.09 s までは STOP で電圧 0 V、0.10 s から RUN<br>・速度の目標は 50 Hz/s で上がり、1.10 s で 50.00 Hz<br>・1.10 s の速度は 50 Hz の 1% 以内（加速に遅れずに追従する）<br>・すべての行で d 軸電流の絶対値は 0.005 A 以下、電流の大きさは q 軸電流の上限 10 A 以下 | SPEC-VEC-015<br>SPEC-VEC-017<br>SPEC-VEC-009<br>SPEC-VEC-012 |
| ST-08 | `recovers_speed_after_load_step`<br>負荷をかけると速度が一度下がり、定常の速度・電流がモータの式の値に戻る | 1. `sim_inv --control vector` を実行する（1.5 s で負荷 1 N·m） | ・1.5〜2.0 s の速度の最小は 49.0 Hz 未満（負荷が効いている）<br>・2.50 s の速度 = 50 Hz（誤差 0.05 Hz 以内）<br>・2.50 s の q 軸電流 = (1 + B × 50π) ÷ 0.6 ≒ 1.9285 A（誤差 0.002 A 以内）、d 軸電流 = 0 A（誤差 0.002 A 以内）<br>・2.50 s の電圧 = √((ω_e L iq)² + (R iq + ω_e × 0.2)²) ≒ 63.87 V（誤差 0.05 V 以内。ω_e = 100π rad/s） | SPEC-VEC-021<br>SPEC-VEC-013<br>SPEC-VEC-020<br>SPEC-VEC-023 |
| ST-09 | `stops_and_restarts_with_commands`<br>停止指令で減速して STOP になり、負荷で止まった後に再び運転できる | 1. `sim_inv --control vector --commands scenarios/vector-torque-stop.txt --duration 4` を実行する（0.10 s run 30、1.00 s torque 2、1.60 s stop、2.50 s torque 0、2.60 s run 20、3.50 s quit） | ・1.60 s の速度 = 30 Hz（誤差 0.2 Hz 以内）、q 軸電流 = 負荷 2 N·m の定常値（誤差 0.02 A 以内）<br>・速度の目標が 0 Hz に達した 2.20 s に STOP になり、2.21 s 以降は電流 0 A・電圧 0 V<br>・2.50 s の速度の絶対値は 0.05 Hz 以下（負荷で止まり、逆向きには回らない）<br>・2.60 s から RUN、3.40 s の速度 = 20 Hz（誤差 0.2 Hz 以内）。quit で 3.49 s の行（350 行）で終わる | SPEC-VEC-014<br>SPEC-VEC-019<br>SPEC-VEC-023<br>SPEC-CMD-006 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:ST-0:end -->

C 言語版と Rust 版の一致は、CI の `rust` ジョブで確かめる。

| ID | 対象 | 期待結果 | 仕様 |
|---|---|---|---|
| ST-10 | V/f 制御: 標準シナリオの全 251 行と、指令ファイル `scenarios/overload-recovery.txt` | C 言語版 `sim_inv` の CSV と `git diff --no-index --exit-code` で差分 0（`just parity`） | SPEC-SIM-003, SPEC-SIM-004, SPEC-SIM-008 |
| ST-11 | ベクトル制御: `--control vector` の標準シナリオと、指令ファイル `scenarios/vector-torque-stop.txt` | C 言語版 `sim_inv` の CSV と差分 0（`just parity`）。ベクトル制御は f32 で計算し、C 言語版の float と同じ順序で演算する | SPEC-VEC-022 |

```mermaid
sequenceDiagram
    autonumber
    participant J as just parity
    participant CM as CMake（C 言語版）
    participant C as sim_inv（C）
    participant R as sim_inv（Rust）
    participant G as git diff --no-index
    J->>CM: configure ＋ build（target/c-parity）
    J->>R: cargo run > target/sim_rs.csv
    J->>C: 実行 > target/sim_c.csv
    J->>G: sim_c.csv と sim_rs.csv を比較
    G-->>J: 差分 0 → "parity OK" / 差分あり → 失敗
```

#### 5.3.2 実時間モードと指令 `app_main/tests/system_realtime.rs`

実時間モードで起動した `sim_inv` を別プロセスとして起動し、標準出力の行が届いた時刻を測る（波形表示ツールと同じつなぎ方）。標準入力に指令を書き込むテストと、指令ファイルのテストもここに置く。遅れの許容は、波形表示ツールの表示遅れの上限（0.1 s、SPEC-TOOL-002）に合わせる。

<!-- usdm:test-cases:rs:ST-RT:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| ST-RT-01 | `lines_arrive_every_control_period`<br>実時間モードは 10 ms ごとに 1 行ずつ遅れなく届く | 1. `sim_inv --realtime --duration 0.5` を起動し、全行と到着時刻を記録する | ・ヘッダ 1 行 ＋ データ 51 行（0.00〜0.50 s）<br>・k 番目のデータ行は、最初のデータ行から k × 10 ms の 0.01 s 前〜0.1 s 後に届く<br>・最後の行は最初の行から 0.45 s 以上後に届く（一気に出していない） | SPEC-SIM-005<br>SPEC-SIM-006 |
| ST-RT-02 | `realtime_values_match_batch_output`<br>実時間モードでも値はオプションなしの出力と同じ | 1. `sim_inv`（オプションなし）を起動して全行を記録する<br>2. `sim_inv --realtime --duration 0.3` を起動して全行を記録する | ・手順 1 はヘッダ ＋ 251 行<br>・手順 2 の 32 行（ヘッダ ＋ 0.00〜0.30 s）が、手順 1 の先頭 32 行と一致する | SPEC-SIM-005 |
| ST-RT-03 | `invalid_option_prints_nothing_to_stdout`<br>不正なオプションでは何も出力せずに終了する | 1. `sim_inv --duration 1`（`--realtime` なし）を起動する | ・標準出力に 1 行も出ない（理由と使い方は標準エラーに出る） | SPEC-SIM-006 |
| ST-RT-04 | `stdin_commands_are_applied_next_period`<br>実時間モードで標準入力の指令を反映し、形式の違う指令は理由を出して無視する | 1. `sim_inv --realtime --manual --duration 3` を起動する<br>2. 標準入力に "run 30" と "bogus 1" を書く<br>3. 0.5 s 待って "quit" を書き、終了を待つ | ・最初の RUN の行は 0.2 s 以内（指令は次の制御周期で反映する）<br>・RUN の間、周波数は増え続ける<br>・quit で 3 s より前に終わる（最後の行は 2 s より前）<br>・標準エラーに "bogus" を含む理由が出る | SPEC-SIM-007 |
| ST-RT-05 | `standard_commands_file_matches_built_in_scenario`<br>標準シナリオの指令ファイルで、オプションなしと同じ CSV を出す | 1. `sim_inv`（オプションなし）を起動する<br>2. 標準シナリオの指令ファイルを書き、`sim_inv --commands <ファイル>` を起動する | ・2 つの出力が全行一致する（ヘッダ ＋ 251 行） | SPEC-SIM-008 |
| ST-RT-06 | `overload_recovery_commands_file`<br>指令ファイルで過電流から復帰して再運転できる | 1. 過電流から復帰する指令ファイルを書き、`sim_inv --commands <ファイル> --duration 5` を起動する | ・状態は STOP → RUN → FAULT → STOP → RUN → STOP の順に変わる<br>・2.00 s の行は STOP（reset を周期の始めに反映）、2.10 s の行は RUN<br>・4.00 s の quit で終わる（最後の行は 3.99 s、ヘッダ ＋ 400 行） | SPEC-SIM-007<br>SPEC-SIM-008 |
| ST-RT-07 | `accel_rate_changes_while_running`<br>運転中に加減速レートを変えると、加速の傾きが変わる | 1. `sim_inv --commands scenarios/tune-accel.txt --duration 0.5` を起動する（0.10 s に run 50、0.20 s にしきい値 10 A、0.30 s に加減速 100 Hz/s） | ・0.29 s の周波数は 10 Hz（50 Hz/s × 0.2 s）、0.39 s は 20 Hz（さらに 100 Hz/s × 0.1 s）<br>・0.20 s の行の前に `# error set oc_threshold_a`、0.30 s の行の前に `# ok set accel_rate_hz_s 100 0.30` | SPEC-PARAM-001<br>SPEC-PARAM-003 |
| ST-RT-08 | `watched_variables_follow_csv_rows`<br>選んだ変数を、CSV の行の次に出す | 1. `sim_inv --commands scenarios/watch-vars.txt --duration 0.5` を起動する（0.05 s に watch `freq_hz,target_hz,run_cmd`、0.10 s に run 50、0.40 s に watch off） | ・"@" の行は 0.05〜0.39 s の 35 行だけで、どれも同じ時刻の CSV の行の次にある<br>・出力周波数は CSV と同じ（小数点以下 2 桁まで）。目標周波数と運転指令は 0.10 s から 50 と 1 | SPEC-PARAM-007 |
| ST-RT-09 | `vector_variables_every_millisecond`<br>ベクトル制御で、変数を 1 ms ごとに出す | 1. `sim_inv --control vector --commands scenarios/watch-vector.txt --duration 0.5` を起動する（0.05 s に period 1 と watch `iq_a,speed_hz,load_nm`、0.10 s に run 30、0.30 s に set `load_nm` 2、0.40 s に period 10） | ・"@" の行は、0.050〜0.399 s は 1 ms ごとに 350 行、0.40〜0.50 s は 10 ms ごとに 11 行<br>・CSV の行の次の "@" の行は、同じ時刻の q 軸電流・回転速度と一致する<br>・負荷トルクは 0.300 s から 2 N·m | SPEC-PARAM-009<br>SPEC-PARAM-011 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:ST-RT:end -->

#### 5.3.3 仮想評価ボード `tools/virtual-board`

実機に書き込むのと同じファームウェア（`nucleo_g474re`）を動かし、UART の指令で操作する（`just stm32` の後、`tools/virtual-board` で `just test-rs`）。
C 言語版と同じテストで、内容は [C 言語版のテスト設計書](../../../embedded-inverter-blueprint-c/docs/design/test-design.md) 5.3.3 節にある。
調整用のファームウェア（`nucleo_g474re_tune`）は、VB-16 を除く 15 件と TN-01〜05・10 で確かめる（`just test-rs-tune`）。TN-06〜09 は ASP3 を使う C 言語版だけのテストである。

### 5.4 システム統合テスト（SIT）

波形表示ツールは、`sim_inv` ともファームウェアとも別のプログラムで、標準入出力・CSV ファイル・UART だけでつながる。テストコードは [test_system_integration.py](../../../tools/waveform-viewer/tests/test_system_integration.py) にあり、C 言語版と Rust 版のそれぞれを相手に実行する。

- SIT-TOOL-01〜03・06〜08: `sim_inv` とつなぐ。CI の `tool` ジョブ（Linux）で実行する
- SIT-TOOL-04・05: 仮想評価ボードで動くファームウェア（調整用でないもの）の UART とつなぐ
- SIT-TOOL-09: 調整用のファームウェアとつなぐ
- SIT-TOOL-10: ASP3 を使う調整用のファームウェア（C 言語版だけ）とつなぐ
- SIT-TOOL-11〜14: 仮想モータの負荷・外乱・故障を変える。調整用でも、そうでなくてもよい
- SIT-TOOL-04・05・09〜14 は、CI の `stm32` ジョブ（C 言語版）と `rust` ジョブ（Rust 版）で実行する
- 相手が用意されていなければ飛ばす。CI では環境変数 `SIT_REQUIRED` を設定し、飛ばさずに失敗にする

<!-- usdm:test-cases:tool:SIT:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| SIT-TOOL-01 | `test_reads_built_sim_inv_in_realtime`<br>ビルド済みの sim_inv を実時間モードで起動して読む | 1. sim_inv --realtime --duration 0.2 を ProcessSource で起動し、lines() を最後まで回す | ・ヘッダ 1 行 ＋ 21 行（0.00〜0.20 s）<br>・最後の行は "0.20," で始まる<br>・読み終えるまでに 0.15 s 以上かかる（実時間で届いている） | SPEC-TOOL-006 |
| SIT-TOOL-02 | `test_controls_built_sim_inv`<br>ビルド済みの sim_inv を操作パネルの指令で動かす | 1. sim_inv --realtime --manual --duration 0 で取得を始める<br>2. run 50 を送り、RUN になるまで待つ<br>3. load 1 を送り、FAULT になるまで待つ<br>4. 電流が 1 A 未満に下がるまで待ち（下がる前のリセットは再び過電流で FAULT になる）、reset を送って STOP になるまで待つ<br>5. quit を送り、取得が終わるまで待つ | ・手順 2〜4: それぞれ 3 s 以内にその状態の行が届く<br>・手順 5: 3 s 以内に取得元が終わり、異常はない | SPEC-TOOL-009<br>SPEC-TOOL-010 |
| SIT-TOOL-03 | `test_round_trips_built_sim_inv_output`<br>ビルド済みの sim_inv の出力を読み込み、そのまま保存し直す | 1. sim_inv を一括モードで実行し、標準出力を CSV ファイルにする<br>2. そのファイルを一括で再生し、バッファ全体を保存する | ・251 件すべてを変換し、捨てた行はない<br>・保存した CSV は sim_inv の出力と 1 バイトも変わらない | SPEC-TOOL-011 |
| SIT-TOOL-04 | `test_observes_and_controls_firmware`<br>評価ボードの UART につなぎ、運転・過負荷・異常リセット・停止を観測して操作する | 前提: 仮想評価ボードが実時間で動いている<br>1. つないで、STOP の行が届くまで待つ<br>2. run 20 を送り、20 Hz の RUN になるまで待つ<br>3. モータの軸を固定し、run 50 を送って FAULT になるまで待つ<br>4. 軸の固定を外し、reset を送って STOP、run 10 を送って RUN になるまで待つ<br>5. stop を送り、STOP になるまで待つ | ・手順 1〜5: それぞれの状態の行が届く（計算機が遅いことがあるので 30 s まで待つ）<br>・届いた時刻は増え続け、間隔はすべて制御周期の 0.01 s（行が欠けていない） | SPEC-TOOL-006<br>SPEC-TOOL-009 |
| SIT-TOOL-05 | `test_keeps_receiving_after_firmware_rejects_command`<br>評価ボードが指令を断っても、波形の受信を続ける | 1. STOP の行が届いたら load 5 を送り、捨てた行が増えるまで待つ<br>2. その後に届いた行を調べる | ・手順 1: 理由の行を、変換できない行として数える<br>・手順 2: 受信は続き、状態は STOP のまま | SPEC-TOOL-006<br>SPEC-TOOL-007 |
| SIT-TOOL-06 | `test_changes_parameters_of_built_sim_inv`<br>ビルド済みの sim_inv の設定値を、運転中に変える | 1. 取得を始めて params を送り、一覧が届くまで待つ<br>2. run 50 で RUN になるまで待ち、V/f 比を 3 に、過電流しきい値を 10 に変える指令を送る<br>3. 周波数が 50 Hz になるまで待つ | ・手順 1: 8 つの設定値が届き、範囲は最小 ≦ 今の値 ≦ 最大<br>・手順 2: V/f 比は成功、過電流しきい値は STOP のときだけという理由で断られる<br>・手順 3: 電圧は 150 V（3 V/Hz × 50 Hz）。捨てた行はない | SPEC-TOOL-015<br>SPEC-TOOL-016<br>SPEC-TOOL-017 |
| SIT-TOOL-07 | `test_watches_variables_of_built_sim_inv`<br>ビルド済みの sim_inv の変数を選んで受け取る | 1. 取得を始めて vars を送り、一覧が届くまで待つ<br>2. 一覧の 10 すべてを選び、run 50 で 20 Hz を超えるまで待つ | ・手順 1: 10 の信号が、種類と一緒に届く<br>・手順 2: 同じ時刻の出力周波数・電圧・電流は、波形の行の値と一致する。目標周波数は 50 Hz になる。捨てた行はない | SPEC-TOOL-018<br>SPEC-TOOL-019 |
| SIT-TOOL-08 | `test_tunes_vector_control_of_built_sim_inv`<br>ビルド済みの sim_inv のベクトル制御を、1 ms ごとに計測しながら調整する | 1. --control vector で取得を始め、変数と設定値の一覧が届くまで待つ<br>2. 間隔を 1 ms にして iq_a・iq_ref_a・load_nm を選び、run 20 で 20 Hz になるまで待つ<br>3. 負荷トルクを 2 N·m に変え、0.3 s 待つ | ・手順 1: 31 の信号、16 の設定値、間隔 10 ms と 1 ms<br>・手順 2: 値の行は 1 ms ごとに抜けなく届く<br>・手順 3: q 軸電流が、2 N·m に必要な 3.3 A（2 ÷ (1.5 × 極対数 2 × 0.2 Wb)）以上に増える。捨てた行はない | SPEC-TOOL-018<br>SPEC-TOOL-021 |
| SIT-TOOL-09 | `test_tunes_on_board`<br>評価ボードの変数を選び、設定値を変えて、波形で確かめる | 前提: 調整用のファームウェア（nucleo_g474re_tune か nucleo_g474re_asp3_tune）が実時間で動いている<br>1. STOP の行が届いたら、変数と設定値の一覧を頼み、届くまで待つ<br>2. current_a・target_hz・run_cmd・oc_count を選び、過電流しきい値を 12 A、加減速レートを 100 Hz/s にする<br>3. run 50 で 50 Hz になるまで待ち、過電流しきい値を 15 A に戻す指令を送る<br>4. 軸を固定し、FAULT になるまで待つ | ・手順 1: ディジタル信号・アナログ信号・変数の 19（選べるのは 4 個まで）と 5 つの設定値<br>・手順 2: どちらも受け付けられ、変更の記録が 2 つ残る<br>・手順 3: 加速の傾きは 100 Hz/s。しきい値は STOP のときだけという理由で断られ、12 A のまま<br>・手順 4: 過電流の判定が続いた回数が増える（ASP3 を使う版は、10 ms の間に遮断まで進むので調べない）。波形の行は 0.01 s ごとに抜けなく届き、捨てた行はない | SPEC-TOOL-022 |
| SIT-TOOL-10 | `test_receives_capture_on_board`<br>FAULT の前後の電流を、評価ボードから 1 ms ごとに受け取る | 前提: ASP3 を使う調整用のファームウェア（nucleo_g474re_asp3_tune）が実時間で動いている。ほかの版では飛ばす<br>1. 変数の一覧を頼み、記録ができる接続先と分かったら、記録を始める<br>2. run 50 で 50 Hz になったら、負荷トルクを 20 N·m にして、FAULT の記録が届くまで待つ | ・記録は 500 行で、1 ms ごとに並び、0.01 s ごとの電流は波形の行と同じ<br>・FAULT の前の 4 行は、しきい値 15 A を超え、判定の回数が 1〜4<br>・波形の行は 0.01 s ごとに抜けなく届き、捨てた行はない | SPEC-TOOL-023 |
| SIT-TOOL-11 | `test_changes_load_with_firmware_on_board`<br>仮想モータの負荷トルクを変え、波形で確かめる | 前提: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）<br>1. 負荷トルクの値を頼む。run 50 で 50 Hz になるまで待つ<br>2. 負荷トルクを 5 N·m にする<br>3. 範囲の外（-0.1・30.1）、数でない値（NaN・5x）、知らない名前、知らない指令、長すぎる行を送る<br>4. 30 N·m にして、FAULT になるまで待つ<br>5. 評価ボードをリセットし、負荷トルクの値を頼む | ・手順 1: 0 N·m、範囲は 0〜30 N·m<br>・手順 2: 受け付けた時刻は波形の時刻と 0.1 s 以内で合い、電流の最大が 1 A より大きく増える。RUN のまま<br>・手順 3: すべて断り、5 N·m のまま<br>・手順 4: 過電流の保護が働いて FAULT になる<br>・手順 5: 0 N·m に戻る | SPEC-TOOL-025<br>SPEC-TOOL-026 |
| SIT-TOOL-12 | `test_disturbs_motor_with_firmware_on_board`<br>ノイズ・センサのずれ・直流電圧を、決めた時間だけ変える | 前提: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）<br>1. 停止中に、ノイズ 3 A を 0.5 s、センサのずれ -4 A を 0.5 s の順に起こす<br>2. 範囲の外の値（20.1 A・-20.1 A・401 V・故障の 0.5 と 2）と時間（0・61・x）を送る<br>3. 50 Hz で運転し、直流電圧を 160 V に 1 s だけ下げる<br>4. 停止し、直流電圧を 300 V に変えてから、センサのずれ 16 A を 0.5 s 起こし、評価ボードをリセットする | ・手順 1: ノイズの間の電流は毎回変わり、6 A 以下（W 相は U 相と V 相から計算するので、最大 2 倍）。ずれの間は 4 A。どちらも 0.5 s（1 ms 以内）で元に戻り、電流は 0 A になる<br>・手順 2: すべて断り、値は変わらない<br>・手順 3: 運転を続けたまま、1 s で 320 V に戻る<br>・手順 4: FAULT になる。リセットすると直流電圧は 320 V、ずれは 0 A に戻る | SPEC-TOOL-026<br>SPEC-TOOL-027<br>SPEC-TOOL-028<br>SPEC-TOOL-035 |
| SIT-TOOL-13 | `test_runs_scenarios_with_firmware_on_board`<br>例のシナリオを、仮想評価ボードで実行する | 前提: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）<br>1. 外乱の例（disturbance.mmd）を実行する<br>2. 過負荷の例（overload.mmd）の、負荷 20 N·m を 6 N·m に書き換えて実行する<br>3. 停止したら、過負荷の例をそのまま実行する<br>4. 異常リセットし、起動して止めるテンプレート（start_stop.mmd）と、負荷トルクを段階的に上げるテンプレート（board_load_ramp_trip.mmd）を実行する | ・手順 1: 合格。ノイズ・センサのずれ・電圧の低下が 1 回ずつ起き、元に戻る<br>・手順 2: 止まらないので不合格<br>・手順 3: 合格。負荷を変えた時刻と段階に入った時刻の差は 0.1 s 以内<br>・手順 4: 合格<br>・どれも、終わった後の条件は起動したときの値に戻る | SPEC-TOOL-030<br>SPEC-TOOL-031<br>SPEC-TOOL-051 |
| SIT-TOOL-14 | `test_injects_faults_with_firmware_on_board`<br>故障の例のシナリオを、仮想評価ボードで実行する | 前提: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）<br>1. 短絡の例（short_circuit.mmd）を実行する<br>2. 停止したら、電流を測れない故障の例（sensor_failure.mmd）を実行する<br>3. 異常リセットし、遮断信号の配線を外す | ・手順 1・2: 合格。故障は 1 回ずつ起き、0 に戻る<br>・手順 3: FAULT になる。配線を戻して異常リセットすると STOP になる | SPEC-TOOL-030<br>SPEC-TOOL-035 |
| SIT-TOOL-15 | `test_watches_all_signals_of_built_sim_inv`<br>ビルド済みの sim_inv の、すべての信号を 1 ms ごとに同時に受け取る | 1. --control vector で取得を始め、一覧が届くまで待つ<br>2. 間隔を 1 ms にしてすべての信号を選び、run 20 で 20 Hz になるまで待つ | ・手順 2: 値の行は 1 ms ごとに抜けなく届く<br>・三相の電流の和と電圧の和は 0（誤差 0.001 以内）。三相の電流から求めた大きさは、電流ベクトルの大きさと同じ（誤差 0.001 A 以内）<br>・ゲート・運転指令は 1、異常停止は 0。機械角は 0〜2π の中で変わる<br>・電気角は 0〜2π の中で変わり、機械角の 2 倍（極対数）より、制御周期 1 回分（20 Hz で 0.013 rad）だけ遅れる（誤差 0.005 rad 以内） | SPEC-TOOL-018<br>SPEC-TOOL-019 |
| SIT-TOOL-16 | `test_diagram_signals_exist_in_built_sim_inv`<br>制御ブロック図の信号が、ビルド済みの sim_inv の一覧と一致する | 1. それぞれの制御方式で起動し、一覧が届くまで待って、図を選ぶ | ・制御方式に合う図が選ばれ、図の信号はすべて一覧にある | SPEC-TOOL-041 |
| SIT-TOOL-17 | `test_runs_templates_with_sim_inv`<br>シミュレータ用のテンプレートを、すべて実行する | 1. V/f 制御用とベクトル制御用のテンプレートを、それぞれ別の sim_inv で、同時に実行する | ・すべて合格。設定値は、始める前の値に戻る<br>・負荷を段階的に上げるテンプレートは、最後の負荷で FAULT になる<br>・揺れながら収まるステップ応答は、回転速度の最大が 1.5 Hz を超え、最後の 0.5 s は 1 Hz から 0.1 Hz 以内 | SPEC-TOOL-050<br>SPEC-TOOL-051 |
| SIT-TOOL-18 | `test_switches_control_of_built_sim_inv`<br>ビルド済みの sim_inv の制御方式を、起動したまま切り替える | 1. V/f 制御で起動し、一覧が届いたらベクトル制御に切り替え、ベクトル制御の図に変わるまで待つ<br>2. q 軸電流の目標を選んで 10 Hz で運転し、値が届いたら、運転中に V/f 制御に切り替える<br>3. 止めてから V/f 制御に切り替え、V/f 制御の図に変わるまで待つ | ・手順 1・3: 切り替わる（テンプレートを選ぶための、接続先の種類も変わる）。手順 2: 切り替えは断られる<br>・波形の時刻は戻らず、捨てた行は、止めた瞬間に切れた 1 行まで | SPEC-TOOL-042 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:tool:SIT:end -->

### 5.5 受け入れテスト（AT）

`app_main/tests/acceptance.rs` に置く。 操作の手順は [spec/acceptance/](../../../spec/acceptance/) にあり、C 言語版と Rust 版に共通である。仕様の境界値ではなく、要求（REQ）の目的が果たされているかを、操作者に見えるもの（状態・周波数・電圧・電流の記録）だけで判定する。
波形表示ツールを使う開発者の受け入れテスト（AT-TOOL-01）は、[ツールの README](../../../tools/waveform-viewer/README.md) にある。

<!-- usdm:test-cases:rs:AT:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 確かめる要求・仕様 |
|---|---|---|---|---|
| AT-01 | `operator_starts_changes_speed_and_stops`<br>操作者が装置を起動し、速度を変え、止められる | 前提: 装置は止まっている<br>1. 30 Hz で運転し、途中で 50 Hz に上げ、最後に停止を指令する | ・状態は STOP → RUN → STOP の順に変わり、0.10 s の指令と同じ周期に運転を始める<br>・速度を変える前は 30 Hz、停止の前は 50 Hz で運転している<br>・周波数は 1 行（10 ms）に 0.5 Hz を超えて変わらず、運転中の電圧は周波数の 4 倍<br>・最後は止まっていて、0 Hz・0 V、電流は 0.1 A 未満 | REQ-CMD-01<br>REQ-VF-01<br>REQ-VF-02<br>SPEC-CMD-002<br>SPEC-CMD-005<br>SPEC-CMD-006<br>SPEC-VF-001<br>SPEC-VF-005<br>SPEC-VF-006 |
| AT-02 | `overload_stops_until_the_operator_resets`<br>過負荷で自動的に止まり、操作者が解除するまで動き出さない | 前提: 50 Hz で運転している<br>1. 負荷を重くし、止まった後、解除せずに運転を指令する<br>2. 負荷を戻して異常を解除し、運転を指令する | ・状態は STOP → RUN → FAULT → STOP → RUN の順に変わる<br>・電流が初めて 15 A を超えた行から 3 行目までに FAULT になる<br>・解除するまでの行はすべて FAULT・0 V（運転の指令では動き出さない）<br>・解除だけでは動き出さず、運転を指令してから 30 Hz まで運転できる | REQ-PROT-01<br>REQ-PROT-02<br>SPEC-PROT-003<br>SPEC-PROT-005<br>SPEC-PROT-006<br>SPEC-PROT-007<br>SPEC-PROT-008<br>SPEC-PROT-011 |
| AT-03 | `momentary_overcurrent_does_not_stop_the_machine`<br>一瞬の過電流では止まらず、運転を続ける | 前提: 50 Hz で運転している<br>1. 負荷を 2 周期（20 ms）だけ重くして戻す | ・電流は一度 15 A を超えるが、状態は RUN のまま<br>・最後は元の電流 10 A に戻る（誤差 0.05 A 以内） | REQ-PROT-03<br>SPEC-PROT-011<br>SPEC-PROT-012 |
| AT-04 | `vector_control_holds_speed_under_load`<br>ベクトル制御では、負荷が増えても速度を保てる | 前提: 40 Hz・負荷なしで運転している<br>1. 負荷トルクを 2 N·m にする | ・止まらずに運転を続ける<br>・負荷が増えた直後は速度が 1 % を超えて下がるが、0.8 s 後からは 40 Hz の 1 % 以内に戻る | REQ-VEC-03<br>SPEC-VEC-013<br>SPEC-VEC-023 |
| AT-05 | `same_operation_works_for_both_control_modes`<br>どちらの制御方式を選んでも、同じ操作で運転・停止できる | 1. 同じ操作手順を --control vf と --control vector で動かす | ・どちらも STOP → RUN → STOP の順に変わり、状態が変わる時刻の差は 1 行（10 ms）以内 | REQ-VEC-04<br>REQ-CMD-01<br>SPEC-VEC-012<br>SPEC-VEC-014<br>SPEC-VEC-015 |
| AT-06 | `record_tells_what_happened_and_when`<br>運転の記録から、いつ何が起きたかが分かる | 1. 標準シナリオ（運転 → 負荷の急変 → 異常停止）を動かし、記録を読む | ・見出しに、時刻・状態・周波数・電圧・電流の名前と単位がある<br>・10 ms ごとの記録が欠けずに並び、状態は STOP・RUN・FAULT の文字で読める<br>・異常停止の前の行に、しきい値 15 A を超えた電流が残っている | REQ-CMD-02<br>SPEC-CMD-007<br>SPEC-CMD-008<br>SPEC-SIM-003 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:AT:end -->

### 5.6 静的な検査（SA。テストレベルではない）

プログラムの振る舞いではなく、ソースとビルドを検査する。

| ID | 名前 | 手順 | 期待結果 | 仕様 |
|---|---|---|---|---|
| SA-01 | `just nostd`（CI） | `cargo build -p inv_app -p inv_middleware -p inv_hal -p inv_library -p inv_command -p inv_tune --target thumbv7em-none-eabihf` | ビルドが成功する（`std` に依存していない） | SPEC-ARCH-003 |
| SA-02a | 宣言していないクレートの `use`（Cargo の仕組み） | `inv_app` に `use inv_hal::HalInverter;` を追加して `cargo check`（手動の確認手順） | `error[E0432]: unresolved import` | SPEC-ARCH-002 |
| SA-02b | `tests/static_architecture.rs`（SA-ARCH-01〜03、`just test`） | 全クレートの `Cargo.toml` の `[dependencies]` を調べる（下の表） | アーキテクチャ設計書 4 章の図にない依存が 0 件 | SPEC-ARCH-002 |
| SA-03 | unsafe の禁止 | workspace lint の `unsafe_code = "forbid"` | `unsafe` ブロックを書くとコンパイルエラーになる（`inv_hal_nucleo_g474re` と `inv_firmware` を除く） | SPEC-ARCH-002 |
| SA-04 | `just stm32`（CI） | `inv_app` と HAL 層の実機の実装を、NUCLEO-G474RE のファームウェア（`crates/firmware`）に組み立て、`thumbv7em-none-eabihf` 向けにリンクする | clippy の警告 0 でリンクが成功する | SPEC-HW-001 |

全クレートの `Cargo.toml` を読み、層の依存が決めた向きだけであることを確かめる。

<!-- usdm:test-cases:rs:SA-ARCH:start -->
| ID | テスト名 | 前提・手順 | 期待値 | 検証する仕様 |
|---|---|---|---|---|
| SA-ARCH-01 | `crate_dependencies_follow_the_component_diagram`<br>クレートどうしの依存は、コンポーネント図の矢印だけにする | 1. `crates/` の全クレートの `Cargo.toml` から、`path` で指定した依存を読む | ・どのクレートも、フォルダ名から層が決まる<br>・依存先の層が、依存元の層から使ってよい層に入っている<br>・6 つの層（main・Application・Middleware・HAL の実装・Hardware・Library）のクレートがすべてある | SPEC-ARCH-002 |
| SA-ARCH-02 | `only_hardware_layer_uses_register_crates`<br>マイコンのレジスタと CPU の周辺回路のクレートは、Hardware 層だけが使う | 1. `crates/` の全クレートの `Cargo.toml` から、`stm32g4xx-hal` と `cortex-m` への依存を探す | ・依存しているのは Hardware 層のクレートだけ（起動処理の `cortex-m-rt` は main が使ってよい） | SPEC-ARCH-002 |
| SA-ARCH-03 | `only_tuning_firmware_uses_tuning_commands`<br>設定値を変える指令の部品は、調整用のファームウェアだけが使う | 1. `crates/` の全クレートの `Cargo.toml` から、`inv_tune` への依存を探す | ・依存しているのは `firmware_tune` だけ | SPEC-FW-015 |

この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。
<!-- usdm:test-cases:rs:SA-ARCH:end -->

このほかに、`cargo fmt --all -- --check` と `cargo clippy --workspace --all-targets -- -D warnings`、workspace lint（`unsafe_code = "forbid"`。`inv_hal_nucleo_g474re` と `inv_firmware` だけは、理由を書いた unsafe を許す。`missing_docs = "warn"`）で検査する（`just fmt-check` / `just lint`）。

## 6. 合格基準

件数は 2.1 節の表（テストコードから自動で数える）、最新の結果は [CI の結果](https://github.com/aztechaz357/embedded-dx-starter/actions/workflows/ci.yml?query=branch%3Amain) にある。数字を書き写すと古くなるので、ここには書かない。

| 項目 | 基準 | 現状 |
|---|---|---|
| テスト結果 | `cargo test` のテスト（コンポーネント・コンポーネント統合・システム・受け入れ・静的な検査）がすべて成功 | ✅ |
| ファームウェア | 仮想評価ボードのテスト（VB）のすべてが成功（実機は未確認） | ✅ |
| 調整用のファームウェア | 仮想評価ボードのテスト（VB-16 を除く VB と、TN-01〜05・10）がすべて成功 | ✅ |
| システム統合テスト | Rust 版を相手に、SIT-TOOL-10（ASP3 だけ）を除くすべてが成功 | ✅ |
| カバレッジ（inv_library ＋ inv_app ＋ inv_middleware ＋ inv_hal_sim ＋ inv_hal_stm32、cargo-llvm-cov） | リージョン・関数・行すべて 100%（行が届かなければ `just cov` が失敗） | ✅ 100% |
| 分岐カバレッジ（同じ範囲、nightly の cargo-llvm-cov） | 100%（CI の `rust-branch-cov` ジョブで、届かなければ失敗） | ✅ 100% |
| 静的検査 | rustfmt の差分 0、clippy の警告 0 | ✅ |
| no_std | Cortex-M4F 向けビルドが成功 | ✅ |
| C 言語版との一致 | `just parity` で差分 0（V/f 制御とベクトル制御） | ✅ |
| 仕様の網羅 | 対象の仕様すべてに、実装と検証のトレースがある（`trace.py --check` が CI で成功） | ✅（7 章） |

分岐カバレッジは安定版のツールチェーンでは計測できない（`-Z coverage-options=branch` が必要）ため、日付で固定した nightly で計測する（`just cov-branch`。版は `justfile` の `nightly`）。

- 1 つの分岐を true 側・false 側の 2 通りと数える。判定は `scripts/check_branch_coverage.py` が分岐の一覧から行う。llvm-cov の集計値は、一度も呼ばれない関数の分岐を分母から除くので使わない。
- nightly の分岐計測は `if` などの真偽の条件が対象で、`match` のどの腕を通ったかは数えない。腕はリージョンカバレッジで、条件の組み合わせは 4.3 のデシジョンテーブルで確かめる。

## 7. トレーサビリティ（要求 → 仕様 → 実装 → テスト）

仕様ごとに、実装している関数と検証しているテストを示す。表や手順に書いたテスト（VB・ST-10・ST-11・SA）は、USDM の検証方法（レビュー・確認 / テスト）として数える。

<!-- usdm:spec-trace:rs:start -->
| 要求 | 仕様 | 実装 | 検証 | 判定 |
|---|---|---|---|---|
| REQ-CMD-01-01 | SPEC-CMD-001 起動直後の状態は STOP とし、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V とする | `ControlVf::new`, `InverterApp::new`, `InverterCore::new`, `VectorApp::new` | ST-01, UT-APP-01, UT-AVEC-01, UT-MW-01 | ✅ |
| REQ-CMD-01-01 | SPEC-CMD-002 STOP 中に運転指令（目標周波数）を受けたら、次の制御周期で RUN に遷移する | `ControlVf::set_target`, `InverterApp::start`, `InverterApp::tick`, `InverterCore::start`, `InverterCore::step`, `VectorApp::start`, `VectorApp::tick` | AT-01, ST-02, UT-APP-03, UT-APP-07, UT-AVEC-02, UT-CORE-01 | ✅ |
| REQ-CMD-01-01 | SPEC-CMD-003 STOP から RUN に遷移した制御周期のうちに、加減速ランプの計算と出力指令まで実行する | `InverterApp::output`, `InverterApp::tick`, `InverterCore::step`, `VectorApp::output`, `VectorApp::tick` | ST-02, UT-APP-03, UT-CORE-01 | ✅ |
| REQ-CMD-01-01 | SPEC-CMD-004 運転指令がない間は STOP を維持し、PWM 出力を指令しない | `InverterApp::tick`, `InverterCore::step`, `VectorApp::tick` | UT-APP-02, UT-APP-17, UT-CORE-01 | ✅ |
| REQ-CMD-01-02 | SPEC-CMD-005 停止指令を受けたら目標周波数を 0 Hz とし、RUN のまま減速する | `ControlVf::set_target`, `InverterApp::stop`, `InverterCore::stop`, `VectorApp::stop` | AT-01, UT-APP-06, UT-AVEC-06, UT-CORE-01 | ✅ |
| REQ-CMD-01-02 | SPEC-CMD-006 停止指令後に出力周波数が 0 Hz 以下になった制御周期で STOP に遷移し、ゲートを遮断して出力電圧を 0 V とする | `InverterApp::shutdown_output`, `InverterCore::step`, `VectorApp::shutdown_output` | AT-01, ST-09, UT-APP-06, UT-APP-07, UT-AVEC-06, UT-CORE-01, UT-CORE-02 | ✅ |
| REQ-CMD-02 | SPEC-CMD-007 状態・出力周波数 [Hz]・出力電圧指令 [V]・直近の計測電流 [A] を取得できる | `ControlVf::freq_hz`, `InverterApp::current_a`, `InverterApp::freq_hz`, `InverterApp::state`, `InverterApp::voltage_v`, `InverterCore::state`, `VectorApp::current_a`, `VectorApp::freq_hz`, `VectorApp::state`, `VectorApp::voltage_v` | AT-06, UT-APP-03, UT-APP-05 | ✅ |
| REQ-CMD-02 | SPEC-CMD-008 状態名は STOP・RUN・FAULT の文字列で表す | `InverterState::as_str` | AT-06, UT-APP-15 | ✅ |
| REQ-VF-01 | SPEC-VF-001 出力電圧を v_per_hz × 出力周波数 とする | `calc_voltage` | AT-01, ST-02, UT-MW-09, UT-PBT-05 | ✅ |
| REQ-VF-01 | SPEC-VF-002 出力電圧の上限を max_voltage_v とする（上限を超える周波数では max_voltage_v に固定する） | `calc_voltage` | ST-03, UT-APP-04, UT-MW-10, UT-PBT-04, UT-PBT-05 | ✅ |
| REQ-VF-01 | SPEC-VF-003 出力電圧の下限を 0 V とする（負の周波数が与えられても負の電圧を指令しない） | `calc_voltage` | UT-MW-11, UT-PBT-04 | ✅ |
| REQ-VF-01 | SPEC-VF-004 RUN 中は、算出した出力電圧と出力周波数を制御周期ごとに PWM へ指令する | `InverterApp::output`, `InverterIo::output` | IT-CTRL-01, UT-APP-03, UT-APP-04, UT-IO-02 | ✅ |
| REQ-VF-02 | SPEC-VF-005 出力周波数が目標より低いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ増やす | `ControlVf::ramp_step` | AT-01, ST-02, UT-APP-04, UT-MW-03, UT-MW-05, UT-PBT-02 | ✅ |
| REQ-VF-02 | SPEC-VF-006 出力周波数が目標より高いときは、制御周期ごとに accel_rate_hz_s × 制御周期 だけ減らす | `ControlVf::ramp_step` | AT-01, UT-MW-06, UT-PBT-02 | ✅ |
| REQ-VF-02 | SPEC-VF-007 加減速の結果が目標を行き過ぎる場合は、出力周波数を目標周波数に一致させる | `ControlVf::ramp_step` | ST-03, UT-MW-04, UT-MW-05, UT-MW-07, UT-PBT-01, UT-PBT-03 | ✅ |
| REQ-VF-02 | SPEC-VF-008 出力周波数が目標と一致しているときは出力周波数を変えない | `ControlVf::ramp_step` | UT-MW-08, UT-PBT-01, UT-PBT-03 | ✅ |
| REQ-VEC-01 | SPEC-VEC-001 三相の量 (u, v, w) を α = (2u − v − w) / 3、β = (v − w) / √3 で静止座標の αβ 軸の量に変換する（Clarke 変換） | `clarke` | UT-VEC-04, UT-VEC-08 | ✅ |
| REQ-VEC-01 | SPEC-VEC-002 αβ 軸の量を d = α cos θ + β sin θ、q = −α sin θ + β cos θ で dq 軸の量に変換する（Park 変換） | `park` | UT-VEC-06, UT-VEC-08 | ✅ |
| REQ-VEC-01 | SPEC-VEC-003 dq 軸の量を Park 変換の逆で αβ 軸に、αβ 軸の量を u = α、v = −α/2 + (√3/2)β、w = −α/2 − (√3/2)β で三相に戻す | `inv_clarke`, `inv_park` | UT-VEC-05, UT-VEC-07, UT-VEC-08 | ✅ |
| REQ-VEC-01 | SPEC-VEC-004 正弦・余弦・平方根は、標準ライブラリを使わずに計算する（SPEC-ARCH-003）。 正弦・余弦の誤差は −4π〜4π の角度で 1e-5 以下とし、絶対値が 1024 rad を超える角度と NaN では 0 を返す | `SinCos::new`, `abs`, `magnitude`, `sin`, `sqrt`, `wrap_pi` | UT-LIB-01, UT-LIB-02, UT-LIB-03, UT-LIB-04, UT-LIB-05, UT-VEC-01, UT-VEC-02, UT-VEC-03 | ✅ |
| REQ-VEC-02 | SPEC-VEC-005 制御周期ごとに、d 軸・q 軸それぞれで、電圧 = current_kp × 誤差 + 積分項 を計算し、 積分項に current_ki × 誤差 × 制御周期 を足す（誤差 = 目標 − 計測した電流） | `VectorApp::new`, `VectorController::current_pi`, `VectorController::new`, `VectorController::reset` | UT-AVEC-07, UT-VEC-09, UT-VEC-10, UT-VEC-12 | ✅ |
| REQ-VEC-02 | SPEC-VEC-006 d 軸と q 軸の干渉を打ち消すため、d 軸の電圧から ω × L × q 軸電流 を引き、 q 軸の電圧に ω × (L × d 軸電流 + 鎖交磁束) を足す（ω は電気角速度） | `VectorController::current_pi` | UT-VEC-11 | ✅ |
| REQ-VEC-02 | SPEC-VEC-007 電圧ベクトルの大きさが vec_max_voltage_v を超えるときは、向きを保ったまま大きさを vec_max_voltage_v にする | `VectorController::current_pi` | UT-AVEC-08, UT-VEC-13 | ✅ |
| REQ-VEC-02 | SPEC-VEC-008 電圧ベクトルを制限した周期は、d 軸・q 軸とも積分項を更新しない（積分の蓄積で応答が遅れるのを防ぐ） | `VectorController::current_pi` | UT-VEC-14 | ✅ |
| REQ-VEC-03 | SPEC-VEC-011 回転子の角度の変化 ÷ 制御周期 から回転速度を求め、電気角の周波数 [Hz] で表す。 角度が 2π から 0 に戻るときも、変化を −π〜π の範囲で扱って正しく求める | `VectorController::update_speed` | UT-AVEC-03, UT-VEC-15 | ✅ |
| REQ-VEC-03 | SPEC-VEC-013 q 軸電流の目標 = speed_kp × 速度の誤差 + 積分項 とし、積分項に speed_ki × 誤差 × 制御周期 を足す。 目標は ±iq_max_a に制限し、制限した周期は積分項を更新しない | `VectorController::speed_pi` | AT-04, IT-CTRL-03, ST-08, UT-VEC-16 | ✅ |
| REQ-VEC-04 | SPEC-VEC-009 d 軸電流の目標は 0 A とする | `VectorApp::output`, `VectorApp::tick` | IT-CTRL-03, ST-07, UT-AVEC-02 | ✅ |
| REQ-VEC-04 | SPEC-VEC-010 RUN 中は、制御周期ごとに三相の電流と回転子の角度を計測し、算出した電圧を三相の電圧指令として PWM へ指令する | `Target::run_row`, `VecInverterIo::measure`, `VecInverterIo::output`, `VectorApp::output`, `VectorApp::tick` | IT-CTRL-03, UT-AVEC-02, UT-AVEC-03, UT-AVEC-08, UT-IO-03, UT-IO-04 | ✅ |
| REQ-VEC-04 | SPEC-VEC-012 速度の目標は、運転指令の周波数へ V/f 制御と同じランプで加減速させる（SPEC-VF-005〜008） | `InverterCore::step`, `SpeedRamp::step`, `VectorApp::output`, `VectorApp::start` | AT-05, ST-07, UT-AVEC-02 | ✅ |
| REQ-VEC-04 | SPEC-VEC-014 停止指令で速度の目標が 0 Hz に達したら、V/f 制御と同じく STOP に遷移してゲートを遮断する（SPEC-CMD-006） | `InverterCore::step`, `InverterCore::stop`, `VectorApp::stop` | AT-05, IT-CTRL-04, ST-09, UT-AVEC-06 | ✅ |
| REQ-VEC-04 | SPEC-VEC-015 シミュレータの起動オプション --control vf\|vector で制御方式を選ぶ。既定は vf とし、vf の出力は今までと同じにする | `parse`, `run` | AT-05, ST-07, UT-OPT-10 | ✅ |
| REQ-VEC-04 | SPEC-VEC-016 ベクトル制御では、三相の電流のうち絶対値が最大のものを過電流の判定（SPEC-PROT-002・SPEC-PROT-010）に使う | `VectorApp::tick` | UT-AVEC-04 | ✅ |
| REQ-VEC-04 | SPEC-VEC-017 ベクトル制御では vec_control_period_s の周期で計算し、CSV は 0.01 s ごとに 1 行出す。 列は SPEC-SIM-003 の 5 列に speed_hz,id_a,iq_a を加え、voltage_v と current_a には電圧・電流ベクトルの大きさを出す | `Target::run_row`, `VectorApp::current_a`, `VectorApp::current_dq`, `VectorApp::freq_hz`, `VectorApp::speed_hz`, `VectorApp::voltage_v`, `run` | ST-07, UT-AVEC-03 | ✅ |
| REQ-VEC-04 | SPEC-VEC-023 シミュレータの指令 torque <N·m> で、仮想 PMSM の負荷トルクを変える（SPEC-VEC-020） | `Target::apply`, `apply_vec`, `parse_command` | AT-04, IT-SCMD-02, ST-08, ST-09, UT-SCMD-09 | ✅ |
| REQ-VEC-04 | SPEC-VEC-022 ベクトル制御の標準シナリオでも、C 版と Rust 版の CSV がバイト単位で一致する（SPEC-SIM-004） | — | just parity | ✅ |
| REQ-VEC-05 | SPEC-VEC-018 仮想 PMSM は dq 軸の電圧方程式と運動方程式を前進オイラー法で vec_control_period_s ごとに積分する。 三相の電圧指令を受け取り、三相の電流と機械角を返す | `SimPmsm::angle_rad`, `SimPmsm::apply_voltages`, `SimPmsm::currents`, `SimPmsm::new`, `SimPmsm::step`, `SimPmsm::torque_nm`, `SimVecInverter::new`, `SimVecInverter::step`, `Target::run_row`, `impl HalVectorInverter for SimVecInverter` | IT-HSIM-03, IT-HSIM-04, UT-PMSM-01, UT-PMSM-02, UT-PMSM-03, UT-PMSM-04 | ✅ |
| REQ-VEC-05 | SPEC-VEC-019 ゲート遮断中は電流を 0 A とし、モータは摩擦と負荷で減速する（還流ダイオードを通る電流は扱わない） | `SimPmsm::open_gate`, `SimPmsm::step`, `SimVecInverter::gate_shutdown` | IT-CTRL-04, IT-HSIM-03, ST-09, UT-PMSM-06 | ✅ |
| REQ-VEC-05 | SPEC-VEC-020 仮想 PMSM の負荷トルクは、正の向きに回っている間だけ回転を妨げる向きに働く（止まっているモータを逆向きに回さない） | `SimPmsm::set_load_torque`, `SimPmsm::step`, `SimVecInverter::set_load_torque` | IT-HSIM-04, ST-08, UT-PMSM-06, UT-PMSM-07 | ✅ |
| REQ-VEC-05 | SPEC-VEC-021 定常状態の電流とトルクが、モータの式から計算した値と一致することを確かめる | — | IT-CTRL-03, ST-08, UT-PMSM-05 | ✅ |
| REQ-PROT-01 | SPEC-PROT-001 出力電流を制御周期ごとに（状態によらず）計測する | `InverterApp::tick`, `VectorApp::tick` | IT-CTRL-01, UT-APP-05, UT-AVEC-04 | ✅ |
| REQ-PROT-01 | SPEC-PROT-002 計測電流の絶対値が oc_threshold_a を超えたら過電流と判定する（しきい値ちょうどは正常とする） | `is_overcurrent` | ST-04, ST-05, UT-APP-09, UT-APP-11, UT-MW-12, UT-MW-13, UT-MW-14, UT-PBT-06 | ✅ |
| REQ-PROT-01 | SPEC-PROT-003 STOP・RUN のどちらでも、過電流でトリップする（SPEC-PROT-011）制御周期のうちに FAULT へ遷移し、ゲートを遮断する | `InverterApp::shutdown_output`, `InverterApp::tick`, `InverterCore::protect`, `InverterIo::shutdown`, `VecInverterIo::shutdown`, `VectorApp::shutdown_output`, `VectorApp::tick` | AT-02, IT-CTRL-02, ST-05, UT-APP-08, UT-APP-09, UT-APP-10, UT-AVEC-04, UT-CORE-03, UT-IO-02, UT-IO-04 | ✅ |
| REQ-PROT-01 | SPEC-PROT-004 過電流の判定を状態ごとの処理より先に行い、過電流でトリップする制御周期には PWM 出力を指令しない | `InverterApp::tick`, `InverterCore::protect`, `VectorApp::tick` | UT-APP-08 | ✅ |
| REQ-PROT-01 | SPEC-PROT-005 FAULT への遷移時に運転指令を解除し、出力周波数・目標周波数を 0 Hz、出力電圧を 0 V に戻す | `ControlVf::reset`, `InverterApp::tick`, `InverterCore::protect`, `VectorApp::tick` | AT-02, ST-05, UT-APP-08, UT-CORE-03, UT-MW-02 | ✅ |
| REQ-PROT-01 | SPEC-PROT-009 ハードウェアがゲートを遮断したかを制御周期ごとに確かめ、STOP・RUN のどちらでも、遮断していれば 電流の計測値によらず過電流と同じ処理で FAULT へ遷移する。原因が続いている間は、異常リセットをしても FAULT に戻る | `InverterApp::tick`, `InverterCore::protect`, `InverterIo::measure`, `VecInverterIo::measure`, `VectorApp::tick`, `poll_hw_trip` | IT-STM-02, UT-APP-18, UT-APP-19, UT-APP-22, UT-AVEC-05, UT-CORE-04, UT-IO-01, UT-IO-03 | ✅ |
| REQ-PROT-01 | SPEC-PROT-010 計測電流が数値でない（NaN）ときは、過電流と判定する | `abs`, `abs_f64`, `is_overcurrent` | UT-APP-20, UT-AVEC-04, UT-LIB-01, UT-MW-15 | ✅ |
| REQ-PROT-02-01 | SPEC-PROT-006 FAULT 中は運転指令を受け付けない | `InverterApp::start`, `InverterCore::start`, `VectorApp::start` | AT-02, UT-APP-12, UT-AVEC-07, UT-CORE-05 | ✅ |
| REQ-PROT-02-01 | SPEC-PROT-007 FAULT 中はゲート遮断を維持し、過電流の判定とゲート遮断の指令を繰り返さない | `InverterApp::tick`, `InverterCore::protect`, `InverterCore::step`, `VectorApp::tick` | AT-02, ST-06, UT-APP-12, UT-CORE-03 | ✅ |
| REQ-PROT-02-02 | SPEC-PROT-008 異常リセット指令で FAULT から STOP に戻る。FAULT 以外で異常リセット指令を受けても何もしない | `InverterApp::reset_fault`, `InverterCore::reset_fault`, `VectorApp::reset_fault` | AT-02, IT-CTRL-02, UT-APP-13, UT-APP-14, UT-APP-16, UT-APP-20, UT-AVEC-07, UT-CORE-05 | ✅ |
| REQ-PROT-03 | SPEC-PROT-011 過電流の判定（SPEC-PROT-002・SPEC-PROT-010）が oc_trip_count 周期連続したときにトリップする。連続が oc_trip_count − 1 周期まではトリップせず、過電流でないときと同じく運転を続ける | `InverterApp::tick`, `InverterCore::protect`, `OcFilter::count`, `OcFilter::update`, `VectorApp::tick` | AT-02, AT-03, IT-CTRL-02, ST-04, ST-05, UT-APP-08, UT-APP-21, UT-APP-27, UT-AVEC-04, UT-CORE-03, UT-MW-16, UT-MW-17, UT-MW-18 | ✅ |
| REQ-PROT-03 | SPEC-PROT-012 過電流でない周期があれば、連続の数を 0 に戻す。初期化のときと、FAULT へ遷移するとき（ハードウェアの遮断によるものを含む）にも 0 に戻す | `InverterApp::new`, `InverterApp::tick`, `InverterCore::new`, `InverterCore::protect`, `OcFilter::new`, `OcFilter::reset`, `OcFilter::update`, `VectorApp::new`, `VectorApp::tick` | AT-03, UT-APP-21, UT-APP-22, UT-CORE-03, UT-MW-18, UT-MW-19 | ✅ |
| REQ-ARCH-01 | SPEC-ARCH-001 ハードウェアへのアクセスは HAL インタフェース（PWM 電圧指令・電流計測・ゲート遮断など）経由に限る | `HalInverter`, `HalVectorInverter`, `impl HalInverter for SimInverter`, `impl HalVectorInverter for SimVecInverter`, `impl InverterPort for InverterIo`, `impl VecInverterPort for VecInverterIo` | IT-CTRL-01, IT-CTRL-05, IT-HSIM-01, IT-HSIM-03, IT-HSIM-04, UT-IO-01, UT-IO-02, UT-IO-03, UT-IO-04, テスト | ✅ |
| REQ-ARCH-02 | SPEC-ARCH-002 層はすぐ下の層だけを使い（app → middleware → hal → hardware）、main は app・middleware・hal だけを、 library は app・middleware・hal だけから使う。これ以外の依存は、ビルドエラーか自動テストの失敗にする | `Cargo.toml`, `impl InverterPort for InverterIo`, `impl VecInverterPort for VecInverterIo` | SA-ARCH-01, SA-ARCH-02, テスト | ✅ |
| REQ-ARCH-02 | SPEC-ARCH-003 app・middleware・library と hal のインタフェースは、OS・標準ライブラリに依存しない（C は <stdbool.h> のみ、Rust は no_std） | `01_app (crate)`, `02_middleware (crate)`, `03_hal (crate)`, `library (crate)` | just nostd | ✅ |
| REQ-SIM-01 | SPEC-SIM-001 模擬モータを RL 一次遅れ回路とし、i ← i + dt × (V − R·i) / L で積分する。ゲート遮断中は V = 0 とする | `SimInverter::step`, `SimMotor::apply_voltage`, `SimMotor::current_a`, `SimMotor::open_gate`, `SimMotor::step` | IT-HSIM-01, ST-02, ST-03, ST-04, ST-06, UT-DRV-01, UT-DRV-02 | ✅ |
| REQ-SIM-01 | SPEC-SIM-002 標準シナリオは制御周期 0.01 s で 0〜2.5 s（251 周期）とし、0.1 s に 50 Hz の運転指令、1.5 s に負荷抵抗を 5 Ω に変更する | `SimInverter::set_load_ohm`, `SimMotor::set_resistance`, `load_scenario`, `run` | IT-HSIM-02, ST-01, ST-02, ST-04, ST-06, UT-DRV-03, just parity | ✅ |
| REQ-SIM-02 | SPEC-SIM-003 結果を CSV（time_s,state,freq_hz,voltage_v,current_a）で標準出力に出す。時刻・周波数・電圧は小数 2 桁、電流は小数 3 桁とする | `Target::run_row`, `run` | AT-06, ST-01, just parity | ✅ |
| REQ-SIM-02 | SPEC-SIM-004 C 版と Rust 版の CSV は、同じシナリオでバイト単位で一致する | — | just parity | ✅ |
| REQ-SIM-03 | SPEC-SIM-005 起動オプション --realtime を付けると、制御周期ごとに実時間に合わせて SPEC-SIM-003 の CSV を 1 行ずつ出力し、行ごとに flush する。オプションなしの動作と出力は今までどおりとする（SPEC-SIM-004 を保つ） | `parse`, `run` | ST-RT-01, ST-RT-02, UT-OPT-01, UT-OPT-02, UT-OPT-05, UT-OPT-07 | ✅ |
| REQ-SIM-03 | SPEC-SIM-006 実時間モードの実行時間を --duration で指定できる。既定は sim_duration_s とし、0 なら quit の指令まで動き続ける | `SimOptions::last_step`, `parse`, `run` | ST-RT-01, ST-RT-03, UT-OPT-01, UT-OPT-02, UT-OPT-03, UT-OPT-04, UT-OPT-06 | ✅ |
| REQ-SIM-04 | SPEC-SIM-007 実時間モードでは標準入力から 1 行 1 指令を受け付ける（run <周波数 Hz> / stop / reset / load <抵抗 Ω> / quit）。指令は次の制御周期の始めに反映する。形式の違う指令は無視し、理由を標準エラーに出す | `Script::next`, `Target::apply`, `apply`, `apply_commands`, `apply_vec`, `parse`, `parse_command`, `parse_line`, `run`, `spawn_stdin_reader` | IT-SCMD-01, IT-SCMD-02, ST-RT-04, ST-RT-06, UT-OPT-08, UT-OPT-09, UT-SCMD-01, UT-SCMD-02, UT-SCMD-03 | ✅ |
| REQ-SIM-04 | SPEC-SIM-008 指令の形式と反映のタイミングは C 版と Rust 版で同じとし、同じ指令列に対して同じ CSV を出す | `Script::next`, `load_scenario`, `load_script`, `parse`, `parse_command` | ST-RT-05, ST-RT-06, UT-OPT-08, UT-SCMD-01, UT-SCMD-05, UT-SCMD-06, UT-SCMD-07, just parity | ✅ |
| REQ-HW-01 | SPEC-HW-001 app・middleware・hal のインタフェースを変更せずに、HAL 層の実機の実装と組み合わせて Cortex-M4F 向けにビルドできる | `Cargo.toml`, `impl HalInverter for Stm32Inverter` | IT-STM-01, just stm32, テスト | ✅ |
| REQ-HW-01 | SPEC-HW-002 指令された線間電圧（実効値）と周波数の三相正弦波（U → V → W の順に 120° ずつ遅れる）を PWM で出力する | `duty`, `on_pwm_update`, `set_pwm_voltage`, `write_duty` | UT-STM-01, UT-STM-05 | ✅ |
| REQ-HW-01 | SPEC-HW-003 中央揃えの相補 PWM とし、設定したキャリア周波数で動かして、デューティ比をキャリア 1 周期に 1 回更新する | `TIM1_UP_TIM16`, `start` | テスト | ✅ |
| REQ-HW-01 | SPEC-HW-004 上下アームの切り替えにデッドタイムを入れる。設定できる値の刻みに合わないときは、指定より長い側に丸める | `dead_time_code`, `start` | UT-STM-15 | ✅ |
| REQ-HW-01 | SPEC-HW-005 デューティ比は 1 − max_duty 以上、max_duty 以下に制限する | `duty` | UT-STM-02 | ✅ |
| REQ-HW-01 | SPEC-HW-012 出力周波数の指令は、電圧の指令とは別に受け取る。周波数の指令が 0 Hz の間は、電圧の指令があっても出力を 0 V とする | `on_pwm_update`, `set_frequency` | UT-STM-06 | ✅ |
| REQ-HW-02 | SPEC-HW-006 U・V 相の電流を、キャリア 1 周期に 1 回、PWM に同期して AD 変換する | `InjectedAdc::read_counts`, `start` | テスト | ✅ |
| REQ-HW-02 | SPEC-HW-007 電流の計測値は、三相（W 相は U・V 相から計算）のうち絶対値が最大の相の電流 [A]（符号付き）とする | `peak_current`, `read_current_a` | UT-STM-03, UT-STM-08 | ✅ |
| REQ-HW-03 | SPEC-HW-008 ゲート遮断の指示を受けたら、その呼び出しの中で全相の上下アームをオフにし、次の電圧指令まで保つ | `gate_shutdown`, `set_pwm_voltage`, `shutdown` | IT-STM-01, UT-STM-07 | ✅ |
| REQ-HW-03 | SPEC-HW-009 初期化が終わっても、最初の電圧指令を受けるまでは全相の上下アームをオフにしておく | `new`, `start` | UT-STM-04 | ✅ |
| REQ-HW-03 | SPEC-HW-011 電圧指令・周波数指令が負・無限大・NaN のとき、または周波数がキャリア周波数の半分を超えるときは、出力を 0 V とする | `set_frequency`, `set_pwm_voltage` | UT-STM-09 | ✅ |
| REQ-HW-03 | SPEC-HW-013 設定が範囲外のとき、または周辺回路の操作か最初の電流計測に失敗したときは初期化を失敗とし、ゲートを遮断したままにする | `Config::is_valid`, `new`, `start` | UT-STM-10 | ✅ |
| REQ-HW-03 | SPEC-HW-014 運転中に電流計測に失敗したとき（前の制御周期から AD 変換が 1 回も終わっていないときを含む）は、 電流の計測値を無限大とし、過電流保護で停止させる | `InjectedAdc::read_counts`, `read_current_a` | IT-STM-03, テスト | ✅ |
| REQ-HW-03 | SPEC-HW-017 PWM またはゲートの操作に失敗したときはゲートの遮断を指示し、以後は初期化し直すまでゲートを有効にせず、電流の計測値を無限大とする | `gate_shutdown`, `on_pwm_update`, `read_current_a`, `set_pwm_voltage` | IT-STM-03, UT-STM-16 | ✅ |
| REQ-HW-03 | SPEC-HW-015 外部の遮断信号（過電流検出回路やゲートドライバの異常出力、Low で遮断）が約 50 ns 以上続いたら、 ソフトウェアを介さずに全相の上下アームをオフにする | `start` | テスト | ✅ |
| REQ-HW-03 | SPEC-HW-016 遮断信号で遮断したら、信号が戻っても自動では復帰しない。遮断の記録を Application 層に伝え、 記録が残っている間は電圧の指令を受けてもゲートを有効にしない | `BreakInput::is_tripped`, `poll_hw_trip`, `set_pwm_voltage` | IT-STM-02, UT-STM-13 | ✅ |
| REQ-HW-04 | SPEC-HW-018 ゲートの状態・三相の電流・三相の電圧（モータの中性点に対する、キャリア周期の平均）・三相のデューティ比・出力の位相を まとめて読める。電流は保護の判定に使った値とし、読んでも、次の計測と保護の判定は変わらない | `measure`, `phase_voltage` | UT-STM-18 | ✅ |
| REQ-TASK-01 | SPEC-TASK-001 タイマ割り込みの処理 1 回につき、制御周期の処理を 1 回行う | `ControlTask::on_timer` | IT-CTRL-05, UT-TASK-01 | ✅ |
| REQ-TASK-01 | SPEC-TASK-002 割り込みの間隔の最小・最大、設定した周期と間隔の差（絶対値）の最大（ジッタ）、割り込みの処理時間の最大を、 32 ビットのカウンタで計測する。カウンタが一周しても正しく計測し、計測は途中でやり直せる | `ControlTask::on_timer`, `ControlTask::reset_timing`, `ControlTask::timing`, `TimingMeter::enter`, `TimingMeter::result` | UT-TASK-03, UT-TASK-04, UT-TASK-05 | ✅ |
| REQ-TASK-02 | SPEC-TASK-003 制御周期の処理・指令・状態の読み出しは、割り込み禁止区間の中で行う。1 回で読んだ状態は、同じ制御周期の値とする | `ControlTask::lock`, `ControlTask::on_timer`, `ControlTask::reset_timing`, `ControlTask::timing`, `ControlTask::with` | UT-TASK-07 | ✅ |
| REQ-TASK-02 | SPEC-TASK-004 割り込み禁止区間を出るときは、入る前の状態に戻す。入る前から禁止されていれば、禁止のままにする | `ControlTask::lock` | UT-TASK-06 | ✅ |
| REQ-TASK-02 | SPEC-TASK-005 アプリケーションを登録するまでは、割り込みが起きても何もしない | `ControlTask::install`, `ControlTask::on_timer`, `ControlTask::with` | UT-TASK-02 | ✅ |
| REQ-PARAM-01 | SPEC-PARAM-001 設定値の一覧（名前・今の値・範囲・単位・変えられるとき）を返す。名前と値を指定すると設定値を 1 つ変え、 次の制御周期から使う。返事には、変えた後の値と時刻を入れる | `ControlConfig::param`, `ControlConfig::set_param`, `ControlVf::set_param`, `InverterApp::oc_trip_count`, `InverterApp::param`, `InverterApp::param_range`, `InverterApp::set_oc_trip_count`, `InverterApp::set_param`, `OcFilter::set_trip_count`, `OcFilter::trip_count`, `SimInverter::inductance_h`, `Target::apply`, `apply_commands`, `execute`, `impl Tunable for VecTarget`, `impl Tunable for VfTarget`, `list_params`, `parse_line` | IT-HSIM-05, IT-SDBG-01, IT-SDBG-02, IT-SDBG-04, ST-RT-07, UT-APP-25, UT-MW-21, UT-SCMD-11, UT-SDBG-01 | ✅ |
| REQ-PARAM-01 | SPEC-PARAM-002 範囲の外の値・数でない値・整数だけの値に指定した整数でない値・知らない名前は、理由を返して断る。 断ったときは、前の値のまま動き続ける | `ControlConfig::param_range`, `ControlConfig::set_param`, `ControlVf::param_range`, `ControlVf::set_param`, `InverterApp::set_param`, `OcFilter::set_trip_count`, `ParamRange::check`, `execute`, `impl Tunable for VecTarget`, `impl Tunable for VfTarget` | IT-SDBG-03, UT-MW-21, UT-MW-24 | ✅ |
| REQ-PARAM-02 | SPEC-PARAM-003 過電流しきい値・過電流の判定回数・出力電圧上限は、STOP のときだけ変えられ、起動したときの値より大きくできない。 判定回数は 1 以上とする。変えても、過電流の判定が続いた回数は 0 に戻さない | `ControlConfig::param_range`, `ControlConfig::set_param`, `ControlVf::param_range`, `ControlVf::set_param`, `InverterApp::param_range`, `InverterApp::set_oc_trip_count`, `InverterApp::set_param`, `InverterCore::is_stopped`, `OcFilter::set_trip_count`, `OcFilter::trip_count_range`, `ParamRange::check`, `VectorApp::param_range`, `VectorApp::set_oc_trip_count`, `VectorApp::set_param`, `impl Tunable for VecTarget`, `impl Tunable for VfTarget`, `oc_trip_count_range` | IT-SDBG-03, ST-RT-07, UT-APP-25, UT-APP-26, UT-APP-27, UT-AVEC-10, UT-MW-22, UT-MW-23 | ✅ |
| REQ-PARAM-02 | SPEC-PARAM-008 ベクトル制御では、電流制御と速度制御のゲイン・加減速レートを動作中にいつでも変えられる。q 軸電流の目標の上限と 電圧の上限は、過電流の判定の値（SPEC-PARAM-003）と同じく、STOP のときだけ、起動したときの値以下に変えられる | `VectorApp::controller`, `VectorApp::oc_trip_count`, `VectorApp::param`, `VectorApp::param_range`, `VectorApp::set_oc_trip_count`, `VectorApp::set_param`, `VectorApp::set_vec_param`, `VectorController::param`, `VectorController::param_range`, `VectorController::set_param`, `impl Tunable for VecTarget` | IT-SDBG-04, UT-AVEC-10, UT-VEC-17, UT-VEC-18 | ✅ |
| REQ-PARAM-03 | SPEC-PARAM-004 模擬モータの負荷抵抗とインダクタンスを、動作中にいつでも変えられる。変えた瞬間の電流は変えない | `SimInverter::set_inductance_h`, `SimMotor::set_inductance`, `impl Tunable for VfTarget` | IT-HSIM-05, IT-SDBG-02, UT-DRV-04 | ✅ |
| REQ-PARAM-03 | SPEC-PARAM-005 模擬モータの抵抗 × 制御周期 ÷ インダクタンスが 1 を超える組み合わせは、理由を出して断る。 負荷抵抗を変える指令（SPEC-SIM-007 の load）でも同じとする | `SimInverter::max_load_ohm`, `SimInverter::min_inductance_h`, `SimMotor::max_resistance_ohm`, `SimMotor::min_inductance_h`, `Target::apply`, `apply`, `impl Tunable for VfTarget` | IT-HSIM-05, IT-SCMD-03, IT-SDBG-03, UT-DRV-04 | ✅ |
| REQ-PARAM-03 | SPEC-PARAM-010 仮想 PMSM の巻線抵抗・インダクタンス・鎖交磁束・慣性モーメント・粘性摩擦の係数と負荷トルクを、動作中にいつでも変えられる。 変えた瞬間の電流・速度・角度は変えない。範囲の端のどの組み合わせでも、計算が発散しない | `SimPmsm::config`, `SimPmsm::set_config`, `SimVecInverter::config`, `SimVecInverter::set_config`, `impl Tunable for VecTarget` | IT-HSIM-06, IT-SDBG-04, IT-SDBG-05, UT-PMSM-08 | ✅ |
| REQ-PARAM-04 | SPEC-PARAM-006 計測できる信号の一覧（名前・単位・種類）と、同時に選べる数を返す。種類は、ディジタル信号・アナログ信号・変数のどれかとする。V/f 制御では、出力周波数・出力電圧・電流・目標周波数・運転指令・過電流の判定が続いた回数・ゲートの状態・負荷抵抗・状態・異常停止とする | `InverterApp::oc_count`, `InverterApp::run_cmd`, `InverterApp::target_hz`, `InverterCore::run_cmd`, `Kind::as_str`, `SimInverter::gate_on`, `Target::apply`, `apply_commands`, `execute`, `impl Monitored for VfTarget`, `list_vars`, `parse_line` | IT-HSIM-05, IT-SWCH-01, IT-SWCH-02, UT-APP-25, UT-MON-01, UT-MON-03, UT-SCMD-11 | ✅ |
| REQ-PARAM-04 | SPEC-PARAM-007 名前で選んだ信号（32 個まで。一覧のすべてを同時に選べる）の値を、CSV の行の次に、同じ時刻の 1 行として出す。選ばなければ出力は変わらない。知らない名前・重複・多すぎる指定は理由を返して断り、前の選択のままとする | `Monitor::clear`, `Monitor::select`, `Monitor::values`, `Target::run_row`, `Watch::print`, `execute`, `select` | IT-SWCH-02, IT-SWCH-03, ST-RT-08, UT-MON-01, UT-MON-02 | ✅ |
| REQ-PARAM-04 | SPEC-PARAM-009 ベクトル制御では、SPEC-PARAM-006 の負荷抵抗の代わりに、回転速度・d 軸と q 軸の電流・q 軸電流の目標・d 軸と q 軸の電圧指令・ 電流制御と速度制御の積分項・電圧を上限に収めたか・負荷トルク・d 軸電流の目標・三相の電流と電圧・モータの機械角と機械角速度・ 発生トルク・制御に使う電気角（0〜2π）を計測できる | `SimVecInverter::gate_on`, `SimVecInverter::measure`, `VectorApp::controller`, `VectorApp::current_ref_dq`, `VectorApp::elec_angle_rad`, `VectorApp::oc_count`, `VectorApp::run_cmd`, `VectorApp::target_hz`, `VectorApp::voltage_dq`, `VectorController::current_integral_v`, `VectorController::speed_integral_a`, `impl Monitored for VecTarget` | IT-HSIM-06, IT-HSIM-07, IT-SWCH-04, ST-RT-09, UT-AVEC-09, UT-AVEC-11 | ✅ |
| REQ-PARAM-04 | SPEC-PARAM-011 ベクトル制御では、選んだ変数を出す間隔に 10 ms（既定）か 1 ms を選べる。V/f 制御の 1 ms と、ほかの間隔は、理由を返して断る | `Target::run_row`, `Watch::fast`, `Watch::print`, `execute`, `list_vars`, `set_period` | IT-SWCH-04, IT-SWCH-05, ST-RT-09 | ✅ |
| REQ-PARAM-04 | SPEC-PARAM-012 設定値と変数の指令の形式と返事は C 版と Rust 版で同じとし、C 版の scenarios/ にある指令ファイルからは、 返事と変数の行を含めて、バイト単位で同じ出力を出す | — | just parity | ✅ |
| REQ-PARAM-05 | SPEC-PARAM-013 設定値の control_mode（0 が V/f 制御、1 がベクトル制御）で、制御方式と、つなぐモータを切り替える。STOP のときだけ変えられる。 切り替えると、新しい制御方式の CSV のヘッダを出し、信号の選択と間隔を始めの状態に戻す。時刻は続きから数える。 設定値とモータの状態は制御方式ごとに持ち、戻したときは、前に止めたときの値から続ける | `Target::set_control`, `list_control`, `parse_control` | IT-SDBG-06, ST-10 | ✅ |
| REQ-FW-01 | SPEC-FW-001 電源を入れると、マイコンを 170 MHz で動かし、キャリア周波数 10 kHz の PWM と 0.01 s の制御周期を始め、STOP で待つ | `Interrupts::start`, `InverterParts::build`, `SysTick`, `init`, `main`, `take` | テスト | ✅ |
| REQ-FW-01 | SPEC-FW-002 UART（115200 bps）に、制御周期ごとに状態・周波数・電圧・電流を 1 行の CSV（SPEC-SIM-003 と同じ形式）で出力し、 運転・停止・異常リセットの指令（SPEC-SIM-007 と同じ形式）を受け付ける。形式の違う指令と、シミュレータだけの指令は実行せず、理由を出力する | `Console::handle_line`, `Console::report`, `LineBuffer::push`, `Uart::start`, `main`, `parse_command`, `send_row` | UT-SCMD-08, テスト | ✅ |
| REQ-FW-01 | SPEC-FW-003 UART の指令で、制御周期の間隔・ジッタ・処理時間（SPEC-TASK-002）を出力し、計測をやり直せる | `Console::handle_line`, `send_timing` | テスト | ✅ |
| REQ-FW-01 | SPEC-FW-004 実機インバータの初期化に失敗したときと、CPU の異常（HardFault）が起きたときは、ゲートを遮断し、電源を入れ直すまで運転しない | `HardFault`, `halt`, `main`, `panic`, `shutdown` | テスト | ✅ |
| REQ-FW-01 | SPEC-FW-007 遮断信号（SPEC-HW-015）は PB12 で受ける。配線が外れているときは遮断する | `init` | テスト | ✅ |
| REQ-FW-02 | SPEC-FW-005 仮想評価ボードは、実機に書き込むものと同じファームウェアを動かす。PWM のデューティ比・出力の許可・ピンの設定から モータに加わる電圧を決め、誘導電動機の電流と回転速度を計算して、電流を AD 変換値として返す | — | テスト | ✅ |
| REQ-FW-02 | SPEC-FW-006 運転・停止・過電流トリップ・異常リセットを、仮想評価ボードで自動的に確かめる | — | テスト | ✅ |
| REQ-FW-04 | SPEC-FW-012 調整用のファームウェアは、UART の指令で、V/f 比・加減速レート・出力電圧上限・過電流しきい値・過電流の判定回数の 一覧を返し、1 つずつ変える。範囲・断る理由・返事の形式は、シミュレータ（SPEC-PARAM-001・002）と同じとする | `Console::tune`, `List::write_line`, `execute`, `set_param` | IT-TUNE-01, IT-TUNE-02, IT-TUNE-06 | ✅ |
| REQ-FW-04 | SPEC-FW-013 調整用のファームウェアでも、過電流しきい値・過電流の判定回数・出力電圧上限は、STOP のときだけ変えられ、 起動したときの値より大きくできない（SPEC-PARAM-003 と同じ）。ハードウェアの遮断（SPEC-HW-015）の電流は変えられない | `execute`, `set_param` | IT-TUNE-02, IT-TUNE-03 | ✅ |
| REQ-FW-04 | SPEC-FW-014 調整用のファームウェアは、名前で選んだ変数（出力周波数・出力電圧・電流・目標周波数・運転指令・過電流の判定が続いた回数・ゲートの状態・状態・異常停止・ 三相の電流と電圧とデューティ比・出力の位相のうち 4 個まで）の値を、CSV の行の次に、同じ時刻の 1 行として送る。4 個選んでも CSV の行は抜けない | `Console::tune`, `List::write_line`, `Values::of`, `Watch::write_row`, `execute`, `select` | IT-TUNE-01, IT-TUNE-04, IT-TUNE-05, IT-TUNE-07 | ✅ |
| REQ-FW-04 | SPEC-FW-015 調整用でないファームウェア（実機に書き込むもの）は、設定値を変える指令・変数を選ぶ指令・1 ms ごとの記録の指令を断り、動作を変えない | — | SA-ARCH-03, テスト | ✅ |

全実装の対応と XDDP 形式のマトリクスは [トレーサビリティマトリクス](../../../spec/generated/traceability-matrix.md) を参照。この表は `spec/usdm/*.yaml` とソースのタグから自動生成している。
<!-- usdm:spec-trace:rs:end -->

## 8. 実行環境と手順

| 項目 | 内容 |
|---|---|
| ローカル | WSL2 Ubuntu 24.04、rustup stable（分岐カバレッジだけ日付を固定した nightly）、cargo-llvm-cov 0.9 |
| CI | GitHub Actions `ci.yml` の `rust` ジョブ（仮想評価ボードのテストを含む）と `rust-branch-cov` ジョブ（ubuntu-24.04）。`main` への push と PR のたびに実行 |
| テストフレームワーク | Rust 標準のテストハーネス。性質ベーステストだけ `proptest`（dev-dependencies。製品のビルドには入らない） |

```mermaid
flowchart LR
    A["just fmt-check"] --> B["just lint"] --> C["just test<br/>（UT・IT・ST・AT）"] --> D["just cov<br/>（llvm-cov 100%）"] --> E["just wave"] --> F["just docs"]
    F --> G["just nostd"] --> I["just stm32"] --> K["仮想評価ボード<br/>just test-rs・test-integration-rs"] --> H["just parity"]
    C -.->|失敗| X["CI 失敗 → PR をマージ不可"]
    H -.->|差分あり| X
```

```sh
just all      # fmt-check → lint → test → cov → wave → docs
just test     # 全レベルのテスト（cargo test --workspace）
just test-component / test-integration / test-system / test-acceptance   # レベルごとに実行
just nostd    # ベアメタル向けビルド（事前に rustup target add thumbv7em-none-eabihf）
just stm32    # NUCLEO-G474RE のファームウェアをビルド（事前に rustup target add thumbv7em-none-eabihf）
just parity   # C 言語版との CSV 一致を確認
just cov-branch   # 分岐カバレッジ 100% を確認（事前に just setup-nightly）
```

### テストコードのコメント

各テスト関数には、本書と同じ項目（ケース ID・目的・技法・前提・手順・期待値・検証する仕様）を rustdoc コメント（`///`）で書いている。
各 `mod tests` の先頭には、共通の前提条件と技法を `//!` で書いている。
`#[cfg(test)]` のモジュールは cargo doc の出力に含まれないため、これらのコメントはソースコード上で読む。

## 9. 既知の課題と今後の追加候補

| 内容 | 対応案 |
|---|---|
| ファームウェアの TIM1・ADC・UART の設定は、仮想評価ボードのモデルでしか確かめていない。モデルにない機能（フィルタの時間、デッドタイム中の波形など）の誤りは見つけられない | 評価ボードを用意したら、C 言語版のテスト設計書 10 章の手順を Rust 版でも行う（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)） |
