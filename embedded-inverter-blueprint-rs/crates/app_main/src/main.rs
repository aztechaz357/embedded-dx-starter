//! # sim_inv — エントリポイント（DI の組み立てとシミュレーション実行のみ）
//!
//! シナリオ（10 ms 周期 × 2.5 s、C 言語版 `app_main/main.c` と同一）:
//! - t = 0.1 s : 50 Hz 運転指令（50 Hz/s で加速）
//! - t = 1.5 s : 負荷抵抗を 20 Ω → 5 Ω に急減 → 過電流 → `FAULT` ＆ ゲート遮断
//!
//! 出力: `time_s,state,freq_hz,voltage_v,current_a` の CSV（標準出力）
//!
//! 起動オプション（[`options`]）:
//! - なし: 一気に計算して出力する（C 言語版と CSV がバイト単位で一致する）
//! - `--realtime [--duration <秒>]`: 制御周期ごとに実時間に合わせて 1 行ずつ出力する

mod options;

use std::io::{self, BufWriter, Write};
use std::process::ExitCode;
use std::thread;
use std::time::{Duration, Instant};

use inv_app::{ControlConfig, InverterApp};
use inv_driver_sim::SimMotor;
use options::{Parsed, SimOptions, SIM_DT_S, USAGE};

/// 0.1 s で運転開始
const SIM_START_STEP: u64 = 10;
/// 1.5 s で負荷急変
const SIM_LOAD_STEP: u64 = 150;

/// 起動オプションを解析してシナリオを実行する（0: 正常終了 / 2: 不正なオプション）
fn main() -> ExitCode {
    match options::parse(std::env::args().skip(1)) {
        Ok(Parsed::Help) => {
            print!("{USAGE}");
            ExitCode::SUCCESS
        }
        Ok(Parsed::Run(opt)) => match run(opt) {
            Ok(()) => ExitCode::SUCCESS,
            // 出力先が閉じられた（表示ツールの終了など）ときは、そこで止める
            Err(e) if e.kind() == io::ErrorKind::BrokenPipe => ExitCode::SUCCESS,
            Err(e) => {
                eprintln!("sim_inv: {e}");
                ExitCode::FAILURE
            }
        },
        Err(e) => {
            eprint!("sim_inv: {e}\n{USAGE}");
            ExitCode::from(2)
        }
    }
}

/// シナリオを実行し、CSV を標準出力に出す
///
/// 実時間モードでは、k 番目の周期を開始時刻 + k × 制御周期まで待ってから計算し、行ごとに flush する。
///
/// Trace: SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-005, SPEC-SIM-006
fn run(opt: SimOptions) -> io::Result<()> {
    let cfg = ControlConfig {
        v_per_hz: 4.0,
        max_voltage_v: 200.0,
        accel_rate_hz_s: 50.0,
        oc_threshold_a: 15.0,
    };
    let last_step = opt.last_step();

    // --- DI: Driver(sim) を HAL として App へ注入（ジェネリクスによる静的ディスパッチ）---
    let mut app = InverterApp::new(SimMotor::new(20.0, 0.5), cfg);

    let t0 = Instant::now();
    let mut out = BufWriter::new(io::stdout().lock());
    writeln!(out, "time_s,state,freq_hz,voltage_v,current_a")?;
    let mut k: u64 = 0;
    while last_step.is_none_or(|last| k <= last) {
        // k は f64 の仮数部（2^53）に収まる範囲でしか使わない
        #[allow(clippy::cast_precision_loss)]
        let t = k as f64 * SIM_DT_S;

        if opt.realtime {
            let deadline = t0 + Duration::from_secs_f64(t);
            if let Some(wait) = deadline.checked_duration_since(Instant::now()) {
                thread::sleep(wait);
            }
        }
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
        if opt.realtime {
            out.flush()?;
        }

        app.hal_mut().step(SIM_DT_S);
        k += 1;
    }
    out.flush()
}
