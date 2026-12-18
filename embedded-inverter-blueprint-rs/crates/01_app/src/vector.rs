//! ベクトル制御のインバータ（状態遷移・保護は V/f 制御の [`InverterApp`](crate::InverterApp) と共通）
//!
//! 制御周期ごとに、三相の電流と回転子の角度を計測し、速度制御（PI）→ 電流制御（PI・非干渉化・電圧の円制限）
//! → 三相の電圧指令 の順に計算する。状態（`Stop` / `Run` / `Fault`）と遷移の条件、過電流の判定、
//! 速度の目標のランプは V/f 制御と同じものを使う。
//!
//! C 言語版（`app_vec.c`）と同じ順序で単精度の計算をし、結果をビット単位で一致させる。
//! C 言語版のランプは `vf_ramp_step`（単精度）を使う。Rust 版の [`ControlVf`](inv_middleware::ControlVf) は
//! 倍精度なので、ここでは同じ手順の単精度のランプ [`SpeedRamp`] を使う。
//!
//! ```mermaid
//! sequenceDiagram
//!     participant Main as app_main (100 µs 周期)
//!     participant App as VectorApp::tick
//!     participant VEC as inv_middleware::vector
//!     participant IO as P: VecInverterPort
//!     Main->>App: tick(dt_s)
//!     App->>IO: measure()（三相の電流・機械角・ハードウェア遮断）
//!     App->>VEC: update_speed → SinCos::new → clarke → park
//!     alt 過電流（どれか 1 相）またはハードウェア遮断 (最優先)
//!         App->>IO: shutdown()
//!         Note over App: state = Fault
//!     else state == Run
//!         Note over App: SpeedRamp::step（速度の目標）
//!         alt 停止指令かつ 0 Hz 到達
//!             App->>IO: shutdown()
//!             Note over App: state = Stop
//!         else 運転継続
//!             App->>VEC: speed_pi → current_pi（id* = 0）→ inv_park → inv_clarke
//!             App->>IO: output(v_uvw)
//!         end
//!     end
//! ```

use inv_library::TWO_PI;
use inv_middleware::inverter_io::VecInverterPort;
use inv_middleware::vector::{
    clarke, inv_clarke, inv_park, magnitude, park, Dq, SinCos, VectorController,
};
use inv_middleware::{is_overcurrent, OcFilter};

use crate::{ControlConfig, InverterState};

/// 電流制御・速度制御のパラメータ（`app_main` が middleware に直接依存せずに済むよう再エクスポート）
pub use inv_middleware::vector::VecConfig;

/// 速度の目標のランプ（C 言語版の `vf_ramp_step` と同じ手順の単精度版）
#[derive(Debug, Clone, PartialEq)]
struct SpeedRamp {
    /// 加減速レート \[Hz/s\]
    accel_rate_hz_s: f32,
    /// 今の速度の目標 \[Hz\]
    freq_hz: f32,
    /// 最終の速度の目標 \[Hz\]
    target_hz: f32,
}

impl SpeedRamp {
    /// 1 周期分だけ目標に近づけ、今の速度の目標を返す
    ///
    /// Trace: SPEC-VEC-012
    fn step(&mut self, dt_s: f32) -> f32 {
        let step = self.accel_rate_hz_s * dt_s;
        if self.freq_hz < self.target_hz {
            self.freq_hz += step;
            if self.freq_hz > self.target_hz {
                self.freq_hz = self.target_hz;
            }
        } else if self.freq_hz > self.target_hz {
            self.freq_hz -= step;
            if self.freq_hz < self.target_hz {
                self.freq_hz = self.target_hz;
            }
        }
        self.freq_hz
    }

    /// 速度の目標を 0 Hz にする
    fn reset(&mut self) {
        self.freq_hz = 0.0;
        self.target_hz = 0.0;
    }
}

/// 倍精度の値を単精度に丸める（C 言語版の `(float)` と同じく最も近い値）
#[allow(clippy::cast_possible_truncation)]
const fn to_f32(x: f64) -> f32 {
    x as f32
}

