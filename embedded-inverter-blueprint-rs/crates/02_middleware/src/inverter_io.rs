//! インバータの入出力（計測・電圧の指令・遮断）
//!
//! Application 層の代わりに HAL を呼ぶ、ただ 1 つの部品。Application 層は [`InverterPort`]・[`VecInverterPort`] だけを使うので、
//! HAL 層（`inv_hal`）に依存しない（SPEC-ARCH-002）。C 言語版の `inverter_io.c` に当たる。
//!
//! ```mermaid
//! flowchart LR
//!     APP["inv_app<br/>InverterApp#lt;P: InverterPort#gt;"] --> IO["InverterIo#lt;H#gt;"]
//!     IO --> HAL["inv_hal<br/>trait HalInverter"]
//!     SIM["HAL 層の実装"] -.->|"impl"| HAL
//! ```

use inv_hal::{HalInverter, HalVectorInverter};

use crate::vector::Abc;

/// V/f 制御の 1 回分の計測結果
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct InverterInput {
    /// 電流 \[A\]（符号付き）
    pub current_a: f64,
    /// 前回の計測の後に、ハードウェアがゲートを遮断したか
    pub hw_tripped: bool,
}

/// ベクトル制御の 1 回分の計測結果
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VecInverterInput {
    /// 三相の電流 \[A\]
    pub current_a: Abc,
    /// 回転子の機械角 \[rad\]（0〜2π）
    pub mech_angle_rad: f32,
    /// 前回の計測の後に、ハードウェアがゲートを遮断したか
    pub hw_tripped: bool,
}

/// V/f 制御の入出力（Application 層から見たインバータ）
pub trait InverterPort {
    /// 電流とハードウェア遮断の記録を 1 回ずつ読む（記録は読むと消えるので、制御周期に 1 回だけ呼ぶ）
    fn measure(&mut self) -> InverterInput;

    /// 電圧 \[V\] を指令する（ゲートが遮断中なら再有効化する）
    fn output(&mut self, voltage_v: f64);

    /// ゲートを遮断し、出力を即座に停止する
    fn shutdown(&mut self);
}

/// ベクトル制御の入出力（Application 層から見たインバータ）
pub trait VecInverterPort {
    /// 三相の電流・機械角・ハードウェア遮断の記録を 1 回ずつ読む（制御周期に 1 回だけ呼ぶ）
    fn measure(&mut self) -> VecInverterInput;

    /// 三相の電圧 \[V\] を指令する（ゲートが遮断中なら再有効化する）
    fn output(&mut self, voltage_v: &Abc);

    /// ゲートを遮断し、出力を即座に停止する
    fn shutdown(&mut self);
}

/// HAL につないだ V/f 制御の入出力
#[derive(Debug)]
pub struct InverterIo<H> {
    /// つないだ HAL の実装
    hal: H,
}

impl<H: HalInverter> InverterIo<H> {
    /// HAL の実装につなぐ（HAL はまだ呼ばない）
    pub const fn new(hal: H) -> Self {
        Self { hal }
    }

    /// つないだ HAL の実装への参照
    pub const fn hal(&self) -> &H {
        &self.hal
    }

    /// つないだ HAL の実装への可変参照（模擬モータの時間を進めるなど、main が HAL にない操作をするために使う）
    pub fn hal_mut(&mut self) -> &mut H {
        &mut self.hal
    }
}

/// Trace: SPEC-ARCH-001, SPEC-ARCH-002
impl<H: HalInverter> InverterPort for InverterIo<H> {
    /// Trace: SPEC-PROT-009
    fn measure(&mut self) -> InverterInput {
        InverterInput {
            current_a: self.hal.read_current_a(),
            hw_tripped: self.hal.poll_hw_trip(),
        }
    }

    /// Trace: SPEC-VF-004
    fn output(&mut self, voltage_v: f64) {
        self.hal.set_pwm_voltage(voltage_v);
    }

    /// Trace: SPEC-PROT-003
    fn shutdown(&mut self) {
        self.hal.gate_shutdown();
    }
}

/// HAL につないだベクトル制御の入出力
#[derive(Debug)]
pub struct VecInverterIo<H> {
    /// つないだ HAL の実装
    hal: H,
}

