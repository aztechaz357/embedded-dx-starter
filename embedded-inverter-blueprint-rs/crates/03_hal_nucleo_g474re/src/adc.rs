//! ADC1: PWM に同期した U・V 相の電流計測（注入変換）

use inv_hal_stm32::PhaseCurrentAdc;
use inv_hardware_stm32::mcu::stm32::{ADC1, ADC12_COMMON};

use crate::board::delay_us;

/// ADC 電圧レギュレータの起動時間 \[µs\]（データシートの最大値 20 µs）
const REGULATOR_STARTUP_US: u32 = 20;
/// ADC の応答を待つ上限 \[µs\]（最初の計測はキャリア 1 周期後に終わる）
const TIMEOUT_US: u32 = 1000;
/// U・V 相のチャネル（PA0・PA1）
const CHANNELS: [u8; 2] = [1, 2];
/// サンプリング時間の設定値（47.5 クロック）
const SAMPLE_47_5: u8 = 4;

/// ハードウェアが PWM に同期して変換した結果
pub struct InjectedAdc(ADC1);

/// 前回読んだ後に、新しい変換が 1 回も終わっていない
#[derive(Debug)]
pub struct NoNewSample;

impl PhaseCurrentAdc for InjectedAdc {
    type Error = NoNewSample;

    /// 最新の変換値を読む
    ///
    /// キャリア周期ごとに変換するので、制御周期の間に 1 回も終わっていなければ故障とする。
    ///
    /// Trace: SPEC-HW-006, SPEC-HW-014
    fn read_counts(&self) -> Result<[u16; 2], NoNewSample> {
        if self.0.isr().read().jeos().bit_is_clear() {
            return Err(NoNewSample);
        }
        self.0.isr().write(|w| w.jeos().clear_bit_by_one());
        Ok([
            self.0.jdr1().read().jdata().bits(),
            self.0.jdr2().read().jdata().bits(),
        ])
    }
}

/// 条件が成り立つまで待つ（時間切れなら `None`）
fn wait(ready: impl Fn() -> bool) -> Option<()> {
    for _ in 0..TIMEOUT_US {
        if ready() {
            return Some(());
        }
        delay_us(1);
    }
    None
}

/// ADC を校正し、TIM1 に同期した二相の電流計測を始める（TIM1 は先に動かしておく）
///
/// 最初の計測が終わるまで待つ。応答がなければ `None`。
///
/// Trace: SPEC-HW-006, SPEC-HW-013
pub fn start(adc: ADC1, common: ADC12_COMMON) -> Option<InjectedAdc> {
    common.ccr().modify(|_, w| w.ckmode().sync_div4());

    // ディープパワーダウンを解除してから、電圧レギュレータを入れる
    adc.cr().write(|w| w.deeppwd().clear_bit());
    adc.cr()
        .write(|w| w.deeppwd().clear_bit().advregen().set_bit());
    delay_us(REGULATOR_STARTUP_US);

    adc.cr().modify(|_, w| w.adcal().set_bit());
    wait(|| adc.cr().read().adcal().bit_is_clear())?;
    delay_us(1); // 校正の終了から ADEN までに 4 クロック以上あける

    adc.cr().modify(|_, w| w.aden().set_bit());
    wait(|| adc.isr().read().adrdy().bit_is_set())?;

    // SAFETY: どの値も、リファレンスマニュアルで使えると決まっている値である
    #[allow(unsafe_code)]
    unsafe {
        adc.smpr1().modify(|_, w| {
            w.smp(CHANNELS[0]).bits(SAMPLE_47_5);
            w.smp(CHANNELS[1]).bits(SAMPLE_47_5)
        });
        adc.cfgr().modify(|_, w| w.jqdis().set_bit());
        // 変換 2 回（U → V）、TIM1_TRGO（JEXTSEL = 0）の立ち上がりで開始
        adc.jsqr().write(|w| {
            w.jl().bits(1).jextsel().bits(0).jexten().bits(1);
            w.jsq1().bits(CHANNELS[0]).jsq2().bits(CHANNELS[1])
        });
    }
    adc.cr().modify(|_, w| w.jadstart().set_bit());

    // 計測前の 0 カウントを大電流と読み違えないよう、最初の計測を待つ
    wait(|| adc.isr().read().jeos().bit_is_set())?;
    Some(InjectedAdc(adc))
}
