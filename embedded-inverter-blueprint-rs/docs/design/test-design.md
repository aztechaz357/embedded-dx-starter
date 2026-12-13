# テスト設計書 — embedded-inverter-blueprint-rs

| 項目 | 内容 |
|---|---|
| 対象 | `embedded-inverter-blueprint-rs`（汎用インバータ模擬ソフトウェア、Rust 2021） |
| 版 | 1.0（2026-12-14） |
| 関連文書 | [アーキテクチャ設計書](architecture-design.md)（要求 ID `REQ-xx` の定義元） / [C 言語版テスト設計書](../../../embedded-inverter-blueprint-c/docs/design/test-design.md) |

---

## 1. 目的

アーキテクチャ設計書で定めた要求（REQ-01〜11）が Rust 版の実装で満たされていることを、自動テストで繰り返し確認できるようにする。
あわせて、C 言語版と振る舞いが同じであることを、出力 CSV の一致で確かめる。

## 2. テストレベルと範囲

```mermaid
flowchart LR
    subgraph SA["静的検査"]
        F["rustfmt<br/>（fmt-check）"]
        C["clippy<br/>-D warnings"]
        U["unsafe_code<br/>= forbid"]
    end
    subgraph AT["アーキテクチャテスト"]
        A1["no_std クロスビルド<br/>thumbv7em-none-eabihf"]
        A2["未宣言クレートの use<br/>→ E0432"]
    end
    subgraph UT["単体テスト（#[test]）"]
        U1["inv_middleware<br/>14 件"]
        U2["inv_app<br/>15 件（FakeHal）"]
        U3["inv_driver_sim<br/>3 件"]
    end
    subgraph ST["シミュレーションテスト"]
        S1["sim_inv の CSV<br/>＋ 波形"]
        S2["C 言語版との<br/>CSV 一致（parity）"]
    end
    SA --> AT --> UT --> ST
```

| レベル | 対象 | 手段 | 自動化 |
|---|---|---|---|
| 静的検査 | 全クレート | `cargo fmt --all -- --check`、`cargo clippy --workspace --all-targets -- -D warnings`、workspace lint（`unsafe_code = "forbid"`、`missing_docs = "warn"`） | ✅ `just fmt-check` / `just lint` |
| アーキテクチャテスト | 依存方向と `no_std` | Cargo の依存解決、ベアメタル向けクロスビルド | ✅ `just nostd`（CI） |
| 単体テスト | middleware / app / driver | 標準のテストハーネス（`#[cfg(test)] mod tests`）。app は `FakeHal` を注入する | ✅ `just test` |
| シミュレーションテスト | 全クレートの結合 | 標準シナリオの CSV を C 言語版の CSV とバイト単位で比べる | ✅ `just parity`（CI） |

対象外とするもの:

- 実機ドライバ（未実装）
- 実時間性能

## 3. テスト構成（テストダブル）

`FakeHal` は `inv_app` のテストモジュールの中だけで定義する。`#[cfg(test)]` の内側にあるため、製品のバイナリには含まれない。
トレイト `HalInverter` を実装していない型は `InverterApp<H>` に渡せないので、Fake の作り忘れや引数の型の違いはコンパイル時に見つかる。

```mermaid
classDiagram
    direction LR
    class HalInverter {
        <<trait>>
        +set_pwm_voltage(&mut self, voltage_v: f64)
        +read_current_a(&self) f64
        +gate_shutdown(&mut self)
    }
    class FakeHal {
        <<test double / #[cfg(test)]>>
        +f64 current_a
        +Option~f64~ last_voltage_v
        +usize pwm_calls
        +usize shutdown_calls
    }
    class SimMotor {
        <<製品コード>>
    }
    class InverterApp~FakeHal~ {
        <<テスト対象>>
        +hal() &FakeHal
        +hal_mut() &mut FakeHal
    }
    FakeHal ..|> HalInverter : impl
    SimMotor ..|> HalInverter : impl
    InverterApp *-- FakeHal : 所有
```

