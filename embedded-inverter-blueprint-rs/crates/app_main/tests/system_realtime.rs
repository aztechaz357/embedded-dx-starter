//! `sim_inv` の実時間モードと指令のシステムテスト（ST-RT-01〜06、C 言語版 `tests/system/test_sim_realtime.cpp` と同じケース）
//!
//! ビルドした `sim_inv` を別プロセスとして起動し、標準出力を 1 行ずつ読む（波形表示ツールと同じつなぎ方）。
//! 行が届いた時刻はこのテストのプロセスで測り、遅れの許容は波形表示ツールの表示遅れの上限（0.1 s）に合わせる。

use std::io::{BufRead, BufReader, Write};
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::thread;
use std::time::{Duration, Instant};

/// 標準シナリオと同じ指令ファイル（C 言語版 `scenarios/standard.txt` と同じ中身）
const STANDARD: &str = "# 標準シナリオ\n0.10 run 50\n1.50 load 5\n";
/// 過電流から復帰する指令ファイル（C 言語版 `scenarios/overload-recovery.txt` と同じ中身）
const OVERLOAD_RECOVERY: &str =
    "0.10 run 50\n1.50 load 5\n2.00 reset\n2.00 load 20\n2.10 run 30\n3.00 stop\n4.00 quit\n";

/// 指令ファイルを一時フォルダに書き、そのパスを返す
fn write_commands(name: &str, text: &str) -> PathBuf {
    let path = std::env::temp_dir().join(format!("sim_inv_{}_{name}", std::process::id()));
    std::fs::write(&path, text).expect("write commands");
    path
}

/// 状態の列から、続けて同じ状態を 1 つにまとめた並びを返す（例: "STOP RUN FAULT"）
fn state_sequence(lines: &[String]) -> String {
    let mut seq: Vec<&str> = Vec::new();
    for line in lines.iter().skip(1) {
        let st = line.split(',').nth(1).unwrap_or("");
        if seq.last() != Some(&st) {
            seq.push(st);
        }
    }
    seq.join(" ")
}

/// `sim_inv` を起動し、標準出力の全行と届いた時刻 \[s\] を返す
fn run_sim(args: &[&str]) -> Vec<(String, f64)> {
    let start = Instant::now();
    let mut child = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .args(args)
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .expect("cannot start sim_inv");
    let reader = BufReader::new(child.stdout.take().expect("stdout"));
    let lines = reader
        .lines()
        .map(|l| (l.expect("utf-8 line"), start.elapsed().as_secs_f64()))
        .collect();
    child.wait().expect("wait");
    lines
}

/// ST-RT-01 実時間モードは 10 ms ごとに 1 行ずつ遅れなく届く
///
/// - **目的**: 表示ツールが運転中の挙動をその場で表示できるよう、行が実時間に合わせて 1 行ずつ届くことを確認する。
/// - **技法**: システムテスト（別プロセスとして起動し、行の到着時刻を測る）
/// - **手順**:
///   1. `sim_inv --realtime --duration 0.5` を起動し、全行と到着時刻を記録する
/// - **期待値**:
///   - ヘッダ 1 行 ＋ データ 51 行（0.00〜0.50 s）
///   - k 番目のデータ行は、最初のデータ行から k × 10 ms の 0.01 s 前〜0.1 s 後に届く
///   - 最後の行は最初の行から 0.45 s 以上後に届く（一気に出していない）
/// - **Verifies**: SPEC-SIM-005, SPEC-SIM-006
#[test]
fn lines_arrive_every_control_period() {
    let lines = run_sim(&["--realtime", "--duration", "0.5"]);
    assert_eq!(lines.len(), 52);
    assert_eq!(lines[0].0, "time_s,state,freq_hz,voltage_v,current_a");
    assert!(lines[51].0.starts_with("0.50,"));

    let first = lines[1].1;
    for (k, (_, at)) in lines.iter().enumerate().skip(1) {
        #[allow(clippy::cast_precision_loss)]
        let expected = (k - 1) as f64 * 0.01;
        let actual = at - first;
        assert!(actual >= expected - 0.01, "line {k}: {actual} < {expected}");
        assert!(actual <= expected + 0.1, "line {k}: {actual} > {expected}");
    }
    assert!(lines[51].1 - first >= 0.45);
}

/// ST-RT-02 実時間モードでも値はオプションなしの出力と同じ
///
/// - **目的**: 実時間モードは出力の時刻を合わせるだけで、計算結果を変えないことを確認する。
/// - **技法**: システムテスト（2 つのモードの出力の比較）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を起動して全行を記録する
///   2. `sim_inv --realtime --duration 0.3` を起動して全行を記録する
/// - **期待値**:
///   - 手順 1 はヘッダ ＋ 251 行
///   - 手順 2 の 32 行（ヘッダ ＋ 0.00〜0.30 s）が、手順 1 の先頭 32 行と一致する
/// - **Verifies**: SPEC-SIM-005
#[test]
fn realtime_values_match_batch_output() {
    let batch = run_sim(&[]);
    let rt = run_sim(&["--realtime", "--duration", "0.3"]);
    assert_eq!(batch.len(), 252);
    assert_eq!(rt.len(), 32);
    for (i, (r, b)) in rt.iter().zip(&batch).enumerate() {
        assert_eq!(r.0, b.0, "line {i}");
    }
}

