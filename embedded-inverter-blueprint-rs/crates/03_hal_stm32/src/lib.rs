//! # inv_hal_stm32 — \[HAL 層\] embedded-hal による三相 PWM インバータ
//!
//! [`inv_hal::HalInverter`] を `embedded-hal` 1.0 のトレイトの上に実装する。対象は STM32G474 だが、
//! 同じトレイトを実装したマイコンならそのまま使える。
//!
//! | 役割 | 使うトレイト |
//! |---|---|
//! | 三相の PWM | [`SetDutyCycle`] × 3 |
//! | ゲートの許可・遮断 | [`OutputPin`]（ゲートドライバの EN 端子など。High で許可） |
//! | 電流計測 | [`PhaseCurrentAdc`]（`embedded-hal` 1.0 には ADC のトレイトがないため、ここで定義する） |
//! | ハードウェアの遮断の記録 | [`HardwareTrip`]（同じ理由で、ここで定義する） |
//!
//! ## 使い方
//!
//! 1. ボードの初期化（マイコンの HAL クレートで行う）: クロック、ピン、中央揃えの相補 PWM とデッドタイム、
//!    PWM に同期した U・V 相の AD 変換、外部の遮断信号でゲートを遮断する回路（タイマのブレーキ入力）
//! 2. [`Stm32Inverter::new`] で組み立て、`InverterIo::new` で Middleware 層の入出力につないで、`InverterApp::new` に渡す
//! 3. PWM の更新割り込み（キャリア周期ごと）で [`Stm32Inverter::on_pwm_update`] を呼ぶ
//! 4. 制御周期ごとに `app.tick(dt)` を呼び、**続けて** `app.io_mut().hal_mut().set_frequency(app.freq_hz())` を呼ぶ
//!
//! 手順 4 で周波数を別に渡すのは、`HalInverter::set_pwm_voltage` の引数が電圧だけのためである。
//!
//! ## ハードウェアによる遮断
//!
//! 短絡のような速い過電流は、ソフトウェアの判定（制御周期ごと）では間に合わないので、ハードウェアで遮断する。
//! このクレートは遮断の記録を読んで上の層に伝え、記録が残っている間はゲートを有効にしない。
//!
//! ボード側の実装の例は `crates/03_hal_nucleo_g474re` にある。**実機では未確認。**
#![cfg_attr(not(test), no_std)]

pub mod calc;

use core::cell::Cell;

use embedded_hal::digital::OutputPin;
use embedded_hal::pwm::SetDutyCycle;
use inv_hal::HalInverter;
use inv_library::TWO_PI;

/// U・V 相の電流を測った最新の AD 変換値を返すもの
///
/// 変換そのものは PWM に同期してハードウェアで行い、ここでは結果だけを読む。
/// `Fn() -> Result<[u16; 2], E>` のクロージャにも実装している。
pub trait PhaseCurrentAdc {
    /// 計測の失敗を表す型
    type Error;

    /// U 相・V 相の順に AD 変換値 \[カウント\] を返す（最初の変換が終わる前は失敗を返すこと）
    fn read_counts(&self) -> Result<[u16; 2], Self::Error>;
}

impl<F, E> PhaseCurrentAdc for F
where
    F: Fn() -> Result<[u16; 2], E>,
{
    type Error = E;

    fn read_counts(&self) -> Result<[u16; 2], E> {
        self()
    }
}

/// 外部の遮断信号（過電流検出回路など）で、ハードウェアがゲートを遮断した記録
///
/// 遮断そのものはハードウェアで行う。信号が戻っても、ゲートは自動で有効に戻らないこと。
pub trait HardwareTrip {
    /// 遮断の記録が残っているか
    fn is_tripped(&self) -> bool;

    /// 遮断の記録を消す（信号が続いている間は、消しても残る）
    fn clear(&mut self);
}

