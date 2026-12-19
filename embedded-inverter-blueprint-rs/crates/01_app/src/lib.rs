//! # inv_app — \[Application 層\] インバータ状態遷移・制御ループ統括
//!
//! Application 層が使うのは、すぐ下の Middleware 層 [`inv_middleware`]（制御の計算とインバータの入出力）と共通の部品 `inv_library` だけである。
//! HAL 層（`inv_hal` とその実装）は `Cargo.toml` に宣言していないため `use` できず、
//! 誤って参照するとコンパイルエラーになる（依存ルールの機械的な強制）。
//!
//! ## レイヤード構造と DIP
//!
//! ```mermaid
//! flowchart TB
//!     MAIN["app_main (bin)<br/>DI の組み立てのみ"]
//!     APP["01_app : inv_app<br/>InverterApp#lt;P: InverterPort#gt;<br/>Stop / Run / Fault"]
//!     subgraph L2["02_middleware : inv_middleware"]
//!         VF["ControlVf / OcFilter<br/>ランプ / V/f / 過電流判定（連続 N 回）"]
//!         IO["InverterIo#lt;H: HalInverter#gt;<br/>計測 / 指令 / 遮断"]
//!     end
//!     subgraph L3["03_hal"]
//!         HAL["inv_hal<br/>trait HalInverter"]
//!         SIMI["inv_hal_sim<br/>SimInverter"]
//!     end
//!     HW["04_hardware : inv_hardware_sim<br/>SimMotor"]
//!     LIB["library : inv_library<br/>数学関数"]
//!     MAIN -->|"InverterApp::new(InverterIo::new(SimInverter))"| APP
//!     MAIN --> IO
//!     MAIN --> SIMI
//!     APP --> VF
//!     APP --> IO
//!     IO --> HAL
//!     SIMI -.->|"impl"| HAL
//!     SIMI --> HW
//!     APP --> LIB
//!     VF --> LIB
//! ```
//!
//! ## 状態遷移図
//!
//! ```mermaid
//! stateDiagram-v2
//!     [*] --> Stop : new()
//!     Stop --> Run : start() 運転指令
//!     Run --> Run : ランプ加減速 / V/f 出力
//!     Run --> Stop : 停止指令後 周波数 0 Hz 到達 / gate_shutdown()
//!     Stop --> Fault : 過電流が OC_TRIP_COUNT 周期連続・ハードウェア遮断 / gate_shutdown()
//!     Run --> Fault : 過電流が OC_TRIP_COUNT 周期連続・ハードウェア遮断（最優先）/ gate_shutdown()
//!     Fault --> Stop : reset_fault()
//! ```
//!
//! Trace: SPEC-ARCH-003（`no_std`）
#![cfg_attr(not(test), no_std)]

pub mod control_task;
pub mod vector;

use inv_middleware::inverter_io::InverterPort;
use inv_middleware::{calc_voltage, is_overcurrent, ControlVf, OcFilter};

/// 制御パラメータ（`app_main` が middleware に直接依存せずに済むよう Application 層の公開 API として再エクスポート）
pub use inv_middleware::ControlConfig;

/// 動作中に変える設定値（`app_main` が middleware に直接依存せずに済むよう再エクスポート）
pub use inv_middleware::param::{ParamError, ParamRange};
pub use inv_middleware::VfParam;

/// 過電流でトリップするのに要る連続の周期数（テストや上位から middleware に直接依存せずに参照できるよう再エクスポート）
pub use inv_middleware::OC_TRIP_COUNT;

/// 過電流でトリップするのに要る、判定の連続の数を変えてよい範囲
///
/// Trace: SPEC-PARAM-003
pub fn oc_trip_count_range() -> ParamRange {
    OcFilter::trip_count_range()
}

/// インバータ状態
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InverterState {
    /// 停止（ゲート遮断）
    Stop,
    /// 運転（加減速・定速・減速停止中）
    Run,
    /// 異常停止（ゲート遮断、リセット待ち）
    Fault,
}

impl InverterState {
    /// CSV / ログ用の状態名（C 言語版の `app_state_name()` と同じ表記）
    ///
    /// Trace: SPEC-CMD-008
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::Stop => "STOP",
            Self::Run => "RUN",
            Self::Fault => "FAULT",
        }
    }
}

/// インバータアプリケーション（入出力をジェネリクスで注入する静的ディスパッチ）
#[derive(Debug)]
pub struct InverterApp<P: InverterPort> {
    /// 注入されたインバータの入出力（つなぐ HAL は、テストでは `FakeHal`、シミュレーションでは模擬インバータ）
    io: P,
    /// V/f 制御器（加減速ランプの状態）
    vf: ControlVf,
    /// 過電流の連続 N 回判定器
    oc_filter: OcFilter,
    /// 現在の状態
    state: InverterState,
    /// 運転指令中か（`start` で true、`stop` で false）
    run_cmd: bool,
    /// 最後に読み出した電流 \[A\]
    current_a: f64,
    /// 最後に出力した電圧指令 \[V\]
    voltage_v: f64,
}

impl<P: InverterPort> InverterApp<P> {
    /// インバータの入出力を注入して生成する（`Stop` 状態から開始）
    ///
    /// Trace: SPEC-CMD-001, SPEC-PROT-012
    pub const fn new(io: P, cfg: ControlConfig) -> Self {
        Self {
            io,
            vf: ControlVf::new(cfg),
            oc_filter: OcFilter::new(),
            state: InverterState::Stop,
            run_cmd: false,
            current_a: 0.0,
            voltage_v: 0.0,
        }
    }

    /// 運転指令を与える（`Fault` 中は無視）
    ///
    /// Trace: SPEC-CMD-002, SPEC-PROT-006
    pub fn start(&mut self, target_hz: f64) {
        if self.state == InverterState::Fault {
            return;
        }
        self.run_cmd = true;
        self.vf.set_target(target_hz);
    }

