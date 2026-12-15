//! inv_app と実機ドライバを、STM32G474 の周辺回路の型と組み合わせてリンクできることの確認（AT-04）
//!
//! ビルドの確認だけに使う。クロック、PWM に同期した AD 変換、割り込みを設定していないので、
//! マイコンに書き込んでもモータは回らない（最初の電流計測が済んでいないため、組み立てに失敗して止まる）。
#![no_main]
#![no_std]

use cortex_m_rt::entry;
use inv_app::{ControlConfig, InverterApp};
use inv_driver_stm32::{Config, Stm32Inverter};
use stm32g4xx_hal::prelude::*;
use stm32g4xx_hal::pwm::PwmAdvExt;
use stm32g4xx_hal::stm32::Peripherals;
use stm32g4xx_hal::time::{ExtU32, RateExtU32};

/// 異常時は、ゲートを有効にする処理が動かないように止まる
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    loop {
        core::hint::spin_loop();
    }
}

/// 周辺回路を組み立てて app 層に注入し、HAL の関数がすべて使われる形にする
///
/// Verifies: SPEC-HW-001
#[entry]
fn main() -> ! {
    if let Some(dp) = Peripherals::take() {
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

        // ハードウェアが PWM に同期して変換した結果を読む（変換が済むまでは失敗にする）
        let adc = dp.ADC1;
        let currents = || {
            if adc.isr().read().jeos().bit_is_set() {
                Ok([
                    adc.jdr1().read().jdata().bits(),
                    adc.jdr2().read().jdata().bits(),
                ])
            } else {
                Err(())
            }
        };

        let cfg = Config {
            carrier_hz: 10_000,
            vdc_v: 320.0,
            max_duty: 0.95,
            current_a_per_count: 0.02,
            current_offset_count: 2048.0,
        };
        if let Ok(inv) = Stm32Inverter::new((u, v, w), gate, currents, cfg) {
            let vf = ControlConfig {
                v_per_hz: 4.0,
                max_voltage_v: 200.0,
                accel_rate_hz_s: 50.0,
                oc_threshold_a: 15.0,
            };
            let mut app = InverterApp::new(inv, vf);
            app.start(50.0);
            app.tick(0.01);
            let freq_hz = app.freq_hz();
            app.hal_mut().set_frequency(freq_hz);
            app.hal_mut().on_pwm_update();
            app.stop();
        }
    }
    loop {
        core::hint::spin_loop();
    }
}
