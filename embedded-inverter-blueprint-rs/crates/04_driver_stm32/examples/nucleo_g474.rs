//! inv_app と実機ドライバを、STM32G474 の周辺回路の型と組み合わせてリンクできることの確認（AT-04）
//!
//! ビルドの確認だけに使う。クロック、PWM に同期した AD 変換、PWM の更新割り込みを設定していないので、
//! マイコンに書き込んでもモータは回らない（最初の電流計測が済んでいないため、組み立てに失敗して止まる）。
//! 制御周期の割り込み（SysTick）と共有の書き方は、ボード側のコードの見本になる。
#![no_main]
#![no_std]

use cortex_m::peripheral::syst::SystClkSource;
use cortex_m::peripheral::DWT;
use cortex_m_rt::{entry, exception};
use inv_app::control_task::ControlTask;
use inv_app::{ControlConfig, InverterApp, InverterState};
use inv_driver_stm32::{Config, PhaseCurrentAdc, Stm32Inverter};
use stm32g4xx_hal::gpio::{Output, PA5};
use stm32g4xx_hal::prelude::*;
use stm32g4xx_hal::pwm::{ActiveHigh, ComplementaryEnabled, Pwm, PwmAdvExt, C1, C2, C3};
use stm32g4xx_hal::stm32::{Peripherals, ADC1, TIM1};
use stm32g4xx_hal::time::{ExtU32, RateExtU32};

/// CPU のクロック \[Hz\]（リセット直後の HSI。ボードの設定に合わせて変える）
const CORE_CLOCK_HZ: u32 = 16_000_000;
/// 制御周期の割り込みの周波数 \[Hz\]（0.01 s）
const CONTROL_HZ: u32 = 100;

/// 1 相の PWM チャネル（相補出力）
type Phase<C> = Pwm<TIM1, C, ComplementaryEnabled, ActiveHigh, ActiveHigh>;
/// このボードのドライバ
type Inverter = Stm32Inverter<Phase<C1>, Phase<C2>, Phase<C3>, PA5<Output>, InjectedAdc>;

/// 制御周期の処理（SysTick 割り込み・PWM の更新割り込み・メイン処理で共有する）
static TASK: ControlTask<Inverter> = ControlTask::new(0.01, CORE_CLOCK_HZ / CONTROL_HZ);

/// ハードウェアが PWM に同期して変換した結果を読む ADC
struct InjectedAdc(ADC1);

impl PhaseCurrentAdc for InjectedAdc {
    type Error = ();

    /// 変換が済むまでは失敗にする
    fn read_counts(&self) -> Result<[u16; 2], ()> {
        if self.0.isr().read().jeos().bit_is_set() {
            Ok([
                self.0.jdr1().read().jdata().bits(),
                self.0.jdr2().read().jdata().bits(),
            ])
        } else {
            Err(())
        }
    }
}

/// 異常時は、ゲートを有効にする処理が動かないように止まる
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    cortex_m::interrupt::disable();
    loop {
        core::hint::spin_loop();
    }
}

/// 制御周期の割り込み
#[exception]
fn SysTick() {
    TASK.on_timer(DWT::cycle_count, |app| {
        let freq_hz = app.freq_hz();
        app.hal_mut().set_frequency(freq_hz);
    });
}

/// PWM の更新割り込みで行う処理（割り込みの登録と要求フラグの消去は、ボードごとに用意する）
fn pwm_update() {
    TASK.with(|app| app.hal_mut().on_pwm_update());
}

/// 周辺回路を組み立てて app 層に注入し、HAL の関数がすべて使われる形にする
///
/// Verifies: SPEC-HW-001
#[entry]
fn main() -> ! {
    if let (Some(dp), Some(mut cp)) = (Peripherals::take(), cortex_m::Peripherals::take()) {
        let mut rcc = dp.RCC.constrain();
        let gpioa = dp.GPIOA.split(&mut rcc);
        let gpiob = dp.GPIOB.split(&mut rcc);
        let gate = gpioa.pa5.into_push_pull_output();

        let pins = (
            gpioa.pa8.into_alternate(),
            gpioa.pa9.into_alternate(),
            gpioa.pa10.into_alternate(),
        );
        let (_control, (u, v, w)) = dp
            .TIM1
            .pwm_advanced(pins, &mut rcc)
            .frequency(10.kHz())
            .with_deadtime(1000.nanos())
            .center_aligned()
            .finalize();
        let mut u = u.into_complementary(gpioa.pa11.into_alternate());
        let mut v = v.into_complementary(gpiob.pb0.into_alternate());
        let mut w = w.into_complementary(gpiob.pb15.into_alternate());
        u.enable();
        v.enable();
        w.enable();

        let cfg = Config {
            carrier_hz: 10_000,
            vdc_v: 320.0,
            max_duty: 0.95,
            current_a_per_count: 0.02,
            current_offset_count: 2048.0,
        };
        if let Ok(inv) = Stm32Inverter::new((u, v, w), gate, InjectedAdc(dp.ADC1), cfg) {
            let vf = ControlConfig {
                v_per_hz: 4.0,
                max_voltage_v: 200.0,
                accel_rate_hz_s: 50.0,
                oc_threshold_a: 15.0,
            };
            TASK.install(InverterApp::new(inv, vf));

            cp.DCB.enable_trace();
            cp.DWT.enable_cycle_counter();
            cp.SYST.set_clock_source(SystClkSource::Core);
            cp.SYST.set_reload(CORE_CLOCK_HZ / CONTROL_HZ - 1);
            cp.SYST.clear_current();
            cp.SYST.enable_counter();
            cp.SYST.enable_interrupt();

            TASK.with(|app| app.start(50.0));
            while TASK.with(|app| app.state()) != Some(InverterState::Fault) {
                pwm_update();
                core::hint::black_box(TASK.timing());
            }
        }
    }
    loop {
        core::hint::spin_loop();
    }
}
