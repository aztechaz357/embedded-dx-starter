//! ボードの初期化（クロック・ピン・割り込み）と、CPU の操作
//!
//! | 端子 | 用途 |
//! |---|---|
//! | PA8 / PA9 / PA10 | TIM1 の上アーム（U・V・W 相） |
//! | PB13 / PB14 / PB15 | TIM1 の下アーム（U・V・W 相） |
//! | PB12 | TIM1 のブレーキ入力（Low で PWM を遮断。過電流検出回路の出力をつなぐ） |
//! | PA0 / PA1 | U・V 相の電流（ADC1 のチャネル 1・2） |
//! | PA2 / PA3 | LPUART1（ST-LINK の仮想 COM ポート、115200 bps） |
//! | PA5 | 緑の LED（LD2） |
//!
//! クロックとピンは HAL クレートで設定する（端子に割り当てられない周辺回路の番号は、コンパイルエラーになる）。

use inv_hal_stm32::{Config, Stm32Inverter};
use inv_hardware_stm32::cortex_m;
use inv_hardware_stm32::cortex_m::peripheral::scb::SystemHandler;
use inv_hardware_stm32::cortex_m::peripheral::syst::SystClkSource;
use inv_hardware_stm32::cortex_m::peripheral::{DWT, NVIC};
use inv_hardware_stm32::mcu::gpio::{Output, PA5};
use inv_hardware_stm32::mcu::prelude::*;
use inv_hardware_stm32::mcu::pwr::{PwrExt, VoltageScale};
use inv_hardware_stm32::mcu::rcc::{
    Config as RccConfig, PllConfig, PllMDiv, PllNMul, PllRDiv, PllSrc,
};
use inv_hardware_stm32::mcu::stm32::{Interrupt, Peripherals};

use crate::adc::{self, InjectedAdc};
use crate::tim1::{self, BreakInput, MainOutput, Phase, Pwm};
use crate::uart::Uart;

/// CPU・TIM1・ADC のバスのクロック \[Hz\]
pub const CLOCK_HZ: u32 = 170_000_000;

/// 初期化した周辺回路
pub struct Board {
    /// ST-LINK の仮想 COM ポート
    pub uart: Uart,
    /// 緑の LED
    pub led: Led,
    /// 実機インバータの部品
    pub inverter: InverterParts,
    /// 割り込みの設定
    pub interrupts: Interrupts,
}

/// このボードの実機インバータ
pub type Inverter =
    Stm32Inverter<Phase<0>, Phase<1>, Phase<2>, MainOutput, InjectedAdc, BreakInput>;

/// 緑の LED（LD2）
pub struct Led(PA5<Output>);

impl Led {
    /// 点灯（`true`）・消灯（`false`）する
    pub fn set(&mut self, on: bool) {
        self.0.set_state(on.into());
    }
}

/// 実機インバータの部品（TIM1 と ADC1。出力は遮断のまま）
pub struct InverterParts {
    /// 三相の PWM
    pwm: Pwm,
    /// 電流計測（応答しなければ `None`）
    adc: Option<InjectedAdc>,
}

impl InverterParts {
    /// 実機インバータを組み立てる（設定が範囲外のときと、電流を計測できないときは `None`。ゲートは遮断のまま）
    ///
    /// Trace: SPEC-FW-001
    pub fn build(self, cfg: Config) -> Option<Inverter> {
        let Pwm {
            phases,
            output,
            break_input,
        } = self.pwm;
        Stm32Inverter::new(phases, output, self.adc?, break_input, cfg).ok()
    }
}

/// CPU の割り込みの設定
pub struct Interrupts(cortex_m::Peripherals);

/// 周辺回路を取り出して、ボードを初期化する（2 回目からは `None`）
///
/// Trace: SPEC-FW-001
pub fn take() -> Option<Board> {
    let (dp, mut cp) = (Peripherals::take()?, cortex_m::Peripherals::take()?);
    cp.DCB.enable_trace();
    cp.DWT.enable_cycle_counter();
    Some(init(dp, cp))
}

/// CPU のサイクル数を数える 32 ビットのカウンタ
pub fn cycle_count() -> u32 {
    DWT::cycle_count()
}

/// 次の割り込みまで CPU を止める
pub fn wait_for_interrupt() {
    cortex_m::asm::wfi();
}

/// PWM の出力を止め、電源を入れ直すまで停止する（CPU の異常とパニックのとき）
///
/// Trace: SPEC-FW-004
pub fn halt() -> ! {
    tim1::shutdown();
    cortex_m::interrupt::disable();
    loop {
        cortex_m::asm::nop();
    }
}