/// ベクトル制御のインバータ（入出力をジェネリクスで注入する静的ディスパッチ）
#[derive(Debug)]
pub struct VectorApp<P: VecInverterPort> {
    /// 注入されたインバータの入出力（つなぐ HAL は、テストでは Fake、シミュレーションでは仮想 PMSM の模擬インバータ）
    io: P,
    /// 過電流しきい値（V/f 制御と共通。`v_per_hz` は使わない）
    cfg: ControlConfig,
    /// 速度の目標のランプ
    ramp: SpeedRamp,
    /// 過電流の連続 N 回判定器（V/f 制御と共通）
    oc_filter: OcFilter,
    /// 電流制御・速度制御
    vec: VectorController,
    /// 現在の状態
    state: InverterState,
    /// 運転指令中か
    run_cmd: bool,
    /// 直近に計測した回転速度（電気角の周波数）\[Hz\]
    speed_hz: f32,
    /// 直近に計測した dq 軸の電流 \[A\]
    current_dq: Dq,
    /// 直近に計測した電流ベクトルの大きさ \[A\]
    current_a: f32,
    /// 直近に出力した電圧ベクトルの大きさ \[V\]
    voltage_v: f32,
}

impl<P: VecInverterPort> VectorApp<P> {
    /// インバータの入出力を注入して生成する（`Stop` 状態から開始）
    ///
    /// `cfg` のうち、加減速レート（速度の目標のランプ）と過電流しきい値を使う。
    ///
    /// Trace: SPEC-CMD-001, SPEC-VEC-005, SPEC-PROT-012
    pub const fn new(io: P, cfg: ControlConfig, vec_cfg: VecConfig) -> Self {
        Self {
            io,
            ramp: SpeedRamp {
                accel_rate_hz_s: to_f32(cfg.accel_rate_hz_s),
                freq_hz: 0.0,
                target_hz: 0.0,
            },
            oc_filter: OcFilter::new(),
            cfg,
            vec: VectorController::new(vec_cfg),
            state: InverterState::Stop,
            run_cmd: false,
            speed_hz: 0.0,
            current_dq: Dq { d: 0.0, q: 0.0 },
            current_a: 0.0,
            voltage_v: 0.0,
        }
    }

    /// 運転指令を与える（`Fault` 中は無視）。`target_hz` は速度の目標（電気角の周波数）\[Hz\]
    ///
    /// Trace: SPEC-CMD-002, SPEC-PROT-006, SPEC-VEC-012
    pub fn start(&mut self, target_hz: f64) {
        if self.state == InverterState::Fault {
            return;
        }
        self.run_cmd = true;
        self.ramp.target_hz = to_f32(target_hz);
    }

    /// 停止指令を与える（速度の目標を 0 Hz まで下げてから `Stop` へ遷移）
    ///
    /// Trace: SPEC-CMD-005, SPEC-VEC-014
    pub fn stop(&mut self) {
        self.run_cmd = false;
        self.ramp.target_hz = 0.0;
    }

    /// `Fault` をリセットして `Stop` へ戻す（`Fault` 以外では何もしない）
    ///
    /// Trace: SPEC-PROT-008
    pub fn reset_fault(&mut self) {
        if self.state != InverterState::Fault {
            return;
        }
        self.ramp.reset();
        self.run_cmd = false;
        self.voltage_v = 0.0;
        self.state = InverterState::Stop;
    }