    /// 停止指令を与える（減速して 0 Hz で `Stop` へ遷移）
    ///
    /// Trace: SPEC-CMD-005
    pub fn stop(&mut self) {
        self.run_cmd = false;
        self.vf.set_target(0.0);
    }

    /// `Fault` をリセットして `Stop` へ戻す（`Fault` 以外では何もしない）
    ///
    /// Trace: SPEC-PROT-008
    pub fn reset_fault(&mut self) {
        if self.state != InverterState::Fault {
            return;
        }
        self.vf.reset();
        self.run_cmd = false;
        self.voltage_v = 0.0;
        self.state = InverterState::Stop;
    }

    /// 制御周期ごとの処理（電流計測 → 過電流（連続 N 回）とハードウェア遮断の判定 → 状態別処理）
    ///
    /// ## シーケンス図
    ///
    /// ```mermaid
    /// sequenceDiagram
    ///     participant Main as app_main (10ms周期)
    ///     participant App as inv_app InverterApp::tick
    ///     participant VF as inv_middleware ControlVf
    ///     participant IO as P: InverterPort (注入された入出力)
    ///     Main->>App: tick(dt_s)
    ///     App->>IO: measure()
    ///     IO-->>App: current_a / hw_tripped
    ///     App->>VF: is_overcurrent(current_a)
    ///     App->>VF: OcFilter::update(過電流か)
    ///     VF-->>App: oc_tripped（OC_TRIP_COUNT 周期連続で true）
    ///     alt oc_tripped またはハードウェア遮断 (最優先)
    ///         App->>VF: OcFilter::reset()
    ///         App->>IO: shutdown()
    ///         Note over App: state = Fault
    ///     else state == Run
    ///         App->>VF: ramp_step(dt_s)
    ///         VF-->>App: freq_hz
    ///         alt 停止指令かつ 0 Hz 到達
    ///             App->>IO: shutdown()
    ///             Note over App: state = Stop
    ///         else 運転継続
    ///             App->>VF: calc_voltage(freq_hz)
    ///             VF-->>App: voltage_v
    ///             App->>IO: output(voltage_v)
    ///         end
    ///     end
    /// ```
    ///
    /// Trace: SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012
    pub fn tick(&mut self, dt_s: f64) {
        // 遮断の記録を残さないよう、Fault 中も毎周期読む
        let input = self.io.measure();
        self.current_a = input.current_a;

        // 過電流保護は全状態に優先する（Fault 中は判定を繰り返さない）
        if self.state != InverterState::Fault {
            // 過電流が OC_TRIP_COUNT 周期続いたときだけトリップし、ノイズでの誤トリップを防ぐ
            let oc_tripped = self
                .oc_filter
                .update(is_overcurrent(self.vf.config(), self.current_a));
            if input.hw_tripped || oc_tripped {
                self.state = InverterState::Fault;
                self.run_cmd = false;
                self.vf.reset();
                self.oc_filter.reset();
                self.shutdown_output();
                return;
            }
        }

        match self.state {
            InverterState::Stop => {
                if self.run_cmd {
                    self.state = InverterState::Run;
                    self.handle_run(dt_s);
                }
            }
            InverterState::Run => self.handle_run(dt_s),
            InverterState::Fault => {
                // ゲート遮断を維持し、reset_fault() を待つ
            }
        }
    }

    /// `Run` 状態の処理（ランプ → V/f 出力 → 0 Hz 到達で `Stop`）
    ///
    /// Trace: SPEC-CMD-003, SPEC-CMD-006, SPEC-VF-004
    fn handle_run(&mut self, dt_s: f64) {
        let freq_hz = self.vf.ramp_step(dt_s);
        if !self.run_cmd && freq_hz <= 0.0 {
            self.state = InverterState::Stop;
            self.shutdown_output();
            return;
        }
        self.voltage_v = calc_voltage(self.vf.config(), freq_hz);
        self.io.output(self.voltage_v);
    }

    /// 出力を停止し、ゲートを遮断する
    ///
    /// Trace: SPEC-CMD-006, SPEC-PROT-003
    fn shutdown_output(&mut self) {
        self.voltage_v = 0.0;
        self.io.shutdown();
    }

    /// 現在の状態
    ///
    /// Trace: SPEC-CMD-007
    pub const fn state(&self) -> InverterState {
        self.state
    }

    /// 出力周波数 \[Hz\]
    ///
    /// Trace: SPEC-CMD-007
    pub const fn freq_hz(&self) -> f64 {
        self.vf.freq_hz()
    }

    /// 出力電圧指令 \[V\]
    ///
    /// Trace: SPEC-CMD-007
    pub const fn voltage_v(&self) -> f64 {
        self.voltage_v
    }

    /// 直近の計測電流 \[A\]
    ///
    /// Trace: SPEC-CMD-007
    pub const fn current_a(&self) -> f64 {
        self.current_a
    }

    /// 目標周波数 \[Hz\]
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn target_hz(&self) -> f64 {
        self.vf.target_hz()
    }

    /// 運転指令中か
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn run_cmd(&self) -> bool {
        self.run_cmd
    }

    /// 過電流の判定が続いた回数
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn oc_count(&self) -> u32 {
        self.oc_filter.count()
    }

    /// 制御パラメータの今の値
    ///
    /// Trace: SPEC-PARAM-001
    pub const fn param(&self, id: VfParam) -> f64 {
        self.vf.config().param(id)
    }

    /// 制御パラメータを変えてよい範囲と条件
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-003
    pub const fn param_range(&self, id: VfParam) -> ParamRange {
        self.vf.param_range(id)
    }

    /// 制御パラメータを 1 つ変える（`Stop` のときだけの値は、`Run` と `Fault` の間は断る）
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003
    pub fn set_param(&mut self, id: VfParam, value: f64) -> Result<(), ParamError> {
        let stopped = self.state == InverterState::Stop;
        self.vf.set_param(id, value, stopped)
    }