/// クロックを 170 MHz にし、ピン・UART・PWM・ADC を使えるようにする
///
/// Trace: SPEC-FW-001, SPEC-FW-007
fn init(dp: Peripherals, cp: cortex_m::Peripherals) -> Board {
    // HAL クレートは PWR の今の設定を読むが、PWR にクロックを供給しない
    dp.RCC.apb1enr1().modify(|_, w| w.pwren().set_bit());
    let _ = dp.RCC.apb1enr1().read(); // クロックが届くまで待つ

    // 16 MHz ÷ 4 × 85 ÷ 2 = 170 MHz。150 MHz を超えるにはブーストモードが要る
    let pwr = dp
        .PWR
        .constrain()
        .vos(VoltageScale::Range1 { enable_boost: true })
        .freeze();
    let mut rcc = dp.RCC.freeze(
        RccConfig::pll().pll_cfg(PllConfig {
            mux: PllSrc::HSI,
            m: PllMDiv::DIV_4,
            n: PllNMul::MUL_85,
            r: Some(PllRDiv::DIV_2),
            q: None,
            p: None,
        }),
        pwr,
    );

    // デバッガで止めたときは TIM1 も止め、PWM の出力をオフにする
    dp.DBGMCU
        .apb2_fz()
        .modify(|_, w| w.dbg_tim1_stop().set_bit());

    let gpioa = dp.GPIOA.split(&mut rcc);
    let gpiob = dp.GPIOB.split(&mut rcc);
    rcc.ahb2enr().modify(|_, w| w.adc12en().set_bit());
    rcc.apb2enr().modify(|_, w| w.tim1en().set_bit());
    rcc.apb1enr2().modify(|_, w| w.lpuart1en().set_bit());
    let _ = rcc.apb1enr2().read();

    let _current = (gpioa.pa0.into_analog(), gpioa.pa1.into_analog());
    let _serial = (
        gpioa.pa2.into_alternate::<12>(),
        gpioa.pa3.into_alternate::<12>(),
    );
    let _high_side = (
        gpioa.pa8.into_alternate::<6>(),
        gpioa.pa9.into_alternate::<6>(),
        gpioa.pa10.into_alternate::<6>(),
    );
    // ブレーキ入力は、配線が外れたら Low（遮断）になるようにプルダウンする
    let _break = gpiob.pb12.into_pull_down_input().into_alternate::<6>();
    let _low_side = (
        gpiob.pb13.into_alternate::<6>(),
        gpiob.pb14.into_alternate::<6>(),
        gpiob.pb15.into_alternate::<4>(), // W 相の下アームだけ番号が違う
    );

    let uart = Uart::start(dp.LPUART1);
    let pwm = tim1::start(dp.TIM1);
    let adc = adc::start(dp.ADC1, dp.ADC12_COMMON);
    Board {
        uart,
        led: Led(gpioa.pa5.into_push_pull_output()),
        inverter: InverterParts { pwm, adc },
        interrupts: Interrupts(cp),
    }
}

impl Interrupts {
    /// 優先度を決め、PWM の更新・UART の受信・制御周期の割り込みを始める
    ///
    /// Trace: SPEC-FW-001
    pub fn start(self, control_hz: u32) {
        let mut cp = self.0;
        // SAFETY: 割り込みの処理は critical-section で排他しているので、どの優先度でも共有データを壊さない。
        // unmask は、割り込みの処理が使うデータ（TASK・受信バッファ）の準備が済んだ後に呼んでいる
        #[allow(unsafe_code)]
        unsafe {
            cp.NVIC.set_priority(Interrupt::TIM1_UP_TIM16, 1 << 4);
            cp.NVIC.set_priority(Interrupt::LPUART, 14 << 4);
            cp.SCB.set_priority(SystemHandler::SysTick, 15 << 4);
            NVIC::unmask(Interrupt::TIM1_UP_TIM16);
            NVIC::unmask(Interrupt::LPUART);
        }
        cp.SYST.set_clock_source(SystClkSource::Core);
        cp.SYST.set_reload(CLOCK_HZ / control_hz - 1);
        cp.SYST.clear_current();
        cp.SYST.enable_interrupt();
        cp.SYST.enable_counter();
    }
}

/// 指定した時間以上待つ \[µs\]
pub fn delay_us(us: u32) {
    cortex_m::asm::delay(us * (CLOCK_HZ / 1_000_000));
}
