//! TIM1: 中央揃えの相補 PWM、ADC の変換開始、ブレーキ入力による遮断
//!
//! `stm32g4xx-hal` 0.1 の PWM は、初期化の途中で出力を許可し（MOE = 1）、遮断中の端子のレベルと ADC への
//! 変換開始も設定できない。そのため、ここではレジスタを直接設定する。設定値は C 言語版と同じである。

use core::convert::Infallible;

use embedded_hal::digital::{self, OutputPin};
use embedded_hal::pwm::{self, SetDutyCycle};
use inv_hal_stm32::calc::dead_time_code;
use inv_hal_stm32::HardwareTrip;
use inv_hardware_stm32::mcu::stm32::{tim1::RegisterBlock, TIM1};

use crate::board::CLOCK_HZ;

/// キャリア周波数 \[Hz\]
pub const CARRIER_HZ: u32 = 10_000;
/// デッドタイム \[ns\]
const DEAD_TIME_NS: u32 = 1000;
/// 周期 \[カウント\]（中央揃えなので、キャリア 1 周期の半分）
#[allow(clippy::cast_possible_truncation)]
const PERIOD: u16 = (CLOCK_HZ / CARRIER_HZ / 2) as u16;
/// デッドタイムの設定値（範囲の外ならコンパイルエラー）
const DEAD_TIME: u8 = match dead_time_code(CLOCK_HZ, DEAD_TIME_NS) {
    Some(code) => code,
    None => panic!("dead time is out of range"),
};
/// ブレーキ入力のフィルタ（8 回続けて同じ値なら受け付ける。170 MHz で約 50 ns）
const BREAK_FILTER_8_CLOCKS: u8 = 3;
/// SR の BIF（ブレーキ入力による遮断の記録）
const SR_BIF: u32 = 1 << 7;
/// SR の UIF（更新イベント）
const SR_UIF: u32 = 1;

/// TIM1 のレジスタ
fn regs() -> &'static RegisterBlock {
    // SAFETY: 番地は固定で、いつでも有効。読んで書き戻すのは BDTR の MOE だけで、割り込み禁止区間の中
    // （起動時と `shutdown` を除く）で行う
    #[allow(unsafe_code)]
    unsafe {
        &*TIM1::ptr()
    }
}

/// SR のビットを消す（0 を書いたビットだけが消える）
fn clear_flag(flag: u32) {
    // SAFETY: ほかのビットには 1 を書くので、変わらない
    #[allow(unsafe_code)]
    regs().sr().write(|w| unsafe { w.bits(!flag) });
}

/// 初期化した PWM の部品（`inv_hal_stm32` に渡す）
pub struct Pwm {
    /// U・V・W 相
    pub phases: (Phase<0>, Phase<1>, Phase<2>),
    /// 出力の許可
    pub output: MainOutput,
    /// ブレーキ入力
    pub break_input: BreakInput,
}

/// 1 相のデューティ比（`start` でだけ作れる）
pub struct Phase<const N: usize>(());

impl<const N: usize> pwm::ErrorType for Phase<N> {
    type Error = Infallible;
}

impl<const N: usize> SetDutyCycle for Phase<N> {
    fn max_duty_cycle(&self) -> u16 {
        PERIOD
    }

    fn set_duty_cycle(&mut self, duty: u16) -> Result<(), Infallible> {
        // SAFETY: 比較値には、どの値を書いてもよい
        #[allow(unsafe_code)]
        regs().ccr(N).write(|w| unsafe { w.bits(u32::from(duty)) });
        Ok(())
    }
}

/// 全相の出力の許可（BDTR の MOE。`start` でだけ作れる）
pub struct MainOutput(());

impl digital::ErrorType for MainOutput {
    type Error = Infallible;
}

impl OutputPin for MainOutput {
    fn set_low(&mut self) -> Result<(), Infallible> {
        shutdown();
        Ok(())
    }

    fn set_high(&mut self) -> Result<(), Infallible> {
        regs().bdtr().modify(|_, w| w.moe().set_bit());
        Ok(())
    }
}

/// ブレーキ入力による遮断の記録（`start` でだけ作れる）
pub struct BreakInput(());

impl HardwareTrip for BreakInput {
    /// Trace: SPEC-HW-016
    fn is_tripped(&self) -> bool {
        regs().sr().read().bits() & SR_BIF != 0
    }

    /// ブレーキ入力が Low の間は、書いても消えない
    fn clear(&mut self) {
        clear_flag(SR_BIF);
    }
}

/// 全相の上下アームをオフにする（端子はオフのレベルに保つ）
///
/// Trace: SPEC-FW-004, SPEC-HW-008
pub fn shutdown() {
    regs().bdtr().modify(|_, w| w.moe().clear_bit());
}

/// 更新割り込みの要求を消す
pub fn clear_update() {
    clear_flag(SR_UIF);
}

/// 中央揃えの相補 PWM に設定して動かす（出力は遮断のまま）
///
/// Trace: SPEC-HW-003, SPEC-HW-004, SPEC-HW-006, SPEC-HW-009, SPEC-HW-015
pub fn start(tim: TIM1) -> Pwm {
    // ブレーキ入力（BKIN 端子）が Low の間、ハードウェアが MOE を 0 にする。自動では復帰しない（AOE = 0）
    tim.af1().write(|w| w.bkine().set_bit());
    // SAFETY: このブロックで書くどの値も、リファレンスマニュアルで使えると決まっている値である
    #[allow(unsafe_code)]
    unsafe {
        // OSSI / OSSR: 出力停止中も端子をオフのレベルに保ち、ハイインピーダンスにしない
        tim.bdtr().write(|w| {
            w.ossi().set_bit().ossr().set_bit();
            w.bke().set_bit().bkp().clear_bit().aoe().clear_bit();
            w.bkf().bits(BREAK_FILTER_8_CLOCKS).dtg().bits(DEAD_TIME)
        });
        tim.cr1().write(|w| w.arpe().set_bit().cms().bits(1)); // 中央揃え
        tim.cr2().write(|w| w.mms().bits(2)); // 更新イベントを TRGO に出す → ADC の変換開始
        tim.psc().write(|w| w.bits(0));
        tim.arr().write(|w| w.bits(u32::from(PERIOD)));
        // 中央揃えでは山と谷で更新が起きるので、1 回おきにしてキャリア 1 周期に 1 回とする
        tim.rcr().write(|w| w.bits(1));
        tim.ccmr1_output().write(|w| {
            w.oc1m().bits(6).oc1pe().set_bit(); // PWM モード 1、プリロードあり
            w.oc2m().bits(6).oc2pe().set_bit()
        });
        tim.ccmr2_output()
            .write(|w| w.oc3m().bits(6).oc3pe().set_bit());
        for phase in 0..3 {
            tim.ccr(phase).write(|w| w.bits(u32::from(PERIOD / 2))); // 線間電圧 0 V
        }
    }
    tim.ccer().write(|w| {
        w.cc1e().set_bit().cc1ne().set_bit();
        w.cc2e().set_bit().cc2ne().set_bit();
        w.cc3e().set_bit().cc3ne().set_bit()
    });
    tim.egr().write(|w| w.ug().set_bit()); // プリロードした値を反映する
    clear_flag(SR_UIF);
    tim.dier().write(|w| w.uie().set_bit());
    tim.cr1().modify(|_, w| w.cen().set_bit());
    Pwm {
        phases: (Phase(()), Phase(()), Phase(())),
        output: MainOutput(()),
        break_input: BreakInput(()),
    }
}
