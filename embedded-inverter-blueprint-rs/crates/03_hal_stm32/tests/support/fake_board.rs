//! 模擬の周辺回路（コンポーネントテストと統合テストで共用）
//!
//! - `embedded-hal` のトレイトを実装した模擬（`FakePwm`・`FakePin`・ADC のクロージャ）を使う。
//!   書き込んだ値はテストからも見えるよう、[`Board`] で共有する
//! - 共通の前提: キャリア 10 kHz、PWM の周期 8500 カウント、直流電圧 320 V、デューティ比の上限 0.95、
//!   電流の換算 0.02 A/カウント、0 A で 2048 カウント

// テスト対象の型は、取り込む側（クレートの中のテスト / 外の統合テスト）の use を使う。
// 片方だけが使う部品もある
#![allow(dead_code)]

use super::{Config, HardwareTrip, InitError, PhaseCurrentAdc, Stm32Inverter};
use embedded_hal::digital::{self, OutputPin};
use embedded_hal::pwm::{self, SetDutyCycle};
use std::cell::Cell;
use std::rc::Rc;

/// 模擬の故障
#[derive(Debug, Clone, Copy)]
pub struct Broken;

impl digital::Error for Broken {
    fn kind(&self) -> digital::ErrorKind {
        digital::ErrorKind::Other
    }
}

impl pwm::Error for Broken {
    fn kind(&self) -> pwm::ErrorKind {
        pwm::ErrorKind::Other
    }
}

/// 模擬の周辺回路の状態（HAL の実装とテストで共有する）
#[derive(Default)]
pub struct State {
    /// 各相の比較値 \[カウント\]
    pub duty: [Cell<u16>; 3],
    /// PWM の周期 \[カウント\]
    pub period: Cell<u16>,
    /// ゲートの許可端子が High か
    pub gate: Cell<bool>,
    /// 一度でもゲートが High になったか
    pub gate_was_high: Cell<bool>,
    /// U・V 相の AD 変換値（`None` なら計測の失敗）
    pub counts: Cell<Option<[u16; 2]>>,
    /// 各相の PWM の操作を失敗させる
    pub pwm_broken: [Cell<bool>; 3],
    /// ゲートを High にする操作を失敗させる
    pub gate_high_broken: Cell<bool>,
    /// ゲートを Low にする操作を失敗させる
    pub gate_low_broken: Cell<bool>,
    /// 外部の遮断信号が続いているか
    pub trip_input: Cell<bool>,
    /// ハードウェアの遮断の記録
    pub trip_latched: Cell<bool>,
}

impl State {
    /// 外部の遮断信号を入れる（ハードウェアがその場でゲートを遮断し、記録を残す）
    pub fn trip(&self) {
        self.trip_input.set(true);
        self.trip_latched.set(true);
        self.gate.set(false);
    }
}

pub type Board = Rc<State>;

/// 模擬の PWM チャネル（番号は相）
pub struct FakePwm(Board, usize);

impl pwm::ErrorType for FakePwm {
    type Error = Broken;
}

impl SetDutyCycle for FakePwm {
    fn max_duty_cycle(&self) -> u16 {
        self.0.period.get()
    }
    fn set_duty_cycle(&mut self, duty: u16) -> Result<(), Broken> {
        if self.0.pwm_broken[self.1].get() {
            return Err(Broken);
        }
        self.0.duty[self.1].set(duty);
        Ok(())
    }
}

/// 模擬のゲート許可端子
pub struct FakePin(Board);

impl digital::ErrorType for FakePin {
    type Error = Broken;
}

impl OutputPin for FakePin {
    fn set_low(&mut self) -> Result<(), Broken> {
        if self.0.gate_low_broken.get() {
            return Err(Broken);
        }
        self.0.gate.set(false);
        Ok(())
    }
    fn set_high(&mut self) -> Result<(), Broken> {
        if self.0.gate_high_broken.get() {
            return Err(Broken);
        }
        self.0.gate.set(true);
        self.0.gate_was_high.set(true);
        Ok(())
    }
}

/// 模擬のハードウェアの遮断の記録
pub struct FakeTrip(Board);

impl HardwareTrip for FakeTrip {
    fn is_tripped(&self) -> bool {
        self.0.trip_latched.get()
    }
    fn clear(&mut self) {
        self.0.trip_latched.set(self.0.trip_input.get());
    }
}

pub const CFG: Config = Config {
    carrier_hz: 10_000,
    vdc_v: 320.0,
    max_duty: 0.95,
    current_a_per_count: 0.02,
    current_offset_count: 2048.0,
};

/// 正常な周辺回路（電流 0 A。ゲートは直前まで有効だったことにする）
pub fn board() -> Board {
    let b = Board::default();
    b.period.set(8500);
    b.gate.set(true);
    b.counts.set(Some([2048; 2]));
    b
}

/// 模擬の周辺回路につないだ HAL の実装
pub type FakeInverter<A> = Stm32Inverter<FakePwm, FakePwm, FakePwm, FakePin, A, FakeTrip>;

/// 模擬の周辺回路で HAL の実装を組み立てる
pub fn build(b: &Board, cfg: Config) -> Result<FakeInverter<impl PhaseCurrentAdc>, InitError> {
    let ch = |i| FakePwm(b.clone(), i);
    let adc = {
        let b = b.clone();
        move || b.counts.get().ok_or(Broken)
    };
    let pwm = (ch(0), ch(1), ch(2));
    Stm32Inverter::new(pwm, FakePin(b.clone()), adc, FakeTrip(b.clone()), cfg)
}

/// U-V 間の電圧 \[V\]
pub fn line_uv(b: &Board) -> f64 {
    320.0 * (f64::from(b.duty[0].get()) - f64::from(b.duty[1].get())) / 8500.0
}

/// 三相の比較値がすべて等しいか（線間電圧 0 V）
pub fn is_zero_voltage(b: &Board) -> bool {
    b.duty[0] == b.duty[1] && b.duty[0] == b.duty[2]
}
