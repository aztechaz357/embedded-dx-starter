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
//! - `--commands <ファイル>`: 上のシナリオの代わりに、時刻付きの指令ファイルを使う
//! - `--manual`: 実時間モードでシナリオを使わない
//!
//! 実時間モードでは、標準入力から指令（[`command`]）を受け付け、次の制御周期の始めに反映する。

mod command;
mod options;

use std::io::{self, BufRead, BufWriter, Write};
use std::process::ExitCode;
use std::sync::mpsc::{self, Receiver};
use std::thread;
use std::time::{Duration, Instant};

use command::{Command, Script};
use inv_app::{ControlConfig, InverterApp};
use inv_driver_sim::SimMotor;
use options::{Parsed, SimOptions, SIM_DT_S, USAGE};

/// 標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷抵抗を 5 Ω に急減）
const SCENARIO: [(u64, Command); 2] = [(10, Command::Run(50.0)), (150, Command::Load(5.0))];

/// 起動オプションを解析してシナリオを実行する（0: 正常終了 / 2: 不正なオプション・読めない指令ファイル）
fn main() -> ExitCode {
    match options::parse(std::env::args().skip(1)) {
        Ok(Parsed::Help) => {
            print!("{USAGE}");
            ExitCode::SUCCESS
        }
        Ok(Parsed::Run(opt)) => {
            let script = match load_scenario(&opt) {
                Ok(s) => s,
                Err(e) => {
                    eprintln!("sim_inv: {e}");
                    return ExitCode::from(2);
                }
            };
            finish(run(&opt, script))
        }
        Err(e) => {
            eprint!("sim_inv: {e}\n{USAGE}");
            ExitCode::from(2)
        }
    }
}

/// 実行の結果を終了コードにする
fn finish(result: io::Result<()>) -> ExitCode {
    match result {
        Ok(()) => ExitCode::SUCCESS,
        // 出力先が閉じられた（表示ツールの終了など）ときは、そこで止める
        Err(e) if e.kind() == io::ErrorKind::BrokenPipe => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("sim_inv: {e}");
            ExitCode::FAILURE
        }
    }
}

/// 使うシナリオを決める（標準シナリオ・指令ファイル・なし）
///
/// # Errors
/// 指令ファイルを読めないとき、理由を返す。
///
/// Trace: SPEC-SIM-002, SPEC-SIM-008
fn load_scenario(opt: &SimOptions) -> Result<Script, String> {
    if opt.manual {
        return Ok(Script::default());
    }
    let Some(path) = &opt.commands_path else {
        return Ok(Script::new(SCENARIO.to_vec()));
    };
    let text = std::fs::read_to_string(path)
        .map_err(|e| format!("指令ファイルを開けません: {path}: {e}"))?;
    command::load_script(&text, SIM_DT_S).map_err(|e| format!("{path}: {e}"))
}

/// 標準入力を 1 行ずつ読むスレッドを始め、届いた行を受け取る口を返す
///
/// 標準入力が閉じられたら（EOF）、スレッドは終わる。シミュレーションは続ける。
///
/// Trace: SPEC-SIM-007
fn spawn_stdin_reader() -> Receiver<String> {
    let (tx, rx) = mpsc::channel();
    thread::spawn(move || {
        for line in io::stdin().lock().lines() {
            let Ok(line) = line else { break };
            if tx.send(line).is_err() {
                break;
            }
        }
    });
    rx
}

/// この周期に反映する指令（シナリオ、続けて標準入力）をすべて反映する。`false` は quit を受け取った
///
/// Trace: SPEC-SIM-007
fn apply_commands(
    script: &mut Script,
    step: u64,
    input: Option<&Receiver<String>>,
    app: &mut InverterApp<SimMotor>,
) -> bool {
    while let Some(cmd) = script.next(step) {
        if cmd == Command::Quit {
            return false;
        }
        command::apply(cmd, app);
    }
    let Some(rx) = input else { return true };
    while let Ok(line) = rx.try_recv() {
        match command::parse_command(&line) {
            Ok(Some(Command::Quit)) => return false,
            Ok(Some(cmd)) => command::apply(cmd, app),
            Ok(None) => {}
            Err(e) => eprintln!("sim_inv: 指令を無視しました（{e}）"),
        }
    }
    true
}

/// シナリオを実行し、CSV を標準出力に出す
///
/// 実時間モードでは、k 番目の周期を開始時刻 + k × 制御周期まで待ってから計算し、行ごとに flush する。
///
/// Trace: SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007
fn run(opt: &SimOptions, mut script: Script) -> io::Result<()> {
    let cfg = ControlConfig {
        v_per_hz: 4.0,
        max_voltage_v: 200.0,
        accel_rate_hz_s: 50.0,
        oc_threshold_a: 15.0,
    };
    let last_step = opt.last_step();

    // --- DI: Driver(sim) を HAL として App へ注入（ジェネリクスによる静的ディスパッチ）---
    let mut app = InverterApp::new(SimMotor::new(20.0, 0.5), cfg);

    let input = opt.realtime.then(spawn_stdin_reader);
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
        if !apply_commands(&mut script, k, input.as_ref(), &mut app) {
            break; // quit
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
