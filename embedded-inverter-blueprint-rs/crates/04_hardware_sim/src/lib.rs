//! # inv_hardware_sim — \[Hardware 層\] PC 用の模擬モータ
//!
//! - [`SimMotor`]: RL 一次遅れ回路。回路方程式 `V = R i + L di/dt` を前進オイラー法で積分する（V/f 制御用）。
//! - [`pmsm::SimPmsm`]: 仮想 PMSM。dq 軸の電圧方程式と運動方程式を積分する（ベクトル制御用）。
//!
//! どちらもインバータのゲートの状態を持つ。使うのは HAL 層の模擬インバータ（`inv_hal_sim`）だけにする。

pub mod pmsm;

/// RL 一次遅れ回路の模擬モータ
#[derive(Debug, Clone, PartialEq)]
pub struct SimMotor {
    /// 巻線抵抗 \[Ω\]（負荷相当。`set_resistance` で変えられる）
    resistance_ohm: f64,
    /// インダクタンス \[H\]（`set_inductance` で変えられる）
    inductance_h: f64,
    /// 電流 \[A\]
    current_a: f64,
    /// 印加電圧の指令 \[V\]（ゲート OFF のときは使わない）
    voltage_v: f64,
    /// ゲートが ON か（`open_gate` で OFF）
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

    /// インダクタンスを変更する（変えた瞬間の電流は変わらない）
    ///
    /// Trace: SPEC-PARAM-004
    pub fn set_inductance(&mut self, inductance_h: f64) {
        self.inductance_h = inductance_h;
    }

    /// インダクタンス \[H\]
    pub const fn inductance_h(&self) -> f64 {
        self.inductance_h
    }

    /// 計算が振動も発散もしない、最小のインダクタンス `R × dt` \[H\]（理由は [`max_resistance_ohm`](Self::max_resistance_ohm) と同じ）
    ///
    /// Trace: SPEC-PARAM-005
    pub fn min_inductance_h(&self, dt_s: f64) -> f64 {
        self.resistance_ohm * dt_s
    }

    /// 計算が振動も発散もしない、最大の抵抗 `L / dt` \[Ω\]
    ///
    /// 前進オイラー法では、1 ステップごとに目標との差が `1 - R dt / L` 倍になる。`R dt / L` が 1 を超えると、
    /// 実際のモータにない振動が出て、2 を超えると発散する。
    ///
    /// Trace: SPEC-PARAM-005
    pub fn max_resistance_ohm(&self, dt_s: f64) -> f64 {
        self.inductance_h / dt_s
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

    /// 電圧 \[V\] を掛け、ゲートを有効にする
    ///
    /// Trace: SPEC-SIM-001
    pub fn apply_voltage(&mut self, voltage_v: f64) {
        self.voltage_v = voltage_v;
        self.gate_on = true;
    }

    /// ゲートを遮断し、印加電圧を 0 V にする
    ///
    /// Trace: SPEC-SIM-001
    pub fn open_gate(&mut self) {
        self.gate_on = false;
        self.voltage_v = 0.0;
    }

    /// 現在の電流 \[A\]
    ///
    /// Trace: SPEC-SIM-001
    pub const fn current_a(&self) -> f64 {
        self.current_a
    }
}

#[cfg(test)]
mod tests {
    //! Hardware 層（模擬モータ）のコンポーネントテスト（UT-DRV-01〜04）
    //!
    //! - 目的: シミュレーションの物理モデル（RL 一次遅れ回路）を検証する（C 言語版の `test_hardware_sim_motor.cpp` と同じケース）
    //! - テストケース ID（UT-xx-nn）は `docs/design/test-design.md`、仕様 ID（SPEC-xx-nnn）は `spec/usdm/*.yaml` と対応する。
    //! - 各テストの doc コメントに、目的・技法・前提・手順・期待値と、検証する仕様（Verifies）を書く。

    use super::*;

