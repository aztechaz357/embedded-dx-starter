//! # inv_hal_sim — \[HAL 層\] PC 用の模擬インバータ
//!
//! Hardware 層の模擬モータ（`inv_hardware_sim`）を、HAL の trait として使えるようにする。
//!
//! - [`SimInverter`]: V/f 制御用（[`HalInverter`]。RL 一次遅れの模擬モータ）
//! - [`SimVecInverter`]: ベクトル制御用（[`HalVectorInverter`]。仮想 PMSM）
//!
//! main は、HAL にない操作（時間を進める・負荷を変える）もこのクレートの関数で行い、Hardware 層を直接使わない。

use inv_hal::{HalInverter, HalVectorInverter};
use inv_hardware_sim::pmsm::SimPmsm;
use inv_hardware_sim::SimMotor;

/// つなぐ仮想 PMSM のパラメータ
pub use inv_hardware_sim::pmsm::PmsmConfig as SimVecInverterConfig;

/// RL 一次遅れの模擬モータをつないだ模擬インバータ
#[derive(Debug, Clone, PartialEq)]
pub struct SimInverter {
    /// つながっている模擬モータ
    motor: SimMotor,
}

impl SimInverter {
    /// 抵抗（負荷相当）\[Ω\]・インダクタンス \[H\] を指定して生成する（電流 0 A・ゲート遮断）
    pub const fn new(resistance_ohm: f64, inductance_h: f64) -> Self {
        Self {
            motor: SimMotor::new(resistance_ohm, inductance_h),
        }
    }

    /// 負荷抵抗 \[Ω\] を変える（負荷急変の模擬）
    ///
    /// Trace: SPEC-SIM-002
    pub fn set_load_ohm(&mut self, resistance_ohm: f64) {
        self.motor.set_resistance(resistance_ohm);
    }

    /// 負荷抵抗 \[Ω\]
    pub const fn load_ohm(&self) -> f64 {
        self.motor.resistance_ohm()
    }

    /// 計算が振動も発散もしない、最大の負荷抵抗 \[Ω\]（[`SimMotor::max_resistance_ohm`] を参照）
    ///
    /// Trace: SPEC-PARAM-005
    pub fn max_load_ohm(&self, dt_s: f64) -> f64 {
        self.motor.max_resistance_ohm(dt_s)
    }

    /// インダクタンス \[H\] を変える
    ///
    /// Trace: SPEC-PARAM-004
    pub fn set_inductance_h(&mut self, inductance_h: f64) {
        self.motor.set_inductance(inductance_h);
    }

    /// インダクタンス \[H\]
    ///
    /// Trace: SPEC-PARAM-001
    pub const fn inductance_h(&self) -> f64 {
        self.motor.inductance_h()
    }

    /// 計算が振動も発散もしない、最小のインダクタンス \[H\]（[`SimMotor::min_inductance_h`] を参照）
    ///
    /// Trace: SPEC-PARAM-005
    pub fn min_inductance_h(&self, dt_s: f64) -> f64 {
        self.motor.min_inductance_h(dt_s)
    }

    /// 模擬モータのゲートが有効か
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn gate_on(&self) -> bool {
        self.motor.gate_on()
    }

    /// 模擬モータの時間を 1 ステップ進める
    ///
    /// Trace: SPEC-SIM-001
    pub fn step(&mut self, dt_s: f64) {
        self.motor.step(dt_s);
    }
}

/// Trace: SPEC-ARCH-001
impl HalInverter for SimInverter {
    fn set_pwm_voltage(&mut self, voltage_v: f64) {
        self.motor.apply_voltage(voltage_v);
    }

    fn read_current_a(&self) -> f64 {
        self.motor.current_a()
    }

    fn gate_shutdown(&mut self) {
        self.motor.open_gate();
    }

    /// 模擬モータにはハードウェアの遮断がない
    fn poll_hw_trip(&mut self) -> bool {
        false
    }
}

