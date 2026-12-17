//! NUCLEO-G474RE で動くファームウェア（DI の組み立てと、UART による操作・記録）
//!
//! PC の `sim_inv` と同じ `inv_app` を、実機ドライバ `inv_driver_stm32` と組み合わせる。端子・UART の形式・
//! 動作は C 言語版のファームウェアと同じなので、仮想評価ボードのテストと波形表示ツールを共用できる。
//!
//! - 出力: 制御周期ごとに CSV を 1 行（`time_s,state,freq_hz,voltage_v,current_a`）。`#` で始まる行は通知
//! - 入力: `run <Hz>` / `stop` / `reset`、`timing`（制御周期のジッタを表示）、`timing reset`（計測をやり直す）
//!
//! 優先度は、PWM の更新割り込み → UART の受信 → 制御周期（SysTick）の順に高い。
#![no_std]
#![no_main]

mod adc;
mod board;
mod tim1;
mod uart;

use core::fmt::Write;
use core::sync::atomic::{AtomicU32, Ordering};

use cortex_m::peripheral::{Peripherals as CorePeripherals, DWT};
use cortex_m_rt::{entry, exception, ExceptionFrame};
use inv_app::control_task::ControlTask;
use inv_app::{ControlConfig, InverterApp, InverterState};
use inv_command::{parse_command, Command, LineBuffer};
use inv_driver_stm32::{Config, Stm32Inverter};
use stm32g4xx_hal::stm32::{interrupt, Peripherals};

use uart::Uart;

/// 制御周期の割り込みの周波数 \[Hz\]（0.01 s）
const CONTROL_HZ: u32 = 100;
/// FAULT のときに LED を反転する間隔 \[制御周期\]
const FAULT_BLINK: u32 = 10;
/// CSV に出す電流の上限 \[A\]（計測できないときの無限大を、表示ツールが読める数にする）
const MAX_SHOWN_A: f64 = 999.999;

/// ドライバの設定
const INVERTER: Config = Config {
    carrier_hz: tim1::CARRIER_HZ,
    vdc_v: 320.0,
    max_duty: 0.95,
    current_a_per_count: 0.02,
    current_offset_count: 2048.0,
};
/// 制御の設定
const CONTROL: ControlConfig = ControlConfig {
    v_per_hz: 4.0,
    max_voltage_v: 200.0,
    accel_rate_hz_s: 50.0,
    oc_threshold_a: 15.0,
};

/// このボードのドライバ
type Inverter = Stm32Inverter<
    tim1::Phase<0>,
    tim1::Phase<1>,
    tim1::Phase<2>,
    tim1::MainOutput,
    adc::InjectedAdc,
    tim1::BreakInput,
>;

/// 制御周期の処理（SysTick 割り込み・PWM の更新割り込み・メイン処理で共有する）
static TASK: ControlTask<Inverter> =
    ControlTask::new(1.0 / CONTROL_HZ as f64, board::CLOCK_HZ / CONTROL_HZ);
/// 制御周期の割り込みの回数
static TICKS: AtomicU32 = AtomicU32::new(0);

/// 制御周期の割り込み
///
/// Trace: SPEC-FW-001
#[exception]
fn SysTick() {
    TASK.on_timer(DWT::cycle_count, |app| {
        let freq_hz = app.freq_hz();
        app.hal_mut().set_frequency(freq_hz);
    });
    TICKS.store(TICKS.load(Ordering::Relaxed) + 1, Ordering::Relaxed);
}

/// PWM の更新割り込み（キャリア 1 周期に 1 回、デューティ比を更新する）
///
/// Trace: SPEC-HW-003
#[interrupt]
fn TIM1_UP_TIM16() {
    tim1::clear_update();
    TASK.with(|app| app.hal_mut().on_pwm_update());
}

/// UART の受信割り込み
#[interrupt]
fn LPUART() {
    uart::on_receive();
}

/// CPU の異常。PWM の出力を止めてから停止する
///
/// Trace: SPEC-FW-004
// SAFETY: cortex-m-rt の決まりで unsafe fn にする。メモリには触れず、レジスタへの書き込みだけを行う
#[allow(unsafe_code)]
#[exception]
unsafe fn HardFault(_: &ExceptionFrame) -> ! {
    halt()
}

/// パニック。PWM の出力を止めてから停止する
///
/// Trace: SPEC-FW-004
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    halt()
}

/// PWM の出力を止め、電源を入れ直すまで停止する
fn halt() -> ! {
    tim1::shutdown();
    cortex_m::interrupt::disable();
    loop {
        cortex_m::asm::nop();
    }
}

/// 制御周期 1 回分の状態
struct Status {
    /// 状態
    state: InverterState,
    /// 出力周波数 \[Hz\]
    freq_hz: f64,
    /// 電圧の指令 \[V\]
    voltage_v: f64,
    /// 計測した電流 \[A\]
    current_a: f64,
}

