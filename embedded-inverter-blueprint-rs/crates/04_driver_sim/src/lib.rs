//! # inv_driver_sim — \[ドライバ層\] PC 用模擬モータ（RL 一次遅れ回路）
//!
//! 回路方程式 `V = R i + L di/dt` を前進オイラー法で積分する。
//! [`inv_hal::HalInverter`] を実装し、`app_main` から [`inv_app`](../inv_app/index.html) に注入される。

use inv_hal::HalInverter;

/// RL 一次遅れ回路の模擬モータ
#[derive(Debug, Clone, PartialEq)]
pub struct SimMotor {
    resistance_ohm: f64,
    inductance_h: f64,
    current_a: f64,
    voltage_v: f64,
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
    pub fn step(&mut self, dt_s: f64) {
        let v = if self.gate_on { self.voltage_v } else { 0.0 };
        let di_dt = (v - self.resistance_ohm * self.current_a) / self.inductance_h;
        self.current_a += di_dt * dt_s;
    }
}

impl HalInverter for SimMotor {
    fn set_pwm_voltage(&mut self, voltage_v: f64) {
        self.voltage_v = voltage_v;
        self.gate_on = true;
    }

    fn read_current_a(&self) -> f64 {
        self.current_a
    }

    fn gate_shutdown(&mut self) {
        self.gate_on = false;
        self.voltage_v = 0.0;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn current_converges_to_v_over_r() {
        let mut m = SimMotor::new(20.0, 0.5);
        m.set_pwm_voltage(200.0);
        for _ in 0..1000 {
            m.step(0.001);
        }
        assert!((m.read_current_a() - 10.0).abs() < 1e-6);
    }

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

    #[test]
    fn set_resistance_changes_load() {
        let mut m = SimMotor::new(20.0, 0.5);
        m.set_resistance(5.0);
        assert!((m.resistance_ohm() - 5.0).abs() < f64::EPSILON);
    }
}