impl<H: HalVectorInverter> VecInverterIo<H> {
    /// HAL の実装につなぐ（HAL はまだ呼ばない）
    pub const fn new(hal: H) -> Self {
        Self { hal }
    }

    /// つないだ HAL の実装への参照
    pub const fn hal(&self) -> &H {
        &self.hal
    }

    /// つないだ HAL の実装への可変参照（仮想 PMSM の時間を進めるなど、main が HAL にない操作をするために使う）
    pub fn hal_mut(&mut self) -> &mut H {
        &mut self.hal
    }
}

/// Trace: SPEC-ARCH-001, SPEC-ARCH-002
impl<H: HalVectorInverter> VecInverterPort for VecInverterIo<H> {
    /// Trace: SPEC-VEC-010, SPEC-PROT-009
    fn measure(&mut self) -> VecInverterInput {
        let [u, v, w] = self.hal.read_phase_currents();
        VecInverterInput {
            current_a: Abc { u, v, w },
            mech_angle_rad: self.hal.read_rotor_angle_rad(),
            hw_tripped: self.hal.poll_hw_trip(),
        }
    }

    /// Trace: SPEC-VEC-010
    fn output(&mut self, voltage_v: &Abc) {
        self.hal
            .set_phase_voltages(voltage_v.u, voltage_v.v, voltage_v.w);
    }

    /// Trace: SPEC-PROT-003
    fn shutdown(&mut self) {
        self.hal.gate_shutdown();
    }
}

#[cfg(test)]
mod tests {
    //! 入出力のコンポーネントテスト（UT-IO-01〜04。C 版の `test_inverter_io.cpp` と同じケース）
    //!
    //! HAL に、呼ばれた順番と引数を記録する Fake を注入する。

    use super::*;
    use std::cell::RefCell;

    /// HAL の呼び出しの記録と、HAL が返す値
    #[derive(Default)]
    struct Log {
        /// 呼ばれた関数（順番どおり。計測は `&self` なので `RefCell` に入れる）
        calls: RefCell<Vec<&'static str>>,
        /// 最後の電圧指令の引数（V/f 制御）
        voltage_v: f64,
        /// 最後の電圧指令の引数（ベクトル制御）
        voltages_v: [f32; 3],
        /// `poll_hw_trip` が返す値（入力）
        hw_trip: bool,
    }

    impl Log {
        /// 呼び出しを記録する
        fn push(&self, name: &'static str) {
            self.calls.borrow_mut().push(name);
        }
    }

    impl HalInverter for Log {
        fn set_pwm_voltage(&mut self, voltage_v: f64) {
            self.push("pwm");
            self.voltage_v = voltage_v;
        }
        fn read_current_a(&self) -> f64 {
            self.push("current");
            -3.5
        }
        fn gate_shutdown(&mut self) {
            self.push("shutdown");
        }
        fn poll_hw_trip(&mut self) -> bool {
            self.push("poll");
            self.hw_trip
        }
    }

    impl HalVectorInverter for Log {
        fn set_phase_voltages(&mut self, vu_v: f32, vv_v: f32, vw_v: f32) {
            self.push("pwm");
            self.voltages_v = [vu_v, vv_v, vw_v];
        }
        fn read_phase_currents(&self) -> [f32; 3] {
            self.push("currents");
            [1.0, 2.0, -3.0]
        }
        fn read_rotor_angle_rad(&self) -> f32 {
            self.push("angle");
            0.5
        }
        fn gate_shutdown(&mut self) {
            self.push("shutdown");
        }
        fn poll_hw_trip(&mut self) -> bool {
            self.push("poll");
            self.hw_trip
        }
    }