    /// 制御周期ごとの処理（計測 → 過電流とハードウェア遮断の判定 → 状態別処理）
    ///
    /// - 三相の電流と機械角は、状態によらず毎周期計測し、速度と dq 軸の電流を求める
    /// - 三相のどれか 1 つでも過電流（絶対値がしきい値を超える、または NaN）である周期が `OC_TRIP_COUNT` 回続いたら `Fault` にする
    /// - `Stop` から `Run` に移るときは、前の運転の積分項を消す
    /// - `Run` では、速度の目標を V/f 制御と同じランプで変え、0 Hz に達したら `Stop` にする。
    ///   それ以外は q 軸電流の目標を速度制御で、d 軸電流の目標を 0 A として、電圧を三相で指令する
    ///
    /// Trace: SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-016
    pub fn tick(&mut self, dt_s: f32) {
        // 遮断の記録を残さないよう、Fault 中も毎周期読む
        let input = self.io.measure();
        let abc = input.current_a;

        self.speed_hz = self.vec.update_speed(input.mech_angle_rad, dt_s);
        let sc = SinCos::new(self.vec.config().pole_pairs * input.mech_angle_rad);
        self.current_dq = park(&clarke(&abc), &sc);
        self.current_a = magnitude(&self.current_dq);

        // 三相のどれか 1 つでも過電流なら、絶対値が最大の相も過電流
        let overcurrent = [abc.u, abc.v, abc.w]
            .iter()
            .any(|&i| is_overcurrent(&self.cfg, f64::from(i)));

        // 過電流保護は全状態に優先する（Fault 中は判定を繰り返さない）
        if self.state != InverterState::Fault {
            // 過電流が OC_TRIP_COUNT 周期続いたときだけトリップし、ノイズでの誤トリップを防ぐ
            let oc_tripped = self.oc_filter.update(overcurrent);
            if input.hw_tripped || oc_tripped {
                self.state = InverterState::Fault;
                self.run_cmd = false;
                self.ramp.reset();
                self.oc_filter.reset();
                self.shutdown_output();
                return;
            }
        }

        match self.state {
            InverterState::Stop => {
                if self.run_cmd {
                    // 前の運転の積分項を消してから始める
                    self.vec.reset();
                    self.state = InverterState::Run;
                    self.handle_run(&sc, dt_s);
                }
            }
            InverterState::Run => self.handle_run(&sc, dt_s),
            InverterState::Fault => {
                // ゲート遮断を維持し、reset_fault() を待つ
            }
        }
    }

    /// `Run` 状態の処理（速度の目標のランプ → 速度制御 → 電流制御 → 三相の電圧指令）
    ///
    /// Trace: SPEC-CMD-003, SPEC-CMD-006, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012, SPEC-VEC-014
    fn handle_run(&mut self, sc: &SinCos, dt_s: f32) {
        let ref_hz = self.ramp.step(dt_s);
        if !self.run_cmd && ref_hz <= 0.0 {
            self.state = InverterState::Stop;
            self.shutdown_output();
            return;
        }
        let reference = Dq {
            d: 0.0,
            q: self.vec.speed_pi(ref_hz, self.speed_hz, dt_s),
        };
        let v_dq = self
            .vec
            .current_pi(&reference, &self.current_dq, TWO_PI * self.speed_hz, dt_s);
        self.voltage_v = magnitude(&v_dq);
        self.io.output(&inv_clarke(&inv_park(&v_dq, sc)));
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

    /// 速度の目標（ランプの出力。電気角の周波数）\[Hz\]
    ///
    /// Trace: SPEC-CMD-007, SPEC-VEC-017
    pub const fn freq_hz(&self) -> f32 {
        self.ramp.freq_hz
    }

    /// 直近に計測した回転速度（電気角の周波数）\[Hz\]
    ///
    /// Trace: SPEC-VEC-017
    pub const fn speed_hz(&self) -> f32 {
        self.speed_hz
    }

    /// 直近に出力した電圧ベクトルの大きさ \[V\]
    ///
    /// Trace: SPEC-CMD-007, SPEC-VEC-017
    pub const fn voltage_v(&self) -> f32 {
        self.voltage_v
    }

    /// 直近に計測した電流ベクトルの大きさ \[A\]
    ///
    /// Trace: SPEC-CMD-007, SPEC-VEC-017
    pub const fn current_a(&self) -> f32 {
        self.current_a
    }

    /// 直近に計測した dq 軸の電流 \[A\]
    ///
    /// Trace: SPEC-VEC-017
    pub const fn current_dq(&self) -> Dq {
        self.current_dq
    }

    /// 運転指令中か
    pub const fn run_cmd(&self) -> bool {
        self.run_cmd
    }

    /// 注入した入出力への参照
    pub const fn io(&self) -> &P {
        &self.io
    }

    /// 注入した入出力への可変参照（main が、つないだ HAL の実装で仮想 PMSM を進めるために使う）
    pub fn io_mut(&mut self) -> &mut P {
        &mut self.io
    }
}

#[cfg(test)]
mod tests {
    //! ベクトル制御の Application 層のコンポーネントテスト（UT-AVEC-01〜08。C 言語版の `test_app_vec.cpp` と同じケース）
    //!
    //! - テスト構成: HAL の実装の代わりに [`FakeVecHal`] を注入し、三相の電圧指令と呼び出し回数を記録する
    //! - 共通の前提: ランプ 50 Hz/s・過電流しきい値 15 A（V/f 制御と同じ）、電流制御・速度制御は製品と同じ値、
    //!   周期 [`DT`] = 100 µs、開始時は `Stop`・電流 0 A・機械角 0 rad