    /// UT-DRV-01 一定電圧を加え続けると電流は V/R に収束する
    ///
    /// - **目的**: 模擬モータ（RL 一次遅れ回路）の前進オイラー積分が、定常電流 V/R を正しく再現することを確認する。
    /// - **技法**: 正常系
    /// - **前提**: R = 20 Ω、L = 0.5 H、`apply_voltage(200.0)`（ゲート ON）
    /// - **手順**:
    ///   1. `step(0.001)` を 1000 回呼ぶ（1 s = 時定数 L/R = 25 ms の 40 倍）
    /// - **期待値**:
    ///   - `current_a()` が 10.0 A に一致（誤差 1e-6 未満）
    /// - **Verifies**: SPEC-SIM-001
    #[test]
    fn current_converges_to_v_over_r() {
        let mut m = SimMotor::new(20.0, 0.5);
        m.apply_voltage(200.0);
        for _ in 0..1000 {
            m.step(0.001);
        }
        assert!((m.current_a() - 10.0).abs() < 1e-6);
    }

    /// UT-DRV-02 ゲート遮断後は印加電圧 0 V で電流が減衰する
    ///
    /// - **目的**: `open_gate` が模擬モータへの電圧印加を止めることを確認する（Fault 後の電流減衰の前提）。
    /// - **技法**: 正常系
    /// - **前提**: R = 5 Ω、L = 0.5 H、100 V で 1 ステップ通電（電流 > 0）
    /// - **手順**:
    ///   1. `open_gate()`
    ///   2. `step(0.01)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - `gate_on()` = `false`
    ///   - 電流が遮断前より小さい
    /// - **Verifies**: SPEC-SIM-001
    #[test]
    fn open_gate_removes_voltage() {
        let mut m = SimMotor::new(5.0, 0.5);
        m.apply_voltage(100.0);
        m.step(0.01);
        assert!(m.current_a() > 0.0);
        m.open_gate();
        assert!(!m.gate_on());
        let before = m.current_a();
        m.step(0.01);
        assert!(m.current_a() < before); // 減衰する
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

    /// UT-DRV-04 使える抵抗とインダクタンスの端では、電流が振動も発散もしない
    ///
    /// - **目的**: 受け付ける範囲の計算が正しく、範囲の端でも意味のある電流になることを確認する。
    /// - **技法**: 境界値分析（R × dt ÷ L = 1）と、範囲の外（2.2）との比較
    /// - **前提**: L = 0.5 H、刻み 10 ms
    /// - **手順**:
    ///   1. 最大の抵抗を求める
    ///   2. 50 Ω で 200 V を 100 ステップ掛ける
    ///   3. 110 Ω にして 100 ステップ進める
    ///   4. 最小のインダクタンスを求めて設定し、200 ステップ進める
    /// - **期待値**:
    ///   - 手順 1: 50 Ω（誤差 1e-9 未満）
    ///   - 手順 2: どのステップでも 4 A（V ÷ R）を超えず、最後は 4 A
    ///   - 手順 3: 1000 A を超える（発散する）
    ///   - 手順 4: 1.1 H で、電流は 200 V ÷ 110 Ω になる
    /// - **Verifies**: SPEC-PARAM-004, SPEC-PARAM-005
    #[test]
    fn limit_keeps_integration_stable() {
        let mut m = SimMotor::new(50.0, 0.5);
        assert!((m.max_resistance_ohm(0.01) - 50.0).abs() < 1e-9);
        m.apply_voltage(200.0);
        for _ in 0..100 {
            m.step(0.01);
            assert!(m.current_a() < 4.0 + 1e-9);
        }
        assert!((m.current_a() - 4.0).abs() < 1e-6);
        m.set_resistance(110.0);
        for _ in 0..100 {
            m.step(0.01);
        }
        assert!(m.current_a().abs() > 1000.0);

        let min = m.min_inductance_h(0.01);
        assert!((min - 1.1).abs() < 1e-9);
        m.set_inductance(min);
        assert!((m.inductance_h() - 1.1).abs() < 1e-9);
        for _ in 0..200 {
            m.step(0.01);
        }
        assert!((m.current_a() - 200.0 / 110.0).abs() < 1e-6);
    }
}
