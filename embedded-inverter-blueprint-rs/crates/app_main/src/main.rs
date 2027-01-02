//! # sim_inv — エントリポイント（DI の組み立てとシミュレーション実行のみ）
//!
//! シナリオ（10 ms 周期 × 2.5 s、C 言語版 `app_main/main.c` と同一）:
//! - t = 0.1 s : 50 Hz 運転指令（50 Hz/s で加速）
//! - t = 1.5 s : 負荷抵抗を 20 Ω → 5 Ω に急減 → 過電流 → `FAULT` ＆ ゲート遮断
//!
//! 出力: `time_s,state,freq_hz,voltage_v,current_a` の CSV（標準出力）
//!
//! `--control vector` では、仮想 PMSM をベクトル制御で動かす（制御は 100 µs ごと、CSV は 10 ms ごと）:
//! - t = 0.1 s : 50 Hz（電気角の周波数）の運転指令（速度の目標を 50 Hz/s で上げる）
//! - t = 1.5 s : 負荷トルクを 1 N·m にする → 速度が一度下がり、速度制御で 50 Hz に戻る
//!
//! このときの CSV は `time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a`
//! （freq_hz は速度の目標、voltage_v と current_a は電圧・電流ベクトルの大きさ）。
//!
//! 起動オプション（[`options`]）:
//! - なし: 一気に計算して出力する（C 言語版と CSV がバイト単位で一致する）
//! - `--realtime [--duration <秒>]`: 制御周期ごとに実時間に合わせて 1 行ずつ出力する
//! - `--commands <ファイル>`: 上のシナリオの代わりに、時刻付きの指令ファイルを使う
//! - `--manual`: 実時間モードでシナリオを使わない
//! - `--control vf|vector`: 制御方式（既定は vf。vf の出力は今までと同じ）
//!
//! 実時間モードでは、標準入力から指令（[`command`]）を受け付け、次の制御周期の始めに反映する。
//! 指令のうち、設定値を見る・変えるもの（[`debug`]）と変数を選ぶもの（[`watch`]）は、返事を標準出力に書く。

mod command;
mod debug;
mod monitor;
mod options;
mod target;
mod watch;

use std::io::{self, BufRead, BufWriter, Write};
use std::process::ExitCode;
use std::sync::mpsc::{self, Receiver};
use std::thread;
use std::time::{Duration, Instant};

use command::{Command, Input, Script};
use options::{Control, Parsed, SimOptions, SIM_DT_S, USAGE};
use target::Target;
use watch::Watch;

/// 標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷抵抗を 5 Ω に急減）
const SCENARIO: [(u64, Input); 2] = [
    (10, Input::Command(Command::Run(50.0))),
    (150, Input::Command(Command::Load(5.0))),
];

/// ベクトル制御の標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷トルクを 1 N·m に）
const VEC_SCENARIO: [(u64, Input); 2] = [
    (10, Input::Command(Command::Run(50.0))),
    (150, Input::Command(Command::Torque(1.0))),
];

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
        return Ok(Script::new(match opt.control {
            Control::Vf => SCENARIO.to_vec(),
            Control::Vector => VEC_SCENARIO.to_vec(),
        }));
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
/// 設定値と変数の指令への返事は `out` に書く。
///
/// Trace: SPEC-SIM-007, SPEC-PARAM-001, SPEC-PARAM-006
fn apply_commands(
    script: &mut Script,
    step: u64,
    input: Option<&Receiver<String>>,
    target: &mut Target,
    watch: &mut Watch,
    out: &mut impl Write,
) -> io::Result<bool> {
    const QUIT: Input = Input::Command(Command::Quit);
    let t = time_s(step);
    while let Some(cmd) = script.next(step) {
        if cmd == QUIT {
            return Ok(false);
        }
        target.apply(&cmd, t, watch, out)?;
    }
    let Some(rx) = input else { return Ok(true) };
    while let Ok(line) = rx.try_recv() {
        match command::parse_line(&line) {
            Ok(Some(QUIT)) => return Ok(false),
            Ok(Some(cmd)) => target.apply(&cmd, t, watch, out)?,
            Ok(None) => {}
            Err(e) => eprintln!("sim_inv: 指令を無視しました（{e}）"),
        }
    }
    Ok(true)
}

/// 制御周期の番号を時刻 \[s\] にする
const fn time_s(step: u64) -> f64 {
    // step は f64 の仮数部（2^53）に収まる範囲でしか使わない
    #[allow(clippy::cast_precision_loss)]
    let k = step as f64;
    k * SIM_DT_S
}

/// シナリオを実行し、CSV を標準出力に出す
///
/// 実時間モードでは、k 番目の周期を開始時刻 + k × 制御周期まで待ってから計算し、行ごとに flush する。
///
/// Trace: SPEC-SIM-002, SPEC-SIM-003, SPEC-SIM-005, SPEC-SIM-006, SPEC-SIM-007, SPEC-VEC-015, SPEC-VEC-017
fn run(opt: &SimOptions, mut script: Script) -> io::Result<()> {
    let last_step = opt.last_step();

    // --- DI: HAL の実装（模擬インバータ）→ Middleware 層の入出力 → App の順につなぐ（ジェネリクスによる静的ディスパッチ）---
    let mut target = Target::new(opt.control);
    let mut watch = Watch::default();

    let input = opt.realtime.then(spawn_stdin_reader);
    let t0 = Instant::now();
    let mut out = BufWriter::new(io::stdout().lock());
    writeln!(out, "{}", target.header())?;
    let mut k: u64 = 0;
    while last_step.is_none_or(|last| k <= last) {
        let t = time_s(k);

        if opt.realtime {
            let deadline = t0 + Duration::from_secs_f64(t);
            if let Some(wait) = deadline.checked_duration_since(Instant::now()) {
                thread::sleep(wait);
            }
        }
        if !apply_commands(
            &mut script,
            k,
            input.as_ref(),
            &mut target,
            &mut watch,
            &mut out,
        )? {
            break; // quit
        }

        target.run_row(t, &watch, &mut out)?;
        if opt.realtime {
            out.flush()?;
        }
        k += 1;
    }
    out.flush()
}