    use super::*;
    use core::f64::consts::PI as PI64;
    use inv_hal::HalVectorInverter;
    use inv_middleware::inverter_io::VecInverterIo;

    /// テストの制御周期 \[s\]（1 周期のランプ幅 = 0.005 Hz）
    const DT: f32 = 1e-4;

    /// 過電流でトリップするのに要る連続の周期数（`OC_TRIP_COUNT` = 3）
    const N: usize = inv_middleware::OC_TRIP_COUNT as usize;

    /// ベクトル制御用 HAL のテストダブル（Fake）
    #[derive(Debug, Default)]
    struct FakeVecHal {
        /// `read_phase_currents()` が返す三相の電流 \[A\]（入力）
        currents: [f32; 3],
        /// `read_rotor_angle_rad()` が返す機械角 \[rad\]（入力）
        angle_rad: f32,
        /// `poll_hw_trip()` が返す値（入力。読むと消える）
        hw_trip: bool,
        /// 最後の三相の電圧指令 \[V\]
        voltages: [f32; 3],
        /// `set_phase_voltages` の呼び出し回数
        pwm_calls: usize,
        /// `gate_shutdown` の呼び出し回数
        shutdown_calls: usize,
    }

    impl HalVectorInverter for FakeVecHal {
        fn set_phase_voltages(&mut self, vu_v: f32, vv_v: f32, vw_v: f32) {
            self.voltages = [vu_v, vv_v, vw_v];
            self.pwm_calls += 1;
        }
        fn read_phase_currents(&self) -> [f32; 3] {
            self.currents
        }
        fn read_rotor_angle_rad(&self) -> f32 {
            self.angle_rad
        }
        fn gate_shutdown(&mut self) {
            self.shutdown_calls += 1;
        }
        fn poll_hw_trip(&mut self) -> bool {
            core::mem::take(&mut self.hw_trip)
        }
    }

    /// Fake HAL を注入したアプリを作る
    fn new_app() -> VectorApp<VecInverterIo<FakeVecHal>> {
        let cfg = ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        };
        let vec_cfg = VecConfig {
            current_kp: 6.0,
            current_ki: 600.0,
            speed_kp: 0.8,
            speed_ki: 5.0,
            iq_max_a: 10.0,
            max_voltage_v: 200.0,
            l_h: 0.005,
            flux_wb: 0.2,
            pole_pairs: 2.0,
        };
        VectorApp::new(VecInverterIo::new(FakeVecHal::default()), cfg, vec_cfg)
    }

    /// n 周期進める
    fn tick(app: &mut VectorApp<VecInverterIo<FakeVecHal>>, n: usize) {
        for _ in 0..n {
            app.tick(DT);
        }
    }

    /// 倍精度の値を単精度に丸める（テストの入力用）
    #[allow(clippy::cast_possible_truncation)]
    fn f32_of(x: f64) -> f32 {
        x as f32
    }