/// 設定（ボードとパワー回路で決まる値）
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Config {
    /// PWM のキャリア周波数 \[Hz\]（PWM の設定と同じ値にする）
    pub carrier_hz: u32,
    /// 直流電圧 \[V\]（固定値として扱う）
    pub vdc_v: f32,
    /// デューティ比の上限（0.5 より大きく 1.0 以下）
    pub max_duty: f32,
    /// 電流センサの換算係数 \[A/カウント\]（符号で向きを表す）
    pub current_a_per_count: f32,
    /// 0 A のときの ADC 値 \[カウント\]
    pub current_offset_count: f32,
}

impl Config {
    /// 設定が使える範囲にあるか（NaN は範囲外とする）
    ///
    /// Trace: SPEC-HW-013
    fn is_valid(&self) -> bool {
        self.carrier_hz >= CARRIER_MIN_HZ
            && self.vdc_v.is_finite()
            && self.vdc_v > 0.0
            && self.max_duty > 0.5
            && self.max_duty <= 1.0
            && self.current_a_per_count.is_finite()
            && self.current_a_per_count != 0.0
            && (0.0..=4095.0).contains(&self.current_offset_count)
    }
}

/// 組み立ての失敗（どの場合もゲートは遮断している）
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InitError {
    /// 設定が範囲外
    InvalidConfig,
    /// PWM の分解能が足りない（周期が 100 カウント未満）
    PwmResolution,
    /// PWM またはゲートの操作に失敗した
    Output,
    /// 電流を計測できない
    CurrentAdc,
}

/// 観測のために読み出す、今の値（配列は U・V・W 相の順）
#[derive(Debug, Default, Clone, Copy, PartialEq)]
pub struct Measure {
    /// ゲートが有効か（ハードウェアが遮断した後は `false`）
    pub gate_on: bool,
    /// 保護の判定に使った相電流 \[A\]（計測できなければ無限大）
    pub current_a: [f32; 3],
    /// 出している相電圧の、キャリア周期の平均 \[V\]
    pub voltage_v: [f32; 3],
    /// デューティ比（上アームのオン比率）
    pub duty: [f32; 3],
    /// U 相の位相 \[rad\]（0 以上 2π 未満）
    pub phase_rad: f32,
}

/// キャリア周波数の下限 \[Hz\]
const CARRIER_MIN_HZ: u32 = 2000;
/// PWM の周期の下限 \[カウント\]（デューティ比の分解能 1% を確保する）
const PERIOD_MIN_COUNT: u16 = 100;

/// 三相 PWM インバータ
///
/// * `U`・`V`・`W` — 各相の PWM チャネル（相補出力とデッドタイムは設定済みのもの）
/// * `G` — ゲートの許可端子
/// * `A` — 電流計測
/// * `T` — ハードウェアの遮断の記録
#[derive(Debug)]
pub struct Stm32Inverter<U, V, W, G, A, T> {
    /// 三相の PWM チャネル
    pwm: (U, V, W),
    /// ゲートの許可端子
    gate: G,
    /// 電流計測
    adc: A,
    /// ハードウェアの遮断の記録
    trip: T,
    /// 設定
    cfg: Config,
    /// 線間電圧の指令（実効値）\[V\]
    voltage_v: f32,
    /// 出力周波数の指令 \[Hz\]
    freq_hz: f32,
    /// U 相の位相 \[回転\]
    phase_turns: f32,
    /// PWM に書いた、三相のデューティ比
    duty: [f32; 3],
    /// 直近に読んだ U・V 相の電流 \[A\]（`read_current_a` は `&self` なので `Cell` に残す）
    current_a: Cell<[f32; 2]>,
    /// ゲートが有効か
    gate_on: bool,
    /// PWM またはゲートの操作に失敗したか（一度失敗したら戻さない）
    failed: bool,
}