/// 仮想 PMSM の、今の物理量
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SimVecMeasure {
    /// 三相の電流 \[A\]（U・V・W）
    pub currents_a: [f32; 3],
    /// 三相の電圧 \[V\]（U・V・W。ゲート遮断中は 0）
    pub voltages_v: [f32; 3],
    /// 回転子の機械角 \[rad\]（0〜2π）
    pub angle_rad: f32,
    /// 回転子の機械角速度 \[rad/s\]
    pub speed_rad_s: f32,
    /// 発生トルク \[N·m\]
    pub torque_nm: f32,
}

/// 仮想 PMSM をつないだ模擬インバータ
#[derive(Debug, Clone, PartialEq)]
pub struct SimVecInverter {
    /// つながっている仮想 PMSM
    pmsm: SimPmsm,
}

impl SimVecInverter {
    /// 仮想 PMSM のパラメータを指定して生成する（停止・電流 0 A・機械角 0 rad・負荷 0 N·m・ゲート遮断）
    ///
    /// Trace: SPEC-VEC-018
    pub const fn new(cfg: SimVecInverterConfig) -> Self {
        Self {
            pmsm: SimPmsm::new(cfg),
        }
    }

    /// 負荷トルク \[N·m\] を変える（正の向きに回っている間だけ働く）
    ///
    /// Trace: SPEC-VEC-020
    pub fn set_load_torque(&mut self, load_nm: f32) {
        self.pmsm.set_load_torque(load_nm);
    }

    /// 負荷トルク \[N·m\]
    pub const fn load_nm(&self) -> f32 {
        self.pmsm.load_nm()
    }

    /// 動作中に仮想 PMSM の定数を変える（極対数は変わらない。[`SimPmsm::set_config`] を参照）
    ///
    /// Trace: SPEC-PARAM-010
    pub fn set_config(&mut self, cfg: SimVecInverterConfig) {
        self.pmsm.set_config(cfg);
    }

    /// 仮想 PMSM の今の定数
    ///
    /// Trace: SPEC-PARAM-010
    pub const fn config(&self) -> &SimVecInverterConfig {
        self.pmsm.config()
    }

    /// 仮想 PMSM のゲートが有効か
    ///
    /// Trace: SPEC-PARAM-009
    pub const fn gate_on(&self) -> bool {
        self.pmsm.gate_on()
    }

    /// 仮想 PMSM の今の物理量（波形で観測するため。制御には使わない）
    ///
    /// Trace: SPEC-PARAM-009
    pub fn measure(&self) -> SimVecMeasure {
        SimVecMeasure {
            currents_a: self.pmsm.currents(),
            voltages_v: self.pmsm.voltages_v(),
            angle_rad: self.pmsm.angle_rad(),
            speed_rad_s: self.pmsm.speed_rad_s(),
            torque_nm: self.pmsm.torque_nm(),
        }
    }

    /// 仮想 PMSM の時間を 1 ステップ進める
    ///
    /// Trace: SPEC-VEC-018
    pub fn step(&mut self, dt_s: f32) {
        self.pmsm.step(dt_s);
    }
}

/// Trace: SPEC-ARCH-001, SPEC-VEC-018
impl HalVectorInverter for SimVecInverter {
    fn set_phase_voltages(&mut self, vu_v: f32, vv_v: f32, vw_v: f32) {
        self.pmsm.apply_voltages(vu_v, vv_v, vw_v);
    }

    fn read_phase_currents(&self) -> [f32; 3] {
        self.pmsm.currents()
    }

    /// 機械角を返す（位置センサの代わり）
    fn read_rotor_angle_rad(&self) -> f32 {
        self.pmsm.angle_rad()
    }

    /// Trace: SPEC-VEC-019
    fn gate_shutdown(&mut self) {
        self.pmsm.open_gate();
    }

    /// 仮想 PMSM にはハードウェアの遮断がない
    fn poll_hw_trip(&mut self) -> bool {
        false
    }
}
