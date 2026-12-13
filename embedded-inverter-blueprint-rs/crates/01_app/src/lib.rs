//! # inv_app — \[アプリ層\] インバータ状態遷移・制御ループ統括
//!
//! App 層は [`inv_middleware`]（V/f 制御）と [`inv_hal`]（HAL trait）のみに依存する。
//! 具体的なドライバ（`inv_driver_sim`）は `Cargo.toml` に宣言していないため `use` できず、
//! 誤って参照するとコンパイルエラーになる（依存ルールの機械的な強制）。
//!
//! ## 4 層レイヤード構造と DIP
//!
//! ```mermaid
//! flowchart TB
//!     subgraph EXE["app_main (bin) : DI の組み立てのみ"]
//!         MAIN["main()"]
//!     end
//!     subgraph L1["01_app : inv_app (no_std)"]
//!         APP["InverterApp#lt;H: HalInverter#gt;<br/>Stop / Run / Fault"]
//!     end
//!     subgraph L2["02_middleware : inv_middleware (no_std)"]
//!         VF["ControlVf<br/>ランプ / V/f / 過電流判定"]
//!     end
//!     subgraph L3["03_hal : inv_hal (no_std)"]
//!         HAL["trait HalInverter"]
//!     end
//!     subgraph L4["04_driver_sim : inv_driver_sim"]
//!         SIM["SimMotor<br/>RL 一次遅れ模擬モータ"]
//!     end
//!     APP -->|"uses"| VF
//!     APP -->|"depends on abstraction"| HAL
//!     SIM -.->|"impl HalInverter"| HAL
//!     MAIN -->|"InverterApp::new(SimMotor)"| APP
//!     MAIN -->|"constructs"| SIM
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
//!     Stop --> Fault : 過電流検出 / gate_shutdown()
//!     Run --> Fault : 過電流検出（最優先）/ gate_shutdown()
//!     Fault --> Stop : reset_fault()
//! ```
#![cfg_attr(not(test), no_std)]

use inv_hal::HalInverter;
use inv_middleware::{calc_voltage, is_overcurrent, ControlVf};

/// 制御パラメータ（`app_main` が middleware に直接依存せずに済むよう App 層の公開 API として再エクスポート）
pub use inv_middleware::ControlConfig;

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
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::Stop => "STOP",
            Self::Run => "RUN",
            Self::Fault => "FAULT",
        }
    }
}

/// インバータアプリケーション（HAL をジェネリクスで注入する静的ディスパッチ）
#[derive(Debug)]
pub struct InverterApp<H: HalInverter> {
    hal: H,
    vf: ControlVf,
    state: InverterState,
    run_cmd: bool,
    current_a: f64,
    voltage_v: f64,
}

impl<H: HalInverter> InverterApp<H> {
    /// HAL を注入して生成する（`Stop` 状態から開始）
    pub const fn new(hal: H, cfg: ControlConfig) -> Self {
        Self {
            hal,
            vf: ControlVf::new(cfg),
            state: InverterState::Stop,
            run_cmd: false,
            current_a: 0.0,
            voltage_v: 0.0,
        }
    }

    /// 運転指令を与える（`Fault` 中は無視）
    pub fn start(&mut self, target_hz: f64) {
        if self.state == InverterState::Fault {
            return;
        }
        self.run_cmd = true;
        self.vf.set_target(target_hz);
    }

    /// 停止指令を与える（減速して 0 Hz で `Stop` へ遷移）
    pub fn stop(&mut self) {
        self.run_cmd = false;
        self.vf.set_target(0.0);
    }

    /// `Fault` をリセットして `Stop` へ戻す（`Fault` 以外では何もしない）
    pub fn reset_fault(&mut self) {
        if self.state != InverterState::Fault {
            return;
        }
        self.vf.reset();
        self.run_cmd = false;
        self.voltage_v = 0.0;
        self.state = InverterState::Stop;
    }