    /// UT-IO-01 V/f 制御の計測は、電流・ハードウェア遮断の順に 1 回ずつ読む
    ///
    /// - **目的**: 遮断の記録は読むと消えるので、1 回の計測で 1 回だけ読むことを確認する。
    /// - **技法**: 呼び出しの順番の確認、同値分割（遮断なし / あり）
    /// - **手順**:
    ///   1. 遮断なしで計測し、続けて遮断ありで計測する
    /// - **期待値**:
    ///   - 電流 −3.5 A（符号付き）、遮断 = false → true、呼び出しは current → poll を 2 回
    /// - **Verifies**: SPEC-ARCH-001, SPEC-PROT-009
    #[test]
    #[allow(clippy::float_cmp)]
    fn measure_reads_current_then_trip() {
        let mut io = InverterIo::new(Log::default());
        assert!(io.hal().calls.borrow().is_empty());
        let input = io.measure();
        assert_eq!(input.current_a, -3.5);
        assert!(!input.hw_tripped);
        io.hal_mut().hw_trip = true;
        assert!(io.measure().hw_tripped);
        assert_eq!(
            *io.hal().calls.borrow(),
            ["current", "poll", "current", "poll"]
        );
    }

    /// UT-IO-02 V/f 制御の電圧指令と遮断を、そのまま HAL に伝える
    ///
    /// - **目的**: 電圧をそのまま渡し、遮断のときに余計な指令を出さないことを確認する。
    /// - **技法**: 呼び出しの順番と引数の確認
    /// - **手順**:
    ///   1. 120 V を指令し、続けて遮断する
    /// - **期待値**:
    ///   - 引数 = 120、呼び出し = pwm → shutdown
    /// - **Verifies**: SPEC-ARCH-001, SPEC-VF-004, SPEC-PROT-003
    #[test]
    #[allow(clippy::float_cmp)]
    fn output_and_shutdown_reach_hal() {
        let mut io = InverterIo::new(Log::default());
        io.output(120.0);
        io.shutdown();
        assert_eq!(io.hal().voltage_v, 120.0);
        assert_eq!(*io.hal().calls.borrow(), ["pwm", "shutdown"]);
    }

    /// UT-IO-03 ベクトル制御の計測は、三相の電流・機械角・ハードウェア遮断の順に 1 回ずつ読む
    ///
    /// - **目的**: 相を取り違えず、電流と角度を続けて読む（時刻のずれを小さくする）ことを確認する。
    /// - **技法**: 呼び出しの順番の確認
    /// - **手順**:
    ///   1. 遮断ありで計測する
    /// - **期待値**:
    ///   - 電流 (1, 2, −3) A、機械角 0.5 rad、遮断 = true、呼び出し = currents → angle → poll
    /// - **Verifies**: SPEC-ARCH-001, SPEC-VEC-010, SPEC-PROT-009
    #[test]
    #[allow(clippy::float_cmp)]
    fn vector_measure_reads_currents_angle_trip() {
        let mut io = VecInverterIo::new(Log::default());
        io.hal_mut().hw_trip = true;
        let input = io.measure();
        let expected = Abc {
            u: 1.0,
            v: 2.0,
            w: -3.0,
        };
        assert_eq!(input.current_a, expected);
        assert_eq!(input.mech_angle_rad, 0.5);
        assert!(input.hw_tripped);
        assert_eq!(*io.hal().calls.borrow(), ["currents", "angle", "poll"]);
    }

    /// UT-IO-04 ベクトル制御の電圧指令と遮断を、そのまま HAL に伝える
    ///
    /// - **目的**: 三相の電圧の相を取り違えないことを確認する。
    /// - **技法**: 呼び出しの順番と引数の確認
    /// - **手順**:
    ///   1. U・V・W = 10・20・−30 V を指令し、続けて遮断する
    /// - **期待値**:
    ///   - 引数 = (10, 20, −30)、呼び出し = pwm → shutdown
    /// - **Verifies**: SPEC-ARCH-001, SPEC-VEC-010, SPEC-PROT-003
    #[test]
    #[allow(clippy::float_cmp)]
    fn vector_output_and_shutdown_reach_hal() {
        let mut io = VecInverterIo::new(Log::default());
        io.output(&Abc {
            u: 10.0,
            v: 20.0,
            w: -30.0,
        });
        io.shutdown();
        assert_eq!(io.hal().voltages_v, [10.0, 20.0, -30.0]);
        assert_eq!(*io.hal().calls.borrow(), ["pwm", "shutdown"]);
    }
}