impl<U, V, W, G, A, T> Stm32Inverter<U, V, W, G, A, T>
where
    U: SetDutyCycle,
    V: SetDutyCycle,
    W: SetDutyCycle,
    G: OutputPin,
    A: PhaseCurrentAdc,
    T: HardwareTrip,
{
    /// ゲートを遮断してから、設定と電流計測を確かめて組み立てる
    ///
    /// # Errors
    ///
    /// 設定が範囲外、PWM の分解能不足、周辺回路の操作や電流計測の失敗。どの場合もゲートは遮断したままにする。
    ///
    /// Trace: SPEC-HW-009, SPEC-HW-013
    pub fn new(pwm: (U, V, W), gate: G, adc: A, trip: T, cfg: Config) -> Result<Self, InitError> {
        let mut inv = Self {
            pwm,
            gate,
            adc,
            trip,
            cfg,
            voltage_v: 0.0,
            freq_hz: 0.0,
            phase_turns: 0.0,
            duty: [0.5; 3],
            current_a: Cell::new([0.0; 2]),
            gate_on: false,
            failed: false,
        };
        inv.gate_shutdown();
        if !cfg.is_valid() {
            return Err(InitError::InvalidConfig);
        }
        let period = (inv.pwm.0.max_duty_cycle())
            .min(inv.pwm.1.max_duty_cycle())
            .min(inv.pwm.2.max_duty_cycle());
        if period < PERIOD_MIN_COUNT {
            return Err(InitError::PwmResolution);
        }
        if inv.failed {
            return Err(InitError::Output);
        }
        if inv.adc.read_counts().is_err() {
            return Err(InitError::CurrentAdc);
        }
        Ok(inv)
    }

    /// 出力周波数の指令 \[Hz\] を設定する（`app.tick` の直後に `app.freq_hz()` を渡す）
    ///
    /// 負・NaN・キャリア周波数の半分を超える値は 0 Hz として扱い、出力は 0 V になる。
    ///
    /// Trace: SPEC-HW-011, SPEC-HW-012
    #[allow(clippy::cast_possible_truncation, clippy::cast_precision_loss)]
    pub fn set_frequency(&mut self, freq_hz: f64) {
        let max_hz = f64::from(self.cfg.carrier_hz) / 2.0;
        self.freq_hz = if (0.0..=max_hz).contains(&freq_hz) {
            freq_hz as f32
        } else {
            0.0
        };
    }

    /// PWM の更新割り込みの処理（位相を進めて三相のデューティ比を更新する）
    ///
    /// ゲートの遮断中と、周波数の指令が 0 Hz のときは、三相のデューティ比をそろえる（線間電圧 0 V）。
    /// 周波数の渡し忘れで、モータに直流を流し続けないためである。
    ///
    /// Trace: SPEC-HW-002, SPEC-HW-012, SPEC-HW-017
    #[allow(clippy::cast_precision_loss)]
    pub fn on_pwm_update(&mut self) {
        if !self.gate_on {
            self.phase_turns = 0.0;
        }
        let duty = if self.gate_on && self.freq_hz > 0.0 {
            calc::duty(
                self.voltage_v,
                self.cfg.vdc_v,
                self.phase_turns,
                self.cfg.max_duty,
            )
        } else {
            [0.5; 3]
        };
        if self.write_duty(duty).is_err() {
            self.failed = true;
            self.gate_shutdown();
            return;
        }
        self.phase_turns += self.freq_hz / self.cfg.carrier_hz as f32;
        if self.phase_turns >= 1.0 {
            self.phase_turns -= 1.0;
        }
    }

    /// ゲートが有効か
    pub const fn gate_on(&self) -> bool {
        self.gate_on
    }

    /// 観測のために、今の値をまとめて読む（出力と保護の動作には影響しない）
    ///
    /// 電流は AD 変換値を読み直さず、保護の判定で読んだ値を返す。読み直すと変換終了の記録が消え、
    /// 次の判定が計測の故障と誤るためである。
    ///
    /// Trace: SPEC-HW-018
    pub fn measure(&self) -> Measure {
        let gate_on = self.gate_on && !self.trip.is_tripped();
        let [iu_a, iv_a] = self.current_a.get();
        // 遮断中は、デューティ比が残っていても電圧は出ない
        let vdc_v = if gate_on { self.cfg.vdc_v } else { 0.0 };
        Measure {
            gate_on,
            current_a: [iu_a, iv_a, -iu_a - iv_a],
            voltage_v: calc::phase_voltage(self.duty, vdc_v),
            duty: self.duty,
            phase_rad: self.phase_turns * TWO_PI,
        }
    }

    /// 三相のデューティ比（0〜1）を PWM に書く
    ///
    /// Trace: SPEC-HW-002
    fn write_duty(&mut self, duty: [f32; 3]) -> Result<(), ()> {
        write_channel(&mut self.pwm.0, duty[0])?;
        write_channel(&mut self.pwm.1, duty[1])?;
        write_channel(&mut self.pwm.2, duty[2])?;
        self.duty = duty;
        Ok(())
    }
}

