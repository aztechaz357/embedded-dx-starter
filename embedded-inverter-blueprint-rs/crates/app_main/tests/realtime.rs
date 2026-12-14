//! `sim_inv` の実時間モードのシステムテスト（ST-RT-01〜03、C 言語版 `tests/test_sim_realtime.cpp` と同じケース）
//!
//! ビルドした `sim_inv` を別プロセスとして起動し、標準出力を 1 行ずつ読む（波形表示ツールと同じつなぎ方）。
//! 行が届いた時刻はこのテストのプロセスで測り、遅れの許容は波形表示ツールの表示遅れの上限（0.1 s）に合わせる。

use std::io::{BufRead, BufReader};
use std::process::{Command, Stdio};
use std::time::Instant;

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