```mermaid
sequenceDiagram
    autonumber
    participant T as #[test] 関数
    participant App as InverterApp<FakeHal>
    participant Fake as FakeHal
    T->>App: app()（FakeHal::default() を注入して生成）
    T->>App: hal_mut().current_a = 20.0（入力の設定）
    T->>App: tick(&mut a, n)（tick を n 回）
    App->>Fake: read_current_a / set_pwm_voltage / gate_shutdown
    Fake-->>App: current_a
    T->>App: state() / freq_hz() など（状態の確認）
    T->>App: hal().pwm_calls / hal().shutdown_calls（呼び出しの確認）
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
| 過電流判定 `\|I\| > 15` | 負の過電流 / 正常 / 正の過電流 | −15.1、**−15.0**、−14.9、14.9、**15.0**、15.1 | UT-MW-12〜14、UT-APP-11 |
| 電圧クリップ | 負の周波数 / 比例領域 / 上限超え | −10 Hz → 0 V、25 Hz → 100 V、**50 Hz → 200 V**、80 Hz → 200 V | UT-MW-09〜11 |
| ランプ（加速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 目標 50 Hz（0.5 ずつ）/ 目標 0.3 Hz | UT-MW-03、04 |
| ランプ（減速） | 残差 > 1 周期の幅 / 残差 < 1 周期の幅 | 10 → 9.5 Hz / 0.2 → 0 Hz | UT-MW-06、07 |
| ランプ（保持） | 残差 = 0 | 0 Hz → 0 Hz | UT-MW-08 |

太字はしきい値ちょうどの値。C 言語版と違い、app 層でもしきい値ちょうど（15.0 A）でトリップしないことを確かめている（UT-APP-11）。

### 4.2 状態遷移テスト（app）

```mermaid
stateDiagram-v2
    [*] --> Stop
    Stop --> Stop : T0 指令なし・15.0 A ちょうど（UT-APP-02, 11）
    Stop --> Run : T1 run_cmd（UT-APP-03, 07, 13）
    Run --> Run : T2 ランプ・V/f（UT-APP-04, 06, 14）
    Run --> Stop : T3 0 Hz 到達（UT-APP-06, 07）
    Stop --> Fault : T4 過電流（UT-APP-10, 12, 13）
    Run --> Fault : T5 過電流（UT-APP-08, 09）
    Fault --> Fault : T6 出力停止維持（UT-APP-12）
    Fault --> Stop : T7 reset_fault（UT-APP-13）