    /// Fake の三相の電流を、電気角 `theta_e` での dq 軸の電流 (id, iq) にする
    fn set_dq_current(hal: &mut FakeVecHal, id: f64, iq: f64, theta_e: f64) {
        let alpha = (id * theta_e.cos()) - (iq * theta_e.sin());
        let beta = (id * theta_e.sin()) + (iq * theta_e.cos());
        hal.currents = [
            f32_of(alpha),
            f32_of((-0.5 * alpha) + (3.0_f64.sqrt() / 2.0 * beta)),
            f32_of((-0.5 * alpha) - (3.0_f64.sqrt() / 2.0 * beta)),
        ];
    }

    /// `actual` と `expected` の差が `tol` 以下か確かめる
    fn assert_near(actual: f32, expected: f64, tol: f64) {
        let diff = (f64::from(actual) - expected).abs();
        assert!(
            diff <= tol,
            "actual {actual}, expected {expected}, diff {diff} > {tol}"
        );
    }

    /// UT-AVEC-01 初期化すると STOP で、運転指令がなければ電圧を出さない
    ///
    /// - **目的**: 起動直後にゲートを有効にしないことを確認する（V/f 制御の UT-APP-01 と同じ）。
    /// - **技法**: 状態遷移（初期状態と、指令なしの周期）
    /// - **手順**:
    ///   1. `VectorApp::new` の直後の状態を見る
    ///   2. 指令なしで 10 周期進める
    /// - **期待値**:
    ///   - `Stop`、速度の目標 0 Hz、速度 0 Hz、電圧 0 V、電流 0 A
    ///   - `set_phase_voltages`・`gate_shutdown` は呼ばれない
    /// - **Verifies**: SPEC-CMD-001
    #[test]
    #[allow(clippy::float_cmp)]
    fn init_starts_stopped() {
        let mut app = new_app();
        assert_eq!(app.state(), InverterState::Stop);
        tick(&mut app, 10);
        assert_eq!(app.state(), InverterState::Stop);
        assert_eq!(app.freq_hz(), 0.0);
        assert_eq!(app.speed_hz(), 0.0);
        assert_eq!(app.voltage_v(), 0.0);
        assert_eq!(app.current_a(), 0.0);
        assert_eq!(app.io().hal().pwm_calls, 0);
        assert_eq!(app.io().hal().shutdown_calls, 0);
        assert!(!app.run_cmd());
    }

