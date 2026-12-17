//! # inv_driver_sim — \[ドライバ層\] PC 用模擬モータ
//!
//! - [`SimMotor`]: RL 一次遅れ回路。回路方程式 `V = R i + L di/dt` を前進オイラー法で積分する（V/f 制御用）。
//!   [`inv_hal::HalInverter`] を実装する。
//! - [`pmsm::SimPmsm`]: 仮想 PMSM。dq 軸の電圧方程式と運動方程式を積分する（ベクトル制御用）。
//!   [`inv_hal::HalVectorInverter`] を実装する。
//!
//! どちらも `app_main` から [`inv_app`](../inv_app/index.html) に注入される。

pub mod pmsm;

use inv_hal::HalInverter;

/// RL 一次遅れ回路の模擬モータ
#[derive(Debug, Clone, PartialEq)]
pub struct SimMotor {
    /// 巻線抵抗 \[Ω\]（負荷相当。`set_resistance` で変えられる）
    resistance_ohm: f64,
    /// インダクタンス \[H\]
    inductance_h: f64,
    /// 電流 \[A\]
    current_a: f64,
    /// 印加電圧の指令 \[V\]（ゲート OFF のときは使わない）
    voltage_v: f64,
    /// ゲートが ON か（`gate_shutdown` で OFF）
    gate_on: bool,
}

impl SimMotor {
    /// 抵抗 \[Ω\]・インダクタンス \[H\] を指定して生成する（電流 0 A・ゲート遮断）
    pub const fn new(resistance_ohm: f64, inductance_h: f64) -> Self {
        Self {
            resistance_ohm,
            inductance_h,
            current_a: 0.0,
            voltage_v: 0.0,
            gate_on: false,
        }
    }

    /// 抵抗値を変更する（負荷急変の模擬）
    ///
    /// Trace: SPEC-SIM-002
    pub fn set_resistance(&mut self, resistance_ohm: f64) {
        self.resistance_ohm = resistance_ohm;
    }

    /// 抵抗 \[Ω\]
    pub const fn resistance_ohm(&self) -> f64 {
        self.resistance_ohm
    }

    /// ゲートが有効か
    pub const fn gate_on(&self) -> bool {
        self.gate_on
    }

    /// 回路を 1 ステップ積分する（ゲート遮断中は印加電圧 0 V）
    ///
    /// `i[k+1] = i[k] + dt * (V - R i[k]) / L`
    ///
    /// Trace: SPEC-SIM-001
    pub fn step(&mut self, dt_s: f64) {
        let v = if self.gate_on { self.voltage_v } else { 0.0 };
        let di_dt = (v - self.resistance_ohm * self.current_a) / self.inductance_h;
        self.current_a += di_dt * dt_s;
    }
}

/// Trace: SPEC-ARCH-001
impl HalInverter for SimMotor {
    fn set_pwm_voltage(&mut self, voltage_v: f64) {
        self.voltage_v = voltage_v;
        self.gate_on = true;
    }

    fn read_current_a(&self) -> f64 {
        self.current_a
    }

    /// Trace: SPEC-SIM-001
    fn gate_shutdown(&mut self) {
        self.gate_on = false;
        self.voltage_v = 0.0;
    }

    /// 模擬モータにはハードウェアの遮断がない
    fn poll_hw_trip(&mut self) -> bool {
        false
    }
}

#[cfg(test)]
mod tests {
    //! ドライバ層（模擬モータ）の単体テスト（UT-DRV-01〜03）
    //!
    //! - 目的: シミュレーションの物理モデル（RL 一次遅れ回路）と HAL 実装を検証する（C 言語版にはないテスト）
    //! - テストケース ID（UT-xx-nn）は `docs/design/test-design.md`、仕様 ID（SPEC-xx-nnn）は `spec/usdm/*.yaml` と対応する。
    //! - 各テストの doc コメントに、目的・技法・前提・手順・期待値と、検証する仕様（Verifies）を書く。

    use super::*;

    /// UT-DRV-01 一定電圧を加え続けると電流は V/R に収束する
    ///
    /// - **目的**: 模擬モータ（RL 一次遅れ回路）の前進オイラー積分が、定常電流 V/R を正しく再現することを確認する。
    /// - **技法**: 正常系
    /// - **前提**: R = 20 Ω、L = 0.5 H、`set_pwm_voltage(200.0)`（ゲート ON）
    /// - **手順**:
    ///   1. `step(0.001)` を 1000 回呼ぶ（1 s = 時定数 L/R = 25 ms の 40 倍）
    /// - **期待値**:
    ///   - `read_current_a()` が 10.0 A に一致（誤差 1e-6 未満）
    /// - **Verifies**: SPEC-SIM-001
    #[test]
    fn current_converges_to_v_over_r() {
        let mut m = SimMotor::new(20.0, 0.5);
        m.set_pwm_voltage(200.0);
        for _ in 0..1000 {
            m.step(0.001);
        }
        assert!((m.read_current_a() - 10.0).abs() < 1e-6);
    }

    /// UT-DRV-02 ゲート遮断後は印加電圧 0 V で電流が減衰する
    ///
    /// - **目的**: HAL の `gate_shutdown` が模擬モータへの電圧印加を止めることを確認する（Fault 後の電流減衰の前提）。
    /// - **技法**: 正常系
    /// - **前提**: R = 5 Ω、L = 0.5 H、100 V で 1 ステップ通電（電流 > 0）
    /// - **手順**:
    ///   1. `gate_shutdown()`
    ///   2. `step(0.01)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - `gate_on()` = `false`
    ///   - 電流が遮断前より小さい
    /// - **Verifies**: SPEC-SIM-001
    #[test]
    fn gate_shutdown_removes_voltage() {
        let mut m = SimMotor::new(5.0, 0.5);
        m.set_pwm_voltage(100.0);
        m.step(0.01);
        assert!(m.read_current_a() > 0.0);
        m.gate_shutdown();
        assert!(!m.gate_on());
        let before = m.read_current_a();
        m.step(0.01);
        assert!(m.read_current_a() < before); // 減衰する
    }

    /// UT-DRV-03 負荷抵抗を変更できる
    ///
    /// - **目的**: シナリオの負荷急変（20 Ω → 5 Ω）に使う `set_resistance` が抵抗値を書き換えることを確認する。
    /// - **技法**: 正常系
    /// - **前提**: R = 20 Ω
    /// - **手順**:
    ///   1. `set_resistance(5.0)`
    /// - **期待値**:
    ///   - `resistance_ohm()` = 5.0 Ω
    /// - **Verifies**: SPEC-SIM-002
    #[test]
    fn set_resistance_changes_load() {
        let mut m = SimMotor::new(20.0, 0.5);
        m.set_resistance(5.0);
        assert!((m.resistance_ohm() - 5.0).abs() < f64::EPSILON);
    }
}