```

| 遷移 / 無効遷移 | 内容 | ケース | 結果 |
|---|---|---|---|
| T0〜T7 | 上の図のすべての遷移 | 図中の ID | ✅ すべて網羅 |
| 無効 | Fault 中の `start()` | UT-APP-12 | ✅ |
| 無効 | Run 中の `reset_fault()` | UT-APP-14 | ✅ |
| 無効 | Stop 中の `reset_fault()` / `stop()` | — | ⚠ 個別のケースはない（分岐は UT-APP-14 で網羅済み）。今後追加を検討する |
| 範囲外の状態値 | C 言語版の `"UNKNOWN"` に相当 | — | 対象外。`enum` と網羅的な `match` により、範囲外の値は型として存在しない |

### 4.3 デシジョンテーブル（`InverterApp::tick`）

| 条件 / 動作 | R1 | R2 | R3 | R4 | R5 | R6 | R7 |
|---|---|---|---|---|---|---|---|
| 状態 | Stop/Run | Fault | Stop | Stop | Run | Run | Run |
| `is_overcurrent` | true | — | false | false | false | false | false |
| `run_cmd` | — | — | false | true | true | false | false |
| ランプ後 freq ≤ 0 | — | — | — | false | false | false | true |
| **→ 遷移** | Fault | なし | なし | Run | なし | なし | Stop |
| **→ `gate_shutdown`** | ✔ | | | | | | ✔ |
| **→ `set_pwm_voltage`** | | | | ✔ | ✔ | ✔ | |
| ケース | UT-APP-08〜10 | UT-APP-12 | UT-APP-02、11 | UT-APP-03 | UT-APP-04 | UT-APP-06（減速中） | UT-APP-06（停止） |

## 5. テストケース

### 5.1 ミドルウェア層 `inv_middleware::tests`（14 件）

| ID | テスト名 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| UT-MW-01 | `new_starts_at_zero` | `ControlVf::new(cfg)` | freq = 0、target = 0、`config()` が cfg と等しい | 01 |
| UT-MW-02 | `reset_clears_frequency_and_target_but_keeps_config` | 目標 50 Hz、ランプを 1 回 → `reset()` | freq = target = 0、`v_per_hz` = 4.0 のまま | 05, 07 |
| UT-MW-03 | `ramp_up_increases_by_accel_rate_times_dt` | 目標 50 Hz、ランプを 2 回 | 0.5 → 1.0 Hz | 02 |
| UT-MW-04 | `ramp_up_does_not_overshoot_target` | 目標 0.3 Hz、ランプを 1 回 | 0.3 Hz | 02 |
| UT-MW-05 | `ramp_up_reaches_target_after_one_second` | 目標 50 Hz、ランプを 120 回 | 50 Hz | 02 |
| UT-MW-06 | `ramp_down_decreases_by_accel_rate_times_dt` | 目標 10 Hz でランプを 20 回 → 目標 0 でランプを 1 回 | 9.5 Hz | 02, 04 |
| UT-MW-07 | `ramp_down_does_not_undershoot_target` | 目標 0.2 Hz でランプを 1 回 → 目標 0 でランプを 1 回 | 0 Hz | 02, 04 |
| UT-MW-08 | `ramp_holds_when_at_target` | freq = target = 0、ランプを 1 回 | 0 Hz | 02 |
| UT-MW-09 | `voltage_is_proportional_to_frequency` | 25 Hz | 100 V | 03 |
| UT-MW-10 | `voltage_is_clipped_at_max` | 50 Hz、80 Hz | どちらも 200 V | 03 |
| UT-MW-11 | `voltage_is_clipped_at_zero_for_negative_frequency` | −10 Hz | 0 V | 03 |
| UT-MW-12 | `overcurrent_positive` | 15.1 A | true | 05 |
| UT-MW-13 | `overcurrent_negative` | −15.1 A | true | 05 |
| UT-MW-14 | `no_overcurrent_within_threshold` | ±14.9 A、±15.0 A | すべて false | 05 |

### 5.2 アプリ層 `inv_app::tests`（15 件）

| ID | テスト名 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| UT-APP-01 | `initial_state_is_stop` | 生成した直後 | Stop、0 Hz | 01 |
| UT-APP-02 | `stop_without_command_does_nothing` | 指令なしで 5 周期 | Stop、`pwm_calls` = 0 | 01 |
| UT-APP-03 | `start_transitions_to_run_and_outputs_vf` | `start(50.0)` の後 1 周期 | Run、0.5 Hz、`last_voltage_v` = 2.0、`voltage_v()` = 2.0 | 01, 03 |
| UT-APP-04 | `run_reaches_target_with_clipped_voltage` | `start(50.0)` の後 120 周期 | Run、50 Hz、200 V、`shutdown_calls` = 0 | 02, 03 |
| UT-APP-05 | `current_is_sampled_every_tick` | 電流を 3.5 A にして 1 周期 | `current_a()` = 3.5 | 08 |
| UT-APP-06 | `stop_command_decelerates_then_stops_with_gate_shutdown` | 10 Hz に到達 → `stop()` → 1 周期 → さらに 19 周期 | 1 周期後: Run・9.5 Hz・遮断 0 回。19 周期後: Stop・0 Hz・0 V・遮断 1 回 | 04 |
| UT-APP-07 | `can_restart_after_stop` | 運転 → 停止 → もう一度 `start` | Stop の後、もう一度 Run になる | 01, 04 |
| UT-APP-08 | `overcurrent_trips_immediately_with_gate_shutdown` | Run で 10 周期 → 20 A で 1 周期 | Fault、遮断 1 回、**`pwm_calls` は増えない**、0 V、0 Hz | 05 |
| UT-APP-09 | `negative_overcurrent_also_trips` | Run 中に −20 A | Fault、遮断 1 回 | 05 |
| UT-APP-10 | `overcurrent_in_stop_also_trips` | Stop 中に 16 A | Fault、遮断 1 回 | 05 |
| UT-APP-11 | `current_at_threshold_does_not_trip` | Stop 中に 15.0 A ちょうど | Stop のまま | 05 |
| UT-APP-12 | `fault_holds_output_off_and_ignores_start` | Fault にした後、電流 0 A・`start(50.0)`・10 周期 | Fault のまま、`pwm_calls` = 0、遮断は 1 回のまま | 06 |
| UT-APP-13 | `reset_fault_returns_to_stop` | Fault → `reset_fault()` → `start(50.0)` → 1 周期 | Stop の後、Run・0.5 Hz | 07 |
| UT-APP-14 | `reset_fault_is_ignored_when_not_faulted` | Run で 10 周期 → `reset_fault()` | Run のまま、5.0 Hz | 07 |
| UT-APP-15 | `state_names_match_c_version` | 3 つの状態の `as_str()` | `"STOP"`・`"RUN"`・`"FAULT"` | 09 |

### 5.3 ドライバ層 `inv_driver_sim::tests`（3 件）

| ID | テスト名 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| UT-DRV-01 | `current_converges_to_v_over_r` | R = 20 Ω、L = 0.5 H、200 V で 1 ms × 1000 ステップ | 電流が V/R = 10 A に収束（誤差 1e-6 未満） | 11 |
| UT-DRV-02 | `gate_shutdown_removes_voltage` | 通電後に `gate_shutdown()` → 1 ステップ | `gate_on()` = false、電流が減少する | 05 |
| UT-DRV-03 | `set_resistance_changes_load` | `set_resistance(5.0)` | `resistance_ohm()` = 5.0 | 11 |

C 言語版にはドライバ層の単体テストがない。Rust 版では、シミュレーションの物理モデルそのものも検証している。

### 5.4 アーキテクチャテスト

| ID | 名前 | 手順 | 期待結果 | REQ |
|---|---|---|---|---|
| AT-01 | `just nostd`（CI） | `cargo build -p inv_app -p inv_middleware -p inv_hal --target thumbv7em-none-eabihf` | ビルドが成功する（`std` に依存していない） | 10 |
| AT-02 | 禁止依存（手動の確認手順） | `inv_app` に `use inv_driver_sim::SimMotor;` を追加して `cargo check` | `error[E0432]: unresolved import` | 10 |
| AT-03 | unsafe の禁止 | workspace lint の `unsafe_code = "forbid"` | `unsafe` ブロックを書くとコンパイルエラーになる | 10 |

### 5.5 シミュレーションテスト（標準シナリオ）

| ID | 確認時刻 | 期待値（CSV） | REQ |
|---|---|---|---|
| ST-01 | 0.00 s | `STOP,0.00,0.00,0.000` | 01 |
| ST-02 | 0.10 s | `RUN,0.50,2.00`（指令を受けた周期のうちに RUN） | 01, 03 |
| ST-03 | 1.09〜1.50 s | `RUN,50.00,200.00`、電流は 10 A に収束 | 02, 03 |
| ST-04 | 1.51 s | 13.000 A（しきい値以下なので RUN のまま） | 05 |
| ST-05 | 1.52 s | `FAULT,0.00,0.00,15.700` | 05 |
| ST-06 | 1.53〜2.50 s | FAULT のまま、電流は 0.9 倍ずつ減衰 | 06 |
| ST-07 | 全 251 行 | C 言語版 `sim_inv` の CSV と `git diff --no-index --exit-code` で差分 0（`just parity`） | 11 |

ST-07 が成功すれば、ST-01〜06 も C 言語版と同じ値になっていることが保証される。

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

## 6. 合格基準

| 項目 | 基準 | 現状 |
|---|---|---|
| テスト結果 | 単体テスト 32 件（middleware 14 ＋ app 15 ＋ driver 3）がすべて成功 | ✅ 32/32 |
| カバレッジ（inv_app ＋ inv_middleware、cargo-llvm-cov） | リージョン・関数・行すべて 100% | ✅ リージョン 507/507、関数 61/61、行 389/389 |
| 静的検査 | rustfmt の差分 0、clippy の警告 0 | ✅ |
| no_std | Cortex-M4F 向けビルドが成功 | ✅ |
| C 言語版との一致 | `just parity` で差分 0 | ✅ |
| 要求の網羅 | REQ-01〜11 のそれぞれに 1 件以上のケースがある | ✅（7 章） |

分岐カバレッジは、cargo-llvm-cov の安定版ツールチェーンでは計測できない（nightly の `-Z coverage-options=branch` が必要）。代わりに 4.3 のデシジョンテーブルで、分岐の組み合わせを網羅していることを示す。

## 7. トレーサビリティ（要求 → テスト）

| 要求 | 単体テスト | その他 |
|---|---|---|
| REQ-01 運転開始 | UT-MW-01、UT-APP-01〜03、07 | ST-01、02 |
| REQ-02 加減速 | UT-MW-03〜08、UT-APP-04 | ST-03 |
| REQ-03 V/f・クリップ | UT-MW-09〜11、UT-APP-03、04 | ST-02、03 |
| REQ-04 停止 | UT-MW-06、07、UT-APP-06、07 | — |
| REQ-05 過電流保護 | UT-MW-02、12〜14、UT-APP-08〜11、UT-DRV-02 | ST-04、05 |
| REQ-06 Fault の維持 | UT-APP-12 | ST-06 |
| REQ-07 異常リセット | UT-MW-02、UT-APP-13、14 | — |
| REQ-08 電流の計測 | UT-APP-05 | — |
| REQ-09 状態名 | UT-APP-15 | ST-01〜07 |
| REQ-10 依存ルール・no_std | — | AT-01〜03、静的検査 |
| REQ-11 CSV 出力（C と一致） | UT-DRV-01、03 | ST-07 |

## 8. 実行環境と手順

| 項目 | 内容 |
|---|---|
| ローカル | WSL2 Ubuntu 24.04、rustup stable、cargo-llvm-cov 0.9 |
| CI | GitHub Actions `ci.yml` の `rust` ジョブ（ubuntu-24.04）。`main` への push と PR のたびに実行 |
| テストフレームワーク | Rust 標準のテストハーネス（外部クレート不要） |

```mermaid
flowchart LR
    A["just fmt-check"] --> B["just lint"] --> C["just test<br/>（32 件）"] --> D["just cov<br/>（llvm-cov 100%）"] --> E["just wave"] --> F["just docs"]
    F --> G["just nostd"] --> H["just parity"]
    C -.->|失敗| X["CI 失敗 → PR をマージ不可"]
    H -.->|差分あり| X
```

```sh
just all      # fmt-check → lint → test → cov → wave → docs
just nostd    # ベアメタル向けビルド（事前に rustup target add thumbv7em-none-eabihf）
just parity   # C 言語版との CSV 一致を確認
```

### テストコードのコメント

各テスト関数には、本書と同じ項目（ケース ID・目的・要求 / 技法・前提・手順・期待値）を rustdoc コメント（`///`）で書いている。
各 `mod tests` の先頭には、共通の前提条件と技法を `//!` で書いている。
`#[cfg(test)]` のモジュールは cargo doc の出力に含まれないため、これらのコメントはソースコード上で読む。

## 9. 既知の課題と今後の追加候補

| 内容 | 対応案 |
|---|---|
| Stop 中の `reset_fault()` / `stop()` を確かめる個別のケースがない | C 言語版と同時に追加する |
| 分岐カバレッジを計測していない | nightly ツールチェーンで `cargo llvm-cov --branch` を CI に追加する |
| テストのケース数が少ない入力範囲（ランプ幅や電流値） | `proptest` でランダムな入力に対し、「目標を行き過ぎない」「電圧が `[0, max]` に収まる」といった性質をまとめて検証する |
