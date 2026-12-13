//! # sim_inv — エントリポイント（DI の組み立てとシミュレーション実行のみ）
//!
//! シナリオ（10 ms 周期 × 2.5 s、C 言語版 `app_main/main.c` と同一）:
//! - t = 0.1 s : 50 Hz 運転指令（50 Hz/s で加速）
//! - t = 1.5 s : 負荷抵抗を 20 Ω → 5 Ω に急減 → 過電流 → `FAULT` ＆ ゲート遮断
//!
//! 出力: `time_s,state,freq_hz,voltage_v,current_a` の CSV（標準出力）

use std::io::{self, BufWriter, Write};

use inv_app::{ControlConfig, InverterApp};
use inv_driver_sim::SimMotor;

/// 制御周期 \[s\]
const SIM_DT_S: f64 = 0.01;
/// 2.5 s / 10 ms
const SIM_STEPS: u32 = 250;
/// 0.1 s で運転開始
const SIM_START_STEP: u32 = 10;
/// 1.5 s で負荷急変
const SIM_LOAD_STEP: u32 = 150;

/// Trace: SPEC-SIM-002, SPEC-SIM-003
fn main() -> io::Result<()> {
    let cfg = ControlConfig {
        v_per_hz: 4.0,
        max_voltage_v: 200.0,
        accel_rate_hz_s: 50.0,
        oc_threshold_a: 15.0,
    };

    // --- DI: Driver(sim) を HAL として App へ注入（ジェネリクスによる静的ディスパッチ）---
    let mut app = InverterApp::new(SimMotor::new(20.0, 0.5), cfg);

    let mut out = BufWriter::new(io::stdout().lock());
    writeln!(out, "time_s,state,freq_hz,voltage_v,current_a")?;
    for k in 0..=SIM_STEPS {
        let t = f64::from(k) * SIM_DT_S;

        if k == SIM_START_STEP {
            app.start(50.0);
        }
        if k == SIM_LOAD_STEP {
            app.hal_mut().set_resistance(5.0);
        }

        app.tick(SIM_DT_S);
        writeln!(
            out,
            "{:.2},{},{:.2},{:.2},{:.3}",
            t,
            app.state().as_str(),
            app.freq_hz(),
            app.voltage_v(),
            app.current_a()
        )?;

        app.hal_mut().step(SIM_DT_S);
    }
    out.flush()
}