impl Status {
    /// アプリケーションから読む
    fn of(app: &InverterApp<Inverter>) -> Self {
        Self {
            state: app.state(),
            freq_hz: app.freq_hz(),
            voltage_v: app.voltage_v(),
            current_a: app.current_a(),
        }
    }
}

/// 制御周期 1 回分の CSV を送る（`tick` は 0 から始まる制御周期の番号）
///
/// Trace: SPEC-FW-002
fn send_row(uart: &mut Uart, tick: u32, s: &Status) {
    let (sec, centi) = (tick / CONTROL_HZ, tick % CONTROL_HZ);
    let state = s.state.as_str();
    let (freq_hz, voltage_v) = (s.freq_hz, s.voltage_v);
    let current_a = s.current_a.clamp(-MAX_SHOWN_A, MAX_SHOWN_A);
    // UART への書き込みは失敗しない
    let _ = writeln!(
        uart,
        "{sec}.{centi:02},{state},{freq_hz:.2},{voltage_v:.2},{current_a:.3}"
    );
}

/// 制御周期の計測結果 \[CPU のサイクル\] を送る
///
/// Trace: SPEC-FW-003
fn send_timing(uart: &mut Uart) {
    let _ = match TASK.timing() {
        Some(t) => writeln!(
            uart,
            "# timing: interval_min={} interval_max={} jitter_max={} exec_max={} cycles",
            t.interval_min, t.interval_max, t.deviation_max, t.exec_max
        ),
        None => writeln!(uart, "# timing: not measured"),
    };
}

/// UART で受け取った 1 行を指令として実行する
///
/// Trace: SPEC-FW-002, SPEC-FW-003
fn handle_line(uart: &mut Uart, line: &str) {
    match line {
        "timing" => return send_timing(uart),
        "timing reset" => return TASK.reset_timing(),
        _ => {}
    }
    match parse_command(line) {
        Ok(None) => {}
        Ok(Some(Command::Run(hz))) => {
            TASK.with(|app| app.start(hz));
        }
        Ok(Some(Command::Stop)) => {
            TASK.with(InverterApp::stop);
        }
        Ok(Some(Command::Reset)) => {
            TASK.with(InverterApp::reset_fault);
        }
        Ok(Some(Command::Load(_) | Command::Torque(_) | Command::Quit)) => {
            let _ = writeln!(uart, "# command error: simulator only");
        }
        Err(e) => {
            let _ = writeln!(uart, "# command error: {e}");
        }
    }
}

/// 組み立てて制御周期を始め、以後は記録の送信と指令の受け付けを続ける
///
/// Trace: SPEC-FW-001, SPEC-FW-002, SPEC-FW-004
#[entry]
fn main() -> ! {
    let (Some(dp), Some(mut cp)) = (Peripherals::take(), CorePeripherals::take()) else {
        halt(); // 起動直後の 1 回だけ呼ぶので、ここには来ない
    };
    cp.DCB.enable_trace();
    cp.DWT.enable_cycle_counter();
    let board::Board {
        mut uart,
        mut led,
        pwm,
        adc,
    } = board::init(dp);

    let inverter = adc.and_then(|adc| {
        Stm32Inverter::new(pwm.phases, pwm.output, adc, pwm.break_input, INVERTER).ok()
    });
    let Some(inverter) = inverter else {
        // ゲートは遮断のまま。速い点滅で知らせる
        let _ = writeln!(uart, "# init error: gate is kept off");
        loop {
            led.set_high();
            board::delay_us(100_000);
            led.set_low();
            board::delay_us(100_000);
        }
    };
    TASK.install(InverterApp::new(inverter, CONTROL));
    let _ = writeln!(uart, "time_s,state,freq_hz,voltage_v,current_a");
    board::start_interrupts(&mut cp, CONTROL_HZ);

    let mut line = LineBuffer::new();
    let mut sent = 0;
    loop {
        // 番号と状態を、同じ周期の組で読む
        let (ticks, status) = critical_section::with(|_| {
            (
                TICKS.load(Ordering::Relaxed),
                TASK.with(|app| Status::of(app)),
            )
        });
        if let (true, Some(status)) = (ticks != sent, status) {
            sent = ticks; // 送信が間に合わなかった周期は飛ばす
            send_row(&mut uart, ticks - 1, &status);
            // RUN で点灯、FAULT で点滅、STOP で消灯
            let on = match status.state {
                InverterState::Run => true,
                InverterState::Fault => (ticks / FAULT_BLINK).is_multiple_of(2),
                InverterState::Stop => false,
            };
            led.set_state(on.into());
        }
        while let Some(byte) = uart::received() {
            match line.push(byte) {
                Some(Ok(text)) => handle_line(&mut uart, text),
                Some(Err(e)) => {
                    let _ = writeln!(uart, "# command error: {e}");
                }
                None => {}
            }
        }
        cortex_m::asm::wfi();
    }
}