/// ST-RT-03 不正なオプションでは何も出力せずに終了する
///
/// - **目的**: 表示ツールが誤ったオプションで起動したとき、壊れた CSV を受け取らないことを確認する。
/// - **技法**: システムテスト（異常系）
/// - **手順**:
///   1. `sim_inv --duration 1`（`--realtime` なし）を起動する
/// - **期待値**:
///   - 標準出力に 1 行も出ない（理由と使い方は標準エラーに出る）
/// - **Verifies**: SPEC-SIM-006
#[test]
fn invalid_option_prints_nothing_to_stdout() {
    assert!(run_sim(&["--duration", "1"]).is_empty());
}

/// ST-RT-04 実時間モードで標準入力の指令を反映し、形式の違う指令は理由を出して無視する
///
/// - **目的**: 表示ツールの操作パネルから送った運転・終了の指令が、動いているシミュレーションに届くことを確認する。
/// - **技法**: システムテスト（別プロセスの標準入力に書き込む）
/// - **手順**:
///   1. `sim_inv --realtime --manual --duration 3` を起動する
///   2. 標準入力に "run 30" と "bogus 1" を書く
///   3. 0.5 s 待って "quit" を書き、終了を待つ
/// - **期待値**:
///   - 最初の RUN の行は 0.2 s 以内（指令は次の制御周期で反映する）
///   - RUN の間、周波数は増え続ける
///   - quit で 3 s より前に終わる（最後の行は 2 s より前）
///   - 標準エラーに "bogus" を含む理由が出る
/// - **Verifies**: SPEC-SIM-007
#[test]
fn stdin_commands_are_applied_next_period() {
    let mut child = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .args(["--realtime", "--manual", "--duration", "3"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .expect("cannot start sim_inv");
    let mut stdin = child.stdin.take().expect("stdin");
    stdin.write_all(b"run 30\nbogus 1\n").expect("write");
    stdin.flush().expect("flush");
    thread::sleep(Duration::from_millis(500));
    stdin.write_all(b"quit\n").expect("write");
    drop(stdin);
    let out = child.wait_with_output().expect("wait");
    let text = String::from_utf8(out.stdout).expect("utf-8");
    let lines: Vec<&str> = text.lines().collect();
    assert!(lines.len() > 2);

    let mut first_run = None;
    let mut prev_freq = -1.0;
    for line in lines.iter().skip(1) {
        let f: Vec<&str> = line.split(',').collect();
        if f[1] != "RUN" {
            continue;
        }
        let t: f64 = f[0].parse().expect("time");
        let freq: f64 = f[2].parse().expect("freq");
        if first_run.is_none() {
            first_run = Some(t);
        } else {
            assert!(freq > prev_freq, "{line}");
        }
        prev_freq = freq;
    }
    assert!(first_run.expect("RUN の行がない") <= 0.2);
    let last: f64 = lines
        .last()
        .unwrap()
        .split(',')
        .next()
        .unwrap()
        .parse()
        .unwrap();
    assert!(last < 2.0);
    let err = String::from_utf8_lossy(&out.stderr);
    assert!(err.contains("bogus"), "{err}");
}

/// ST-RT-05 標準シナリオの指令ファイルで、オプションなしと同じ CSV を出す
///
/// - **目的**: 指令ファイルの反映のタイミングが標準シナリオと同じ（周期の始め）であることを確認する。
///   C 言語版でも同じファイルで同じ CSV を出すことは `just parity` で確かめる。
/// - **技法**: システムテスト（2 つの起動方法の出力の比較）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を起動する
///   2. 標準シナリオの指令ファイルを書き、`sim_inv --commands <ファイル>` を起動する
/// - **期待値**:
///   - 2 つの出力が全行一致する（ヘッダ ＋ 251 行）
/// - **Verifies**: SPEC-SIM-008
#[test]
fn standard_commands_file_matches_built_in_scenario() {
    let path = write_commands("standard.txt", STANDARD);
    let batch = run_sim(&[]);
    let file = run_sim(&["--commands", path.to_str().unwrap()]);
    let _ = std::fs::remove_file(&path);
    assert_eq!(batch.len(), 252);
    let a: Vec<&str> = batch.iter().map(|(l, _)| l.as_str()).collect();
    let b: Vec<&str> = file.iter().map(|(l, _)| l.as_str()).collect();
    assert_eq!(a, b);
}

/// ST-RT-06 指令ファイルで過電流から復帰して再運転できる
///
/// - **目的**: 異常リセット・負荷抵抗の変更・停止・終了の指令が、決まった周期に反映されることを確認する。
/// - **技法**: システムテスト（状態遷移）
/// - **手順**:
///   1. 過電流から復帰する指令ファイルを書き、`sim_inv --commands <ファイル> --duration 5` を起動する
/// - **期待値**:
///   - 状態は STOP → RUN → FAULT → STOP → RUN → STOP の順に変わる
///   - 2.00 s の行は STOP（reset を周期の始めに反映）、2.10 s の行は RUN
///   - 4.00 s の quit で終わる（最後の行は 3.99 s、ヘッダ ＋ 400 行）
/// - **Verifies**: SPEC-SIM-007, SPEC-SIM-008
#[test]
fn overload_recovery_commands_file() {
    let path = write_commands("overload.txt", OVERLOAD_RECOVERY);
    let rows = run_sim(&["--commands", path.to_str().unwrap(), "--duration", "5"]);
    let _ = std::fs::remove_file(&path);
    let lines: Vec<String> = rows.into_iter().map(|(l, _)| l).collect();
    assert_eq!(lines.len(), 401);
    assert_eq!(state_sequence(&lines), "STOP RUN FAULT STOP RUN STOP");
    assert!(lines[201].starts_with("2.00,STOP,"), "{}", lines[201]);
    assert!(lines[211].starts_with("2.10,RUN,"), "{}", lines[211]);
    assert!(lines.last().unwrap().starts_with("3.99,"));
}