/// 1 相のデューティ比（0〜1）を、チャネルの分解能に合わせて書く
#[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
fn write_channel<P: SetDutyCycle>(channel: &mut P, duty: f32) -> Result<(), ()> {
    let count = (duty * f32::from(channel.max_duty_cycle()) + 0.5) as u16;
    channel.set_duty_cycle(count).map_err(|_| ())
}

/// Trace: SPEC-HW-001
impl<U, V, W, G, A, T> HalInverter for Stm32Inverter<U, V, W, G, A, T>
where
    U: SetDutyCycle,
    V: SetDutyCycle,
    W: SetDutyCycle,
    G: OutputPin,
    A: PhaseCurrentAdc,
    T: HardwareTrip,
{
    /// 線間電圧の実効値 \[V\] を指令し、遮断中ならゲートを有効にする
    ///
    /// 負・無限大・NaN は 0 V として扱う。周辺回路の操作に失敗した後は、ゲートを有効にしない。
    /// ハードウェアの遮断の記録が残っている間も有効にしない。
    ///
    /// Trace: SPEC-HW-002, SPEC-HW-008, SPEC-HW-011, SPEC-HW-016, SPEC-HW-017
    #[allow(clippy::cast_possible_truncation)]
    fn set_pwm_voltage(&mut self, voltage_v: f64) {
        let voltage_v = voltage_v as f32;
        self.voltage_v = if voltage_v.is_finite() && voltage_v >= 0.0 {
            voltage_v
        } else {
            0.0
        };
        // 運転中はゲートを操作し直さない（ハードウェアが遮断した直後に、有効に戻してしまわないため）
        if self.failed || self.gate_on || self.trip.is_tripped() {
            return;
        }
        if self.gate.set_high().is_ok() {
            self.gate_on = true;
        } else {
            self.failed = true;
            self.gate_shutdown();
        }
    }

    /// 三相のうち絶対値が最大の相の電流 \[A\]（符号付き）
    ///
    /// 計測できないとき、または周辺回路の操作に失敗した後は無限大を返す。Application 層はこれを過電流と判定して止まる。
    ///
    /// Trace: SPEC-HW-007, SPEC-HW-014, SPEC-HW-017
    fn read_current_a(&self) -> f64 {
        let (phases, peak_a) = match self.adc.read_counts() {
            Ok(counts) if !self.failed => {
                let [iu_a, iv_a] = counts.map(|c| {
                    (f32::from(c) - self.cfg.current_offset_count) * self.cfg.current_a_per_count
                });
                ([iu_a, iv_a], f64::from(calc::peak_current(iu_a, iv_a)))
            }
            _ => ([f32::INFINITY; 2], f64::INFINITY),
        };
        self.current_a.set(phases);
        peak_a
    }

    /// ゲートを遮断し、三相のデューティ比をそろえる
    ///
    /// Trace: SPEC-HW-008, SPEC-HW-017
    fn gate_shutdown(&mut self) {
        // 何よりも先に出力を止める
        let gate = self.gate.set_low().map_err(|_| ());
        self.gate_on = false;
        self.voltage_v = 0.0;
        self.freq_hz = 0.0;
        // 遮断できなかったときも、線間電圧が 0 V になるようにしておく
        let duty = self.write_duty([0.5; 3]);
        if gate.and(duty).is_err() {
            self.failed = true;
        }
    }

    /// ハードウェアの遮断の記録を読んで消す
    ///
    /// Trace: SPEC-HW-016
    fn poll_hw_trip(&mut self) -> bool {
        let tripped = self.trip.is_tripped();
        if tripped {
            self.trip.clear();
        }
        tripped
    }
}

#[cfg(test)]
mod tests;