    /// 過電流でトリップするのに要る、判定の連続の数
    ///
    /// Trace: SPEC-PARAM-001
    pub const fn oc_trip_count(&self) -> u32 {
        self.oc_filter.trip_count()
    }

    /// 過電流でトリップするのに要る、判定の連続の数を変える（`Stop` のときだけ）
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-003
    pub fn set_oc_trip_count(&mut self, value: f64) -> Result<(), ParamError> {
        let stopped = self.state == InverterState::Stop;
        self.oc_filter.set_trip_count(value, stopped)
    }

    /// 注入した入出力への参照
    pub const fn io(&self) -> &P {
        &self.io
    }

    /// 注入した入出力への可変参照（main が、つないだ HAL の実装で模擬モータを進めるためなどに使う）
    pub fn io_mut(&mut self) -> &mut P {
        &mut self.io
    }
}

#[cfg(test)]
mod tests {
    //! Application 層のコンポーネントテスト（UT-APP-01〜27）
    //!
    //! - テスト構成: HAL の実装の代わりに [`FakeHal`] を注入し、HAL の呼び出し回数と最後の引数まで検証する
    //! - 共通の前提: 標準パラメータ（4.0 V/Hz、200 V、50 Hz/s、15 A）、周期 `DT` = 0.01 s、開始時は `Stop`・電流 0 A、
    //!   過電流でトリップする連続の周期数 `N` = `OC_TRIP_COUNT` = 3
    //! - 浮動小数の比較: `assert_close`（|実測 − 期待| < 1e-9）
    //! - 技法: 状態遷移テスト（T0〜T7）とデシジョンテーブル（R1〜R7）（テスト設計書 4.2・4.3 節）
    //! - テストケース ID（UT-xx-nn）は `docs/design/test-design.md`、仕様 ID（SPEC-xx-nnn）は `spec/usdm/*.yaml` と対応する。
    //! - 各テストの doc コメントに、目的・技法・前提・手順・期待値と、検証する仕様（Verifies）を書く。

    use super::*;
    use inv_hal::HalInverter;
    use inv_middleware::inverter_io::InverterIo;

    /// テストの制御周期 [s]（1 周期のランプ幅 = 0.5 Hz）
    const DT: f64 = 0.01;

    /// 過電流でトリップするのに要る連続の周期数（`OC_TRIP_COUNT` = 3）
    const N: usize = inv_middleware::OC_TRIP_COUNT as usize;

    /// HAL のテストダブル（Fake）。呼び出しを記録し、`read_current_a` が返す電流をテストから設定できる
    #[derive(Debug, Default)]
    struct FakeHal {
        /// `read_current_a()` が返す電流 [A]（テストで設定する入力）
        current_a: f64,
        /// 最後に `set_pwm_voltage` へ渡された電圧 [V]（未呼び出しは `None`）
        last_voltage_v: Option<f64>,
        /// `set_pwm_voltage` の呼び出し回数
        pwm_calls: usize,
        /// `gate_shutdown` の呼び出し回数
        shutdown_calls: usize,
        /// ハードウェアの遮断信号が続いているか（テストで設定する入力）
        hw_input: bool,
        /// ハードウェアの遮断の記録
        hw_latched: bool,
    }

    impl HalInverter for FakeHal {
        fn set_pwm_voltage(&mut self, voltage_v: f64) {
            self.last_voltage_v = Some(voltage_v);
            self.pwm_calls += 1;
        }
        fn read_current_a(&self) -> f64 {
            self.current_a
        }
        fn gate_shutdown(&mut self) {
            self.shutdown_calls += 1;
        }
        fn poll_hw_trip(&mut self) -> bool {
            let tripped = self.hw_latched || self.hw_input;
            self.hw_latched = self.hw_input;
            tripped
        }
    }

    /// `FakeHal` を注入し、標準パラメータで生成したテスト対象（各テストで新しく作る）
    fn app() -> InverterApp<InverterIo<FakeHal>> {
        InverterApp::new(
            InverterIo::new(FakeHal::default()),
            ControlConfig {
                v_per_hz: 4.0,
                max_voltage_v: 200.0,
                accel_rate_hz_s: 50.0,
                oc_threshold_a: 15.0,
            },
        )
    }

    /// 制御周期を `n` 回進める（`app.tick(DT)` を `n` 回呼ぶ）
    fn tick(app: &mut InverterApp<InverterIo<FakeHal>>, n: usize) {
        for _ in 0..n {
            app.tick(DT);
        }
    }

    /// 浮動小数を許容誤差 1e-9 で比較する（失敗時は期待値と実測値を表示）
    fn assert_close(actual: f64, expected: f64) {
        assert!(
            (actual - expected).abs() < 1e-9,
            "expected {expected}, got {actual}"
        );
    }

    // ---- 初期状態 ----
    /// UT-APP-01 生成直後は Stop・0 Hz
    ///
    /// - **目的**: 起動直後に運転状態にならない（安全側で始まる）ことを確認する。
    /// - **技法**: 状態遷移テスト（初期状態）
    /// - **前提**: `app()` 直後
    /// - **期待値**:
    ///   - `state()` = `Stop`
    ///   - `freq_hz()` = 0.0 Hz
    /// - **Verifies**: SPEC-CMD-001
    #[test]
    fn initial_state_is_stop() {
        let a = app();
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
    }

    /// UT-APP-02 運転指令がなければ Stop のまま PWM を出さない
    ///
    /// - **目的**: 運転指令なしに出力が出ないことを確認する。
    /// - **技法**: 状態遷移テスト（T0: Stop → Stop）・デシジョンテーブル R3
    /// - **前提**: Stop、電流 0 A、運転指令なし
    /// - **手順**:
    ///   1. 5 周期進める
    /// - **期待値**:
    ///   - `state()` = `Stop`
    ///   - `pwm_calls` = 0
    /// - **Verifies**: SPEC-CMD-004
    #[test]
    fn stop_without_command_does_nothing() {
        let mut a = app();
        tick(&mut a, 5);
        assert_eq!(a.state(), InverterState::Stop);
        assert_eq!(a.io().hal().pwm_calls, 0);
    }