    /// 制御周期ごとの処理（電流計測 → 過電流判定 → 状態別処理）
    ///
    /// ## シーケンス図
    ///
    /// ```mermaid
    /// sequenceDiagram
    ///     participant Main as app_main (10ms周期)
    ///     participant App as inv_app InverterApp::tick
    ///     participant VF as inv_middleware ControlVf
    ///     participant HAL as H: HalInverter (注入された Driver)
    ///     Main->>App: tick(dt_s)
    ///     App->>HAL: read_current_a()
    ///     HAL-->>App: current_a
    ///     App->>VF: is_overcurrent(current_a)
    ///     alt 過電流 (最優先)
    ///         App->>HAL: gate_shutdown()
    ///         Note over App: state = Fault
    ///     else state == Run
    ///         App->>VF: ramp_step(dt_s)
    ///         VF-->>App: freq_hz
    ///         alt 停止指令かつ 0 Hz 到達
    ///             App->>HAL: gate_shutdown()
    ///             Note over App: state = Stop
    ///         else 運転継続
    ///             App->>VF: calc_voltage(freq_hz)
    ///             VF-->>App: voltage_v
    ///             App->>HAL: set_pwm_voltage(voltage_v)
    ///         end
    ///     end
    /// ```
    pub fn tick(&mut self, dt_s: f64) {
        self.current_a = self.hal.read_current_a();

        // 過電流保護は全状態に優先する
        if self.state != InverterState::Fault && is_overcurrent(self.vf.config(), self.current_a) {
            self.state = InverterState::Fault;
            self.run_cmd = false;
            self.vf.reset();
            self.shutdown_output();
            return;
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
    fn handle_run(&mut self, dt_s: f64) {
        let freq_hz = self.vf.ramp_step(dt_s);
        if !self.run_cmd && freq_hz <= 0.0 {
            self.state = InverterState::Stop;
            self.shutdown_output();
            return;
        }
        self.voltage_v = calc_voltage(self.vf.config(), freq_hz);
        self.hal.set_pwm_voltage(self.voltage_v);
    }

    /// 出力を停止し、ゲートを遮断する
    fn shutdown_output(&mut self) {
        self.voltage_v = 0.0;
        self.hal.gate_shutdown();
    }

    /// 現在の状態
    pub const fn state(&self) -> InverterState {
        self.state
    }

    /// 出力周波数 \[Hz\]
    pub const fn freq_hz(&self) -> f64 {
        self.vf.freq_hz()
    }

    /// 出力電圧指令 \[V\]
    pub const fn voltage_v(&self) -> f64 {
        self.voltage_v
    }

    /// 直近の計測電流 \[A\]
    pub const fn current_a(&self) -> f64 {
        self.current_a
    }

    /// 注入した HAL への参照
    pub const fn hal(&self) -> &H {
        &self.hal
    }

    /// 注入した HAL への可変参照（シミュレーションで模擬モータを進めるために使う）
    pub fn hal_mut(&mut self) -> &mut H {
        &mut self.hal
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const DT: f64 = 0.01;

    /// テスト用の Fake HAL（呼び出しを記録し、電流を自由に設定できる）
    #[derive(Debug, Default)]
    struct FakeHal {
        current_a: f64,
        last_voltage_v: Option<f64>,
        pwm_calls: usize,
        shutdown_calls: usize,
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
    }

    fn app() -> InverterApp<FakeHal> {
        InverterApp::new(
            FakeHal::default(),
            ControlConfig {
                v_per_hz: 4.0,
                max_voltage_v: 200.0,
                accel_rate_hz_s: 50.0,
                oc_threshold_a: 15.0,
            },
        )
    }

    fn tick(app: &mut InverterApp<FakeHal>, n: usize) {
        for _ in 0..n {
            app.tick(DT);
        }
    }

    fn assert_close(actual: f64, expected: f64) {
        assert!(
            (actual - expected).abs() < 1e-9,
            "expected {expected}, got {actual}"
        );
    }

    // ---- 初期状態 ----
    #[test]
    fn initial_state_is_stop() {
        let a = app();
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
    }

    #[test]
    fn stop_without_command_does_nothing() {
        let mut a = app();
        tick(&mut a, 5);
        assert_eq!(a.state(), InverterState::Stop);
        assert_eq!(a.hal().pwm_calls, 0);
    }

    // ---- 通常運転 ----
    #[test]
    fn start_transitions_to_run_and_outputs_vf() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
        assert_close(a.hal().last_voltage_v.unwrap(), 2.0);
        assert_close(a.voltage_v(), 2.0);
    }

    #[test]
    fn run_reaches_target_with_clipped_voltage() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 120);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 50.0);
        assert_close(a.hal().last_voltage_v.unwrap(), 200.0);
        assert_eq!(a.hal().shutdown_calls, 0);
    }

    #[test]
    fn current_is_sampled_every_tick() {
        let mut a = app();
        a.hal_mut().current_a = 3.5;
        tick(&mut a, 1);
        assert_close(a.current_a(), 3.5);
    }

    // ---- 停止遷移 ----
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
        assert_eq!(a.hal().shutdown_calls, 0);

        tick(&mut a, 19); // 0 Hz 到達
        assert_eq!(a.state(), InverterState::Stop);
        assert_close(a.freq_hz(), 0.0);
        assert_close(a.voltage_v(), 0.0);
        assert_eq!(a.hal().shutdown_calls, 1);
    }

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
    #[test]
    fn overcurrent_trips_immediately_with_gate_shutdown() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 10);
        let pwm_before = a.hal().pwm_calls;

        a.hal_mut().current_a = 20.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.hal().shutdown_calls, 1);
        assert_eq!(a.hal().pwm_calls, pwm_before); // 同一周期で PWM を出さない
        assert_close(a.voltage_v(), 0.0);
        assert_close(a.freq_hz(), 0.0);
    }

    #[test]
    fn negative_overcurrent_also_trips() {
        let mut a = app();
        a.start(50.0);
        tick(&mut a, 5);
        a.hal_mut().current_a = -20.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.hal().shutdown_calls, 1);
    }

    #[test]
    fn overcurrent_in_stop_also_trips() {
        let mut a = app();
        a.hal_mut().current_a = 16.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.hal().shutdown_calls, 1);
    }

    #[test]
    fn current_at_threshold_does_not_trip() {
        let mut a = app();
        a.hal_mut().current_a = 15.0;
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Stop);
    }

    #[test]
    fn fault_holds_output_off_and_ignores_start() {
        let mut a = app();
        a.hal_mut().current_a = 20.0;
        tick(&mut a, 1);
        a.hal_mut().current_a = 0.0;

        a.start(50.0);
        tick(&mut a, 10);
        assert_eq!(a.state(), InverterState::Fault);
        assert_eq!(a.hal().pwm_calls, 0);
        assert_eq!(a.hal().shutdown_calls, 1); // 再遮断はしない
    }

    // ---- Fault リセット ----
    #[test]
    fn reset_fault_returns_to_stop() {
        let mut a = app();
        a.hal_mut().current_a = 20.0;
        tick(&mut a, 1);
        a.hal_mut().current_a = 0.0;

        a.reset_fault();
        assert_eq!(a.state(), InverterState::Stop);

        a.start(50.0);
        tick(&mut a, 1);
        assert_eq!(a.state(), InverterState::Run);
        assert_close(a.freq_hz(), 0.5);
    }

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
    #[test]
    fn state_names_match_c_version() {
        assert_eq!(InverterState::Stop.as_str(), "STOP");
        assert_eq!(InverterState::Run.as_str(), "RUN");
        assert_eq!(InverterState::Fault.as_str(), "FAULT");
    }
}