    /// UT-AVEC-02 運転指令で RUN になり、q 軸に電圧を出す（d 軸電流の目標は 0 A）
    ///
    /// - **目的**: 速度制御 → 電流制御 → 三相の電圧指令 がつながり、電圧が回転子の q 軸の向きに出ることを確認する。
    /// - **技法**: 代表値（停止中・機械角 0 rad = 電気角 0 で、q 軸が β 軸と重なる）
    /// - **手順**:
    ///   1. 運転指令 10 Hz を与え、1 周期進める
    /// - **期待値**:
    ///   - `Run`、速度の目標 = 50 Hz/s × 100 µs = 0.005 Hz
    ///   - q 軸電流の目標 = 0.8 × 0.005 = 0.004 A、電圧 = 6.0 × 0.004 = 0.024 V（q 軸だけ）
    ///   - 三相の電圧: U 相 0 V、V 相 = √3/2 × 0.024 V、W 相 = −√3/2 × 0.024 V（誤差 1e-7 V 以内）
    ///   - `set_phase_voltages` の呼び出し 1 回
    /// - **Verifies**: SPEC-CMD-002, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012
    #[test]
    fn run_outputs_q_axis_voltage() {
        let mut app = new_app();
        app.start(10.0);
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Run);
        assert_near(app.freq_hz(), 0.005, 1e-9);
        assert_near(app.voltage_v(), 0.024, 1e-7);
        let [vu, vv, vw] = app.io().hal().voltages;
        assert_near(vu, 0.0, 1e-7);
        assert_near(vv, 3.0_f64.sqrt() / 2.0 * 0.024, 1e-7);
        assert_near(vw, -3.0_f64.sqrt() / 2.0 * 0.024, 1e-7);
        assert_eq!(app.io().hal().pwm_calls, 1);
    }

    /// UT-AVEC-03 三相の電流と機械角から、dq 軸の電流と速度を毎周期求める（STOP 中も）
    ///
    /// - **目的**: 電流の座標変換に使う電気角（極対数 × 機械角）と、止まっている間も計測を続けることを確認する。
    /// - **技法**: 代表値（機械角 0.3 rad = 電気角 0.6 rad で、d 軸 1 A・q 軸 2 A）
    /// - **前提**: `Stop`（運転指令なし）
    /// - **手順**:
    ///   1. 機械角 0.3 rad で 1 周期進める
    ///   2. 三相の電流を d 軸 1 A・q 軸 2 A に当たる値にし、機械角を 0.301 rad にして 1 周期進める
    /// - **期待値**:
    ///   - 手順 2: dq 軸の電流 = (1, 2) A、電流の大きさ = √5 A（誤差 1e-5 A 以内）
    ///   - 手順 2: 速度 = 2 × 0.001 rad ÷ (2π × 100 µs) ≒ 3.183 Hz（誤差 0.01 Hz 以内）
    ///   - `Stop` のまま、`set_phase_voltages` は呼ばれない
    /// - **Verifies**: SPEC-VEC-010, SPEC-VEC-011, SPEC-VEC-017
    #[test]
    fn measures_dq_current_and_speed_while_stopped() {
        let mut app = new_app();
        app.io_mut().hal_mut().angle_rad = 0.3;
        tick(&mut app, 1);
        app.io_mut().hal_mut().angle_rad = 0.301;
        let theta_e = 2.0 * f64::from(app.io().hal().angle_rad);
        set_dq_current(app.io_mut().hal_mut(), 1.0, 2.0, theta_e);
        tick(&mut app, 1);
        let i = app.current_dq();
        assert_near(i.d, 1.0, 1e-5);
        assert_near(i.q, 2.0, 1e-5);
        assert_near(app.current_a(), 5.0_f64.sqrt(), 1e-5);
        assert_near(app.speed_hz(), 2.0 * 0.001 / (2.0 * PI64 * 1e-4), 0.01);
        assert_eq!(app.state(), InverterState::Stop);
        assert_eq!(app.io().hal().pwm_calls, 0);
    }

    /// UT-AVEC-04 三相のどれか 1 つでも過電流の周期が N 回続いたら FAULT にしてゲートを遮断する
    ///
    /// - **目的**: 三相の電流のうち絶対値が最大のものでしきい値と比べること、しきい値ちょうどは正常とみなすこと、NaN を過電流とみなすこと、V/f 制御と同じく過電流が N（= `OC_TRIP_COUNT` = 3）周期続いてからトリップすることを確認する。
    /// - **技法**: 境界値分析（15 A ちょうど・超え、連続 N − 1 回 / N 回）と同値分割（相ごと・NaN）
    /// - **前提**: 運転指令 10 Hz で 10 周期運転（`Run`）
    /// - **手順**:
    ///   1. W 相だけ −15 A（ちょうど）、ほかは 7.5 A にして 1 周期進める
    ///   2. W 相を −15.01 A にして N − 1 = 2 周期進める
    ///   3. さらに 1 周期進める
    ///   4. リセットし、V 相だけ NaN にして N = 3 周期進める（STOP 中）
    ///   5. リセットし、U 相だけ 16 A にして N = 3 周期進める（STOP 中）
    /// - **期待値**:
    ///   - 手順 1: `Run` のまま
    ///   - 手順 2: `Run` のまま、毎周期電圧を出す
    ///   - 手順 3: `Fault`、速度の目標 0 Hz、電圧 0 V、`gate_shutdown` の呼び出し 1 回、この周期は電圧を出さない
    ///   - 手順 4: `Fault`、`gate_shutdown` の呼び出し 2 回
    ///   - 手順 5: `Fault`、`gate_shutdown` の呼び出し 3 回
    /// - **Verifies**: SPEC-VEC-016, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-010, SPEC-PROT-011
    #[test]
    #[allow(clippy::float_cmp)]
    fn overcurrent_on_any_phase_trips() {
        let mut app = new_app();
        app.start(10.0);
        tick(&mut app, 10);
        let pwm_before = app.io().hal().pwm_calls;
        app.io_mut().hal_mut().currents = [7.5, 7.5, -15.0];
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Run);

        app.io_mut().hal_mut().currents[2] = -15.01;
        tick(&mut app, N - 1);
        assert_eq!(app.state(), InverterState::Run);
        assert_eq!(app.io().hal().pwm_calls, pwm_before + N);

        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Fault);
        assert_eq!(app.freq_hz(), 0.0);
        assert_eq!(app.voltage_v(), 0.0);
        assert_eq!(app.io().hal().shutdown_calls, 1);
        assert_eq!(app.io().hal().pwm_calls, pwm_before + N);

        app.io_mut().hal_mut().currents = [0.0, f32::NAN, 0.0];
        app.reset_fault();
        assert_eq!(app.state(), InverterState::Stop);
        tick(&mut app, N);
        assert_eq!(app.state(), InverterState::Fault);
        assert_eq!(app.io().hal().shutdown_calls, 2);

        app.io_mut().hal_mut().currents = [16.0, 0.0, 0.0];
        app.reset_fault();
        tick(&mut app, N);
        assert_eq!(app.state(), InverterState::Fault);
        assert_eq!(app.io().hal().shutdown_calls, 3);
    }

    /// UT-AVEC-05 ハードウェア遮断の記録で FAULT にする
    ///
    /// - **目的**: ベクトル制御でも、ハードウェアがゲートを遮断したことを V/f 制御と同じく扱うことを確認する。
    /// - **技法**: 状態遷移（RUN → FAULT）
    /// - **前提**: 運転指令 10 Hz で 10 周期運転（`Run`）
    /// - **手順**:
    ///   1. `poll_hw_trip` が `true` を返すようにして 1 周期進める
    /// - **期待値**:
    ///   - `Fault`、`gate_shutdown` の呼び出し 1 回
    /// - **Verifies**: SPEC-PROT-009
    #[test]
    fn hw_trip_causes_fault() {
        let mut app = new_app();
        app.start(10.0);
        tick(&mut app, 10);
        app.io_mut().hal_mut().hw_trip = true;
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Fault);
        assert_eq!(app.io().hal().shutdown_calls, 1);
    }

    /// UT-AVEC-06 停止指令で速度の目標を下げ、0 Hz に達したら STOP にしてゲートを遮断する
    ///
    /// - **目的**: 停止のしかたが V/f 制御と同じ（同じランプで下げ、0 Hz の周期は電圧を出さない）ことを確認する。
    /// - **技法**: 状態遷移（RUN → STOP）
    /// - **前提**: 運転指令 1 Hz で 300 周期運転（速度の目標が 1 Hz に達する）
    /// - **手順**:
    ///   1. 停止指令を与え、STOP になるまで 1 周期ずつ進める
    /// - **期待値**:
    ///   - 200 周期（= 1 Hz ÷ 0.005 Hz）か、単精度の丸めで 1 周期遅れて 201 周期で STOP になる。それまでは RUN で、`gate_shutdown` は呼ばれない
    ///   - STOP になった周期: 速度の目標 0 Hz、電圧 0 V、`gate_shutdown` の呼び出し 1 回、この周期は電圧を出さない
    /// - **Verifies**: SPEC-CMD-005, SPEC-CMD-006, SPEC-VEC-014
    #[test]
    #[allow(clippy::float_cmp)]
    fn stop_ramps_down_then_gate_off() {
        let mut app = new_app();
        app.start(1.0);
        tick(&mut app, 300);
        assert_eq!(app.freq_hz(), 1.0);
        app.stop();
        let mut ticks = 0;
        let mut pwm_before = 0;
        while app.state() == InverterState::Run {
            assert!(ticks < 300, "STOP にならない");
            assert_eq!(app.io().hal().shutdown_calls, 0);
            pwm_before = app.io().hal().pwm_calls;
            tick(&mut app, 1);
            ticks += 1;
        }
        assert!((200..=201).contains(&ticks), "ticks {ticks}");
        assert_eq!(app.state(), InverterState::Stop);
        assert_eq!(app.freq_hz(), 0.0);
        assert_eq!(app.voltage_v(), 0.0);
        assert_eq!(app.io().hal().shutdown_calls, 1);
        assert_eq!(app.io().hal().pwm_calls, pwm_before);
    }

    /// UT-AVEC-07 FAULT 中は運転指令を無視し、リセット後の運転は積分項を消してから始める
    ///
    /// - **目的**: FAULT からの復帰が V/f 制御と同じ手順であることと、前の運転の積分項が次の運転の電圧に残らないことを確認する。
    /// - **技法**: 状態遷移（FAULT → STOP → RUN）と無効遷移（FAULT 中の運転指令）
    /// - **前提**: 運転指令 10 Hz で 100 周期運転し（積分項がたまる）、ハードウェア遮断で `Fault`
    /// - **手順**:
    ///   1. 運転指令 10 Hz を与えて 1 周期進める
    ///   2. リセットし、運転指令 10 Hz を与えて 1 周期進める
    /// - **期待値**:
    ///   - 手順 1: `Fault` のまま、電圧を出さない
    ///   - 手順 2: `Run`、電圧は初めての運転の 1 周期目と同じ 0.024 V（誤差 1e-7 V 以内）
    /// - **Verifies**: SPEC-PROT-006, SPEC-PROT-008, SPEC-VEC-005
    #[test]
    fn fault_ignores_start_and_restart_clears_integrals() {
        let mut app = new_app();
        app.start(10.0);
        tick(&mut app, 100);
        app.io_mut().hal_mut().hw_trip = true;
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Fault);
        let pwm_before = app.io().hal().pwm_calls;

        app.start(10.0);
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Fault);
        assert_eq!(app.io().hal().pwm_calls, pwm_before);

        app.reset_fault();
        app.reset_fault(); // Fault 以外では何もしない
        app.start(10.0);
        tick(&mut app, 1);
        assert_eq!(app.state(), InverterState::Run);
        assert_near(app.voltage_v(), 0.024, 1e-7);
    }

    /// UT-AVEC-08 RUN 中の電圧は上限の円に収まる
    ///
    /// - **目的**: 大きな電流の誤差があっても、三相の電圧指令がインバータの出せる大きさを超えないことを確認する。
    /// - **技法**: 境界値分析（電圧の上限）
    /// - **前提**: 運転指令 10 Hz で `Run`
    /// - **手順**:
    ///   1. q 軸電流 −14 A（目標から大きく外れた値）を計測させて 300 周期進める
    /// - **期待値**:
    ///   - 電圧ベクトルの大きさ = 200 V（誤差 1e-3 V 以内）
    ///   - 三相の電圧の振幅 √(2/3 × (vu² + vv² + vw²)) も 200 V 以下（誤差 1e-3 V 以内）
    /// - **Verifies**: SPEC-VEC-007, SPEC-VEC-010
    #[test]
    fn voltage_stays_inside_circle() {
        let mut app = new_app();
        app.start(10.0);
        set_dq_current(app.io_mut().hal_mut(), 0.0, -14.0, 0.0);
        tick(&mut app, 300);
        assert_near(app.voltage_v(), 200.0, 1e-3);
        let amp = (2.0 / 3.0
            * app
                .io()
                .hal()
                .voltages
                .iter()
                .map(|&v| f64::from(v) * f64::from(v))
                .sum::<f64>())
        .sqrt();
        assert!(amp <= 200.0 + 1e-3, "amp {amp}");
    }
}