    // ---- 通常運転 ----
    /// UT-APP-03 運転指令を受けた周期のうちに Run になり V/f 出力を始める
    ///
    /// - **目的**: Stop → Run の遷移と、同じ周期にランプ・V/f 演算・PWM 出力まで行うこと（ADR-5）を確認する。
    /// - **技法**: 状態遷移テスト（T1: Stop → Run）・デシジョンテーブル R4
    /// - **前提**: Stop
    /// - **手順**:
    ///   1. `start(50.0)`
    ///   2. 1 周期進める
    /// - **期待値**:
    ///   - `state()` = `Run`、`freq_hz()` = 0.5 Hz
    ///   - `last_voltage_v` = 2.0 V（0.5 Hz × 4 V/Hz）
    ///   - `voltage_v()` = 2.0 V
    /// - **Verifies**: SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-007, SPEC-VF-004
    #[test]
    fn start_transitions_to_run_and_outputs_vf() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
        assert_close(a.io().hal().last_voltage_v.unwrap(), 2.0);
        assert_close(a.voltage_v(), 2.0);
    }

    /// UT-APP-04 目標周波数に到達し、電圧は上限でクリップされる
    ///
    /// - **目的**: 加速完了後の定速運転で、周波数が目標を保ち、電圧が 200 V に制限されることを確認する。
    /// - **技法**: 状態遷移テスト（T2: Run → Run）・デシジョンテーブル R5
    /// - **前提**: Stop、`start(50.0)`
    /// - **手順**:
    ///   1. 120 周期進める（到達に必要な 100 周期より多い）
    /// - **期待値**:
    ///   - `state()` = `Run`、`freq_hz()` = 50.0 Hz
    ///   - `last_voltage_v` = 200.0 V
    ///   - `shutdown_calls` = 0
    /// - **Verifies**: SPEC-VF-002, SPEC-VF-004, SPEC-VF-005
    #[test]
    fn run_reaches_target_with_clipped_voltage() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 120);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 50.0);
        assert_close(a.io().hal().last_voltage_v.unwrap(), 200.0);
        assert_eq!(a.io().hal().shutdown_calls, 0);
    }

    /// UT-APP-05 電流は毎周期 HAL から読み出される
    ///
    /// - **目的**: 過電流保護の前提として、電流がどの状態でも周期ごとに計測されることを確認する。
    /// - **技法**: 正常系
    /// - **前提**: Stop、Fake の電流 = 3.5 A
    /// - **手順**:
    ///   1. 1 周期進める
    /// - **期待値**:
    ///   - `current_a()` = 3.5 A
    /// - **Verifies**: SPEC-PROT-001, SPEC-CMD-007
    #[test]
    fn current_is_sampled_every_tick() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 3.5;
        tick(&mut a, 1);
        assert_close(a.current_a(), 3.5);
    }

    // ---- 停止遷移 ----
    /// UT-APP-06 停止指令で減速し、0 Hz 到達で Stop になってゲートを遮断する
    ///
    /// - **目的**: 停止指令ですぐに出力を切らず減速すること、0 Hz に達した周期で Stop とゲート遮断を行うことを確認する。
    /// - **技法**: 状態遷移テスト（T2 減速中、T3: Run → Stop）・デシジョンテーブル R6、R7
    /// - **前提**: `start(10.0)` で 20 周期運転し、10 Hz に到達済み
    /// - **手順**:
    ///   1. `stop()`
    ///   2. 1 周期進める（減速中の確認）
    ///   3. さらに 19 周期進める（10 Hz ÷ 0.5 Hz = 20 周期で 0 Hz）
    /// - **期待値**:
    ///   - 手順 2 の後: `Run`、9.5 Hz、`shutdown_calls` = 0
    ///   - 手順 3 の後: `Stop`、0.0 Hz、`voltage_v()` = 0.0 V、`shutdown_calls` = 1
    /// - **Verifies**: SPEC-CMD-005, SPEC-CMD-006
    #[test]
    fn stop_command_decelerates_then_stops_with_gate_shutdown() {
        let mut a = app();
        a.start(10.0);
        tick(&mut a, 20);
        assert_close(a.freq_hz(), 10.0);

        a.stop();
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run); // 減速中は Run
        assert_close(a.freq_hz(), 9.5);
        assert_eq!(a.io().hal().shutdown_calls, 0);

        tick(&mut a, 19); // 0 Hz 到達
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
        assert_close(a.voltage_v(), 0.0);
        assert_eq!(a.io().hal().shutdown_calls, 1);
    }

    /// UT-APP-07 停止後に再び運転を開始できる
    ///
    /// - **目的**: Run → Stop → Run の往復で、内部状態（run_cmd・ランプ）が残らず再起動できることを確認する。
    /// - **技法**: 状態遷移テスト（T1 → T3 → T1 の遷移列）
    /// - **前提**: `start(1.0)` で 2 周期（1.0 Hz）
    /// - **手順**:
    ///   1. `stop()` して 2 周期（0 Hz に到達し Stop）
    ///   2. `start(1.0)` して 1 周期
    /// - **期待値**:
    ///   - 手順 1 の後: `Stop`
    ///   - 手順 2 の後: `Run`
    /// - **Verifies**: SPEC-CMD-002, SPEC-CMD-006
    #[test]
    fn can_restart_after_stop() {
        let mut a = app();
        a.start(1.0);
        tick(&mut a, 2);
        a.stop();
        tick(&mut a, 2);
        assert_eq!(a.state(), InverterState::Stop);

        a.start(1.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
    }

    // ---- 過電流トリップ ----
    /// UT-APP-08 運転中の過電流が N 周期続くと Fault になり、その周期に PWM を出さない
    ///
    /// - **目的**: 過電流が N（= 3）周期続くまでは運転を続け、N 周期目のうちにゲートを遮断して、その周期に PWM 指令を出さないこと（保護処理が状態別処理より優先されること）を確認する。安全上もっとも重要なケース。
    /// - **技法**: 状態遷移テスト（T5: Run → Fault）・デシジョンテーブル R1、R8・境界値分析（連続 N − 1 回 / N 回）
    /// - **前提**: `start(50.0)` で 10 周期運転（5 Hz）
    /// - **手順**:
    ///   1. Fake の電流を 20 A にして N − 1 = 2 周期進める。この時点の `pwm_calls` を記録
    ///   2. 1 周期進める（連続 N 周期目）
    /// - **期待値**:
    ///   - 手順 1 の後: `Run` のまま、`shutdown_calls` = 0、`pwm_calls` は毎周期増える（計 12 回）
    ///   - 手順 2 の後: `state()` = `Fault`
    ///   - `shutdown_calls` = 1
    ///   - `pwm_calls` が増えていない
    ///   - `voltage_v()` = 0.0 V、`freq_hz()` = 0.0 Hz（ランプはリセット）
    /// - **Verifies**: SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-011
    #[test]
    fn overcurrent_trips_after_n_consecutive_ticks() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);

        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N - 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_eq!(a.io().hal().shutdown_calls, 0);
        assert_eq!(a.io().hal().pwm_calls, 10 + (N - 1));
        let pwm_before = a.io().hal().pwm_calls;

        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);
        assert_eq!(a.io().hal().pwm_calls, pwm_before); // 同一周期で PWM を出さない
        assert_close(a.voltage_v(), 0.0);
        assert_close(a.freq_hz(), 0.0);
    }

    /// UT-APP-09 負方向の過電流でもトリップする
    ///
    /// - **目的**: 電流の符号によらず（絶対値で）保護が働くことを、Application 層の結合で確認する。
    /// - **技法**: 状態遷移テスト（T5: Run → Fault）・同値分割（負の過電流）
    /// - **前提**: `start(50.0)` で 5 周期運転
    /// - **手順**:
    ///   1. Fake の電流を −20 A にする
    ///   2. N = 3 周期進める
    /// - **期待値**:
    ///   - `state()` = `Fault`
    ///   - `shutdown_calls` = 1
    /// - **Verifies**: SPEC-PROT-002, SPEC-PROT-003
    #[test]
    fn negative_overcurrent_also_trips() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 5);
        a.io_mut().hal_mut().current_a = -20.0;
        tick(&mut a, N);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);
    }

    /// UT-APP-10 停止中の過電流でもトリップする
    ///
    /// - **目的**: 運転していない Stop でも過電流を検出して Fault にすることを確認する。
    /// - **技法**: 状態遷移テスト（T4: Stop → Fault）・デシジョンテーブル R1
    /// - **前提**: Stop、運転指令なし
    /// - **手順**:
    ///   1. Fake の電流を 16 A にする
    ///   2. N = 3 周期進める
    /// - **期待値**:
    ///   - `state()` = `Fault`
    ///   - `shutdown_calls` = 1
    /// - **Verifies**: SPEC-PROT-003
    #[test]
    fn overcurrent_in_stop_also_trips() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 16.0;
        tick(&mut a, N);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);
    }

    /// UT-APP-11 しきい値ちょうど（15.0 A）ではトリップしない
    ///
    /// - **目的**: 判定が「>」であることを Application 層の結合でも確認し、しきい値ちょうどでの誤トリップを防ぐ（C 言語版は UT-APP-17 で RUN 中に確かめる）。
    /// - **技法**: 境界値分析（しきい値ちょうど）・状態遷移テスト（T0: Stop → Stop）
    /// - **前提**: Stop、運転指令なし
    /// - **手順**:
    ///   1. Fake の電流を 15.0 A にする
    ///   2. 1 周期進める
    /// - **期待値**:
    ///   - `state()` = `Stop` のまま
    /// - **Verifies**: SPEC-PROT-002
    #[test]
    fn current_at_threshold_does_not_trip() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 15.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Stop);
    }

    /// UT-APP-12 Fault 中は運転指令を無視し、出力停止を維持する
    ///
    /// - **目的**: 異常リセットなしに再起動できないこと、Fault 中に PWM を出さず、遮断も重複して呼ばないことを確認する。
    /// - **技法**: 状態遷移テスト（T6: Fault → Fault、無効遷移: Fault 中の `start`）・デシジョンテーブル R2
    /// - **前提**: 電流 20 A で N = 3 周期進めて Fault（`shutdown_calls` = 1）
    /// - **手順**:
    ///   1. Fake の電流を 0 A に戻す
    ///   2. `start(50.0)`
    ///   3. 10 周期進める
    /// - **期待値**:
    ///   - `state()` = `Fault` のまま
    ///   - `pwm_calls` = 0
    ///   - `shutdown_calls` = 1 のまま（重複して呼ばない）
    /// - **Verifies**: SPEC-PROT-006, SPEC-PROT-007
    #[test]
    fn fault_holds_output_off_and_ignores_start() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N);
        a.io_mut().hal_mut().current_a = 0.0;

        a.start(50.0);
        tick(&mut a, 10);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().pwm_calls, 0);
        assert_eq!(a.io().hal().shutdown_calls, 1); // 再遮断はしない
    }

    // ---- Fault リセット ----
    /// UT-APP-13 異常リセットで Stop に戻り、再び運転できる
    ///
    /// - **目的**: Fault → Stop の復帰と、復帰後にランプが 0 Hz から正常に再開することを確認する。
    /// - **技法**: 状態遷移テスト（T4 → T7 → T1 の遷移列）
    /// - **前提**: 電流 20 A で N = 3 周期進めて Fault、その後電流を 0 A に戻す
    /// - **手順**:
    ///   1. `reset_fault()`
    ///   2. `start(50.0)` して 1 周期
    /// - **期待値**:
    ///   - 手順 1 の後: `Stop`
    ///   - 手順 2 の後: `Run`、0.5 Hz（0 Hz から再加速）
    /// - **Verifies**: SPEC-PROT-008
    #[test]
    fn reset_fault_returns_to_stop() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N);
        a.io_mut().hal_mut().current_a = 0.0;

        a.reset_fault();
        assert_eq!(a.state(), InverterState::Stop);

        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
    }

    /// UT-APP-14 Fault 以外での異常リセットは何もしない
    ///
    /// - **目的**: 運転中に誤って異常リセットを呼んでも、運転状態やランプが乱れないことを確認する。
    /// - **技法**: 状態遷移テスト（無効遷移: Run 中の `reset_fault`）
    /// - **前提**: `start(50.0)` で 10 周期運転（5 Hz）
    /// - **手順**:
    ///   1. `reset_fault()`
    /// - **期待値**:
    ///   - `state()` = `Run` のまま
    ///   - `freq_hz()` = 5.0 Hz のまま（ランプがリセットされない）
    /// - **Verifies**: SPEC-PROT-008
    #[test]
    fn reset_fault_is_ignored_when_not_faulted() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);
        a.reset_fault();
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 5.0);
    }

    // ---- 状態名 ----
    /// UT-APP-15 状態名は C 言語版と同じ表記
    ///
    /// - **目的**: シミュレーション CSV の state 列を C 言語版と一致させる（`just parity` の前提）。範囲外の値は enum のため存在せず、テスト不要。
    /// - **技法**: 同値分割（有効な 3 状態）
    /// - **手順**:
    ///   1. `as_str()` を `Stop`、`Run`、`Fault` で呼ぶ
    /// - **期待値**:
    ///   - `"STOP"`、`"RUN"`、`"FAULT"`
    /// - **Verifies**: SPEC-CMD-008
    #[test]
    fn state_names_match_c_version() {
        assert_eq!(InverterState::Stop.as_str(), "STOP");
        assert_eq!(InverterState::Run.as_str(), "RUN");
        assert_eq!(InverterState::Fault.as_str(), "FAULT");
    }

    // ---- Stop 中の無効な指令 ----
    /// UT-APP-16 Stop 中の異常リセットは何もしない
    ///
    /// - **目的**: 停止中に異常リセットを呼んでも状態・出力が変わらず、受け付け済みの運転指令も取り消されないことを確認する（C 言語版 UT-APP-15 と同じケース）。
    /// - **技法**: 状態遷移テスト（無効遷移: Stop 中の `reset_fault`）・デシジョンテーブル R3、R4
    /// - **前提**: Stop、電流 0 A、運転指令なし
    /// - **手順**:
    ///   1. `reset_fault()` して 5 周期進める
    ///   2. `start(50.0)` の直後（まだ Stop）に `reset_fault()` して 1 周期進める
    /// - **期待値**:
    ///   - 手順 1 の後: `Stop` のまま、`freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V、`pwm_calls` = 0、`shutdown_calls` = 0
    ///   - 手順 2 の後: `Run`、0.5 Hz（運転指令が残っている）
    /// - **Verifies**: SPEC-PROT-008
    #[test]
    fn reset_fault_is_ignored_in_stop() {
        let mut a = app();
        a.reset_fault();
        tick(&mut a, 5);
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
        assert_close(a.voltage_v(), 0.0);
        assert_eq!(a.io().hal().pwm_calls, 0);
        assert_eq!(a.io().hal().shutdown_calls, 0);

        a.start(50.0);
        a.reset_fault();
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
    }

    /// UT-APP-17 Stop 中の停止指令は何もしない
    ///
    /// - **目的**: 停止中に停止指令を与えても Stop を維持し、PWM 出力もゲート遮断も指令しないことを確認する（C 言語版 UT-APP-16 と同じケース）。
    /// - **技法**: 状態遷移テスト（無効遷移: Stop 中の `stop`）・デシジョンテーブル R3
    /// - **前提**: Stop、電流 0 A、運転指令なし
    /// - **手順**:
    ///   1. `stop()`
    ///   2. 5 周期進める
    /// - **期待値**:
    ///   - `state()` = `Stop` のまま
    ///   - `freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V
    ///   - `pwm_calls` = 0、`shutdown_calls` = 0
    /// - **Verifies**: SPEC-CMD-004
    #[test]
    fn stop_is_ignored_in_stop() {
        let mut a = app();
        a.stop();
        tick(&mut a, 5);
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
        assert_close(a.voltage_v(), 0.0);
        assert_eq!(a.io().hal().pwm_calls, 0);
        assert_eq!(a.io().hal().shutdown_calls, 0);
    }

    // ---- ハードウェアの遮断 ----
    /// UT-APP-18 ハードウェアが遮断したら、電流によらず Fault になる
    ///
    /// - **目的**: 電流の計測値がしきい値より低くても、ハードウェアの遮断を見落とさず、運転を続けないことを確認する。
    /// - **技法**: 状態遷移テスト（T4: Stop → Fault、T5: Run → Fault）・デシジョンテーブル R1
    /// - **前提**: 電流 0 A。遮断信号はすぐに戻り、記録だけが残っている
    /// - **手順**:
    ///   1. Stop で遮断を記録し、1 周期進める
    ///   2. 別のインスタンスを `start(50.0)` で 10 周期運転してから遮断を記録し、1 周期進める
    /// - **期待値**:
    ///   - どちらも `Fault`、`shutdown_calls` = 1、`freq_hz()` = 0.0 Hz、`voltage_v()` = 0.0 V
    ///   - 手順 2 の最後の周期に PWM を出さない
    /// - **Verifies**: SPEC-PROT-009
    #[test]
    fn hardware_trip_causes_fault() {
        for run_ticks in [0, 10] {
            let mut a = app();
            if run_ticks > 0 {
                a.start(50.0);
            }
            tick(&mut a, run_ticks);
            let pwm_before = a.io().hal().pwm_calls;
            a.io_mut().hal_mut().hw_latched = true;
            tick(&mut a, 1);
            assert_eq!(a.state(), InverterState::Fault);
            assert_eq!(a.io().hal().shutdown_calls, 1);
            assert_eq!(a.io().hal().pwm_calls, pwm_before);
            assert_close(a.freq_hz(), 0.0);
            assert_close(a.voltage_v(), 0.0);
        }
    }

    /// UT-APP-19 原因が続いている間は、異常リセットをしても Fault に戻る
    ///
    /// - **目的**: 短絡などが直っていないのに運転を再開しないことと、直れば復帰できることを確認する。
    /// - **技法**: 状態遷移テスト（T4 → T7 の繰り返し）
    /// - **前提**: 遮断信号が続いていて Fault
    /// - **手順**:
    ///   1. `reset_fault()`、`start(50.0)` の後、1 周期進める
    ///   2. 遮断信号を戻して 1 周期進めてから、`reset_fault()`、`start(50.0)`、1 周期進める
    /// - **期待値**:
    ///   - 手順 1: `Fault`、`pwm_calls` = 0
    ///   - 手順 2: `Run`（Fault 中に記録が消えている）
    /// - **Verifies**: SPEC-PROT-009
    #[test]
    fn hardware_trip_persists_until_cause_is_removed() {
        let mut a = app();
        a.io_mut().hal_mut().hw_input = true;
        tick(&mut a, 1);
        a.reset_fault();
        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().pwm_calls, 0);

        a.io_mut().hal_mut().hw_input = false;
        tick(&mut a, 1);
        a.reset_fault();
        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
    }

    /// UT-APP-20 電流が NaN の状態が N 周期続いたら Fault になり、測れるようになれば復帰できる
    ///
    /// - **目的**: 電流が分からないまま運転を続けないことと、NaN が内部に残らず復帰できることを確認する。
    /// - **技法**: 状態遷移テスト（T5: Run → Fault、T7 → T4: Stop → Fault、T7 → T1）
    /// - **前提**: `start(50.0)` で 10 周期運転、電流 0 A
    /// - **手順**:
    ///   1. Fake の電流を NaN にして N = 3 周期進める
    ///   2. 異常リセットだけを出して N = 3 周期進める
    ///   3. 電流を 0 A に戻し、異常リセットと運転指令を出して 1 周期進める
    /// - **期待値**:
    ///   - 手順 1: `Fault`、0 Hz・0 V、`gate_shutdown` の呼び出し 1 回、`set_pwm_voltage` は N − 1 = 2 周期分だけ増える（12 回）
    ///   - 手順 2: `Fault`（Stop でも検出する）
    ///   - 手順 3: `Run`、周波数 = 0.5 Hz
    /// - **Verifies**: SPEC-PROT-010, SPEC-PROT-008
    #[test]
    fn nan_current_causes_fault_and_can_recover() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);
        assert_eq!(a.state(), InverterState::Run);

        a.io_mut().hal_mut().current_a = f64::NAN;
        tick(&mut a, N);
        assert_eq!(a.state(), InverterState::Fault);
        assert_close(a.freq_hz(), 0.0);
        assert_close(a.voltage_v(), 0.0);
        assert_eq!(a.io().hal().shutdown_calls, 1);
        assert_eq!(a.io().hal().pwm_calls, 10 + (N - 1));

        a.reset_fault();
        assert_eq!(a.state(), InverterState::Stop);
        tick(&mut a, N);
        assert_eq!(a.state(), InverterState::Fault);

        a.io_mut().hal_mut().current_a = 0.0;
        a.reset_fault();
        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
    }

    // ---- 過電流の連続 N 回判定（ノイズでの誤トリップ防止） ----
    /// UT-APP-21 途切れ途切れの過電流ではトリップしない
    ///
    /// - **目的**: 過電流が N − 1 周期続いた後に正常値に戻ると連続の数が 0 に戻り、計測ノイズで Fault にならないことを確認する。
    /// - **技法**: 境界値分析（連続 N − 1 回）・状態遷移テスト（T2: Run → Run、T5: Run → Fault）・デシジョンテーブル R8
    /// - **前提**: `start(50.0)` で 10 周期運転（5 Hz）
    /// - **手順**:
    ///   1. 20 A で N − 1 = 2 周期、0 A で 1 周期、20 A で N − 1 = 2 周期進める
    ///   2. 20 A のまま 1 周期進める
    /// - **期待値**:
    ///   - 手順 1 の後: `Run` のまま、`shutdown_calls` = 0、`pwm_calls` は毎周期増える（計 15 回）
    ///   - 手順 2 の後: `Fault`、`shutdown_calls` = 1
    /// - **Verifies**: SPEC-PROT-011, SPEC-PROT-012
    #[test]
    fn intermittent_overcurrent_does_not_trip() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);

        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N - 1);
        a.io_mut().hal_mut().current_a = 0.0;
        tick(&mut a, 1);
        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N - 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_eq!(a.io().hal().shutdown_calls, 0);
        assert_eq!(a.io().hal().pwm_calls, 10 + (N - 1) + 1 + (N - 1));

        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);
    }

    /// UT-APP-22 Fault への遷移で連続の数を 0 に戻し、リセット後は数え直す
    ///
    /// - **目的**: ハードウェアの遮断で Fault になったときも連続の数が残らず、異常リセット後の過電流は 1 から数え直すことを確認する。
    /// - **技法**: 状態遷移テスト（T5: Run → Fault、T7: Fault → Stop、T4: Stop → Fault）
    /// - **前提**: `start(50.0)` で 10 周期運転（5 Hz）
    /// - **手順**:
    ///   1. 20 A で N − 1 = 2 周期進め、遮断の記録を付けて 1 周期進める
    ///   2. 異常リセットし、20 A のまま N − 1 = 2 周期進める
    ///   3. 1 周期進める
    /// - **期待値**:
    ///   - 手順 1 の後: `Fault`（ハードウェアの遮断は連続を待たない）、`shutdown_calls` = 1
    ///   - 手順 2 の後: `Stop` のまま（連続の数は 0 から数え直している）
    ///   - 手順 3 の後: `Fault`、`shutdown_calls` = 2
    /// - **Verifies**: SPEC-PROT-012, SPEC-PROT-009
    #[test]
    fn fault_transition_clears_overcurrent_count() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);

        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N - 1);
        a.io_mut().hal_mut().hw_latched = true;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);

        a.reset_fault();
        tick(&mut a, N - 1);
        assert_eq!(a.state(), InverterState::Stop);

        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 2);
    }
    /// UT-APP-25 下げた過電流しきい値と判定回数で Fault になる
    ///
    /// - **目的**: 変えた保護の値が、実際の判定に使われることを確認する。
    /// - **技法**: 境界値分析（下げたしきい値 10 A に対する 10・11 A）
    /// - **前提**: `Stop`、電流 0 A
    /// - **手順**:
    ///   1. `Stop` のまま、しきい値を 10 A、判定回数を 2 回にする
    ///   2. 50 Hz で運転し、10 A を 5 周期流す
    ///   3. 11 A を 1 周期流し、もう 1 周期流す
    /// - **期待値**:
    ///   - 手順 1: どちらも受け付け、読み出した値も同じ
    ///   - 手順 2: `Run` のまま。目標は 50 Hz、運転指令あり
    ///   - 手順 3: 1 周期目は `Run`、2 周期目で `Fault` になりゲートを遮断する
    /// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-003, SPEC-PARAM-006
    #[test]
    fn trips_with_tightened_protection() {
        let mut a = app();
        assert_eq!(a.set_param(VfParam::OcThreshold, 10.0), Ok(()));
        assert_eq!(a.set_oc_trip_count(2.0), Ok(()));
        assert_close(a.param(VfParam::OcThreshold), 10.0);
        assert_eq!(a.oc_trip_count(), 2);
        a.start(50.0);
        a.io_mut().hal_mut().current_a = 10.0;
        tick(&mut a, 5);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.target_hz(), 50.0);
        assert!(a.run_cmd());
        a.io_mut().hal_mut().current_a = 11.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().shutdown_calls, 1);
    }

    /// UT-APP-26 Run と Fault の間は保護の値を変えられず、状態も変わらない
    ///
    /// - **目的**: 設定値の操作で、運転中の保護の条件が変わったり、`Fault` が解除されたりしないことを確認する。
    /// - **技法**: 状態遷移テスト（`Run`・`Fault` での無効な操作）
    /// - **前提**: 50 Hz で運転中
    /// - **手順**:
    ///   1. しきい値 10 A と判定回数 2 回を指定する
    ///   2. 20 A を N = 3 周期流して `Fault` にし、しきい値 10 A と、加減速 100 Hz/s を指定する
    /// - **期待値**:
    ///   - 手順 1: `NotStopped`。範囲には「`Stop` のときだけ」の印が付いている
    ///   - 手順 2: しきい値は `NotStopped`、加減速は受け付ける。状態は `Fault` のまま、PWM は出ない
    /// - **Verifies**: SPEC-PARAM-003
    #[test]
    fn protection_is_locked_while_running_and_faulted() {
        let locked = Err(ParamError::NotStopped);
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 1);
        assert!(a.param_range(VfParam::OcThreshold).stop_only);
        assert!(oc_trip_count_range().stop_only);
        assert_eq!(a.set_param(VfParam::OcThreshold, 10.0), locked);
        assert_eq!(a.set_oc_trip_count(2.0), locked);

        a.io_mut().hal_mut().current_a = 20.0;
        tick(&mut a, N);
        assert_eq!(a.state(), InverterState::Fault);
        let pwm = a.io().hal().pwm_calls;
        assert_eq!(a.set_param(VfParam::OcThreshold, 10.0), locked);
        assert_eq!(a.set_param(VfParam::AccelRate, 100.0), Ok(()));
        tick(&mut a, 3);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.io().hal().pwm_calls, pwm);
    }

    /// UT-APP-27 設定値を変え続けても、過電流のトリップは遅れない
    ///
    /// - **目的**: 判定が続いた回数が変更で 0 に戻らず、判定回数を途中で下げれば早く止まることを確認する。
    /// - **技法**: 状態遷移テスト
    /// - **前提**: `Stop`（`Stop` でも過電流の判定は行う）
    /// - **手順**:
    ///   1. 20 A を 2 周期流す間、周期ごとにしきい値 15 A と判定回数 3 回を指定し直す
    ///   2. 判定回数を 1 回に下げ、もう 1 周期流す
    /// - **期待値**:
    ///   - 手順 1: `Stop` のまま、判定が続いた回数は 2
    ///   - 手順 2: `Fault`
    /// - **Verifies**: SPEC-PARAM-003, SPEC-PROT-011
    #[test]
    fn changing_parameters_does_not_delay_trip() {
        let mut a = app();
        a.io_mut().hal_mut().current_a = 20.0;
        for _ in 0..2 {
            tick(&mut a, 1);
            assert_eq!(a.set_param(VfParam::OcThreshold, 15.0), Ok(()));
            assert_eq!(a.set_oc_trip_count(3.0), Ok(()));
        }
        assert_eq!(a.state(), InverterState::Stop);
        assert_eq!(a.oc_count(), 2);
        assert_eq!(a.set_oc_trip_count(1.0), Ok(()));
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
    }
}
