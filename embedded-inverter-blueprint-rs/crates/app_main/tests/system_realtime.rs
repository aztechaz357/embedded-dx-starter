//! `sim_inv` の実時間モードと指令のシステムテスト（ST-RT-01〜09、C 言語版 `tests/system/test_sim_realtime.cpp` と同じケース）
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

/// C 言語版の指令ファイルの例のパスを返す
fn scenario(name: &str) -> String {
    format!(
        "{}/../../../embedded-inverter-blueprint-c/scenarios/{name}",
        env!("CARGO_MANIFEST_DIR")
    )
}

/// CSV の `n` 番目（0 から）の値を返す
fn field(line: &str, n: usize) -> &str {
    line.split(',').nth(n).unwrap_or("")
}

/// 文字列を数にする
fn number(text: &str) -> f64 {
    text.parse().unwrap_or(f64::NAN)
}

/// ST-RT-07 運転中に加減速レートを変えると、加速の傾きが変わる
///
/// - **目的**: 設定値の変更が、止めずに次の制御周期から効くことと、返事が CSV の行の間に出ることを確認する。
/// - **技法**: システムテスト（変更の前後の傾きの比較）
/// - **手順**:
///   1. `sim_inv --commands scenarios/tune-accel.txt --duration 0.5` を起動する
///      （0.10 s に run 50、0.20 s にしきい値 10 A、0.30 s に加減速 100 Hz/s）
/// - **期待値**:
///   - 0.29 s の周波数は 10 Hz（50 Hz/s × 0.2 s）、0.39 s は 20 Hz（さらに 100 Hz/s × 0.1 s）
///   - 0.20 s の行の前に `# error set oc_threshold_a`、0.30 s の行の前に `# ok set accel_rate_hz_s 100 0.30`
/// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-003
#[test]
fn accel_rate_changes_while_running() {
    let rows = run_sim(&[
        "--commands",
        &scenario("tune-accel.txt"),
        "--duration",
        "0.5",
    ]);
    let at = |time: &str| {
        let i = rows.iter().position(|(l, _)| field(l, 0) == time);
        i.expect("行がない")
    };
    assert_eq!(field(&rows[at("0.29")].0, 2), "10.00");
    assert_eq!(field(&rows[at("0.39")].0, 2), "20.00");
    let refused = &rows[at("0.20") - 1].0;
    assert!(
        refused.starts_with("# error set oc_threshold_a "),
        "{refused}"
    );
    assert_eq!(rows[at("0.30") - 1].0, "# ok set accel_rate_hz_s 100 0.30");
}

/// ST-RT-08 選んだ変数を、CSV の行の次に出す
///
/// - **目的**: 変数の行が CSV の行と同じ時刻・同じ値になることと、止めれば出なくなることを確認する。
/// - **技法**: システムテスト（CSV の値との比較）
/// - **手順**:
///   1. `sim_inv --commands scenarios/watch-vars.txt --duration 0.5` を起動する
///      （0.05 s に watch `freq_hz,target_hz,run_cmd`、0.10 s に run 50、0.40 s に watch off）
/// - **期待値**:
///   - "@" の行は 0.05〜0.39 s の 35 行だけで、どれも同じ時刻の CSV の行の次にある
///   - 出力周波数は CSV と同じ（小数点以下 2 桁まで）。目標周波数と運転指令は 0.10 s から 50 と 1
/// - **Verifies**: SPEC-PARAM-007
#[test]
fn watched_variables_follow_csv_rows() {
    let rows = run_sim(&[
        "--commands",
        &scenario("watch-vars.txt"),
        "--duration",
        "0.5",
    ]);
    let mut count = 0;
    for pair in rows.windows(2) {
        let (prev, line) = (&pair[0].0, &pair[1].0);
        let Some(values) = line.strip_prefix('@') else {
            continue;
        };
        count += 1;
        assert_eq!(field(values, 0), field(prev, 0));
        assert!((number(field(values, 1)) - number(field(prev, 2))).abs() < 0.0051);
        let running = number(field(values, 0)) > 0.095;
        let expected = if running {
            ("50.0000", "1.0000")
        } else {
            ("0.0000", "0.0000")
        };
        assert_eq!((field(values, 2), field(values, 3)), expected, "{line}");
    }
    assert_eq!(count, 35);
}

/// ST-RT-09 ベクトル制御で、変数を 1 ms ごとに出す
///
/// - **目的**: 1 ms の計測で行が抜けたり重なったりせず、負荷をかけた直後の動きが波形に出ることを確認する。
/// - **技法**: システムテスト（CSV の値との比較、行の間隔）
/// - **手順**:
///   1. `sim_inv --control vector --commands scenarios/watch-vector.txt --duration 0.5` を起動する
///      （0.05 s に period 1 と watch `iq_a,speed_hz,load_nm`、0.10 s に run 30、0.30 s に set `load_nm` 2、0.40 s に period 10）
/// - **期待値**:
///   - "@" の行は、0.050〜0.399 s は 1 ms ごとに 350 行、0.40〜0.50 s は 10 ms ごとに 11 行
///   - CSV の行の次の "@" の行は、同じ時刻の q 軸電流・回転速度と一致する
///   - 負荷トルクは 0.300 s から 2 N·m
/// - **Verifies**: SPEC-PARAM-009, SPEC-PARAM-011
#[test]
fn vector_variables_every_millisecond() {
    let path = scenario("watch-vector.txt");
    let rows = run_sim(&[
        "--control",
        "vector",
        "--commands",
        &path,
        "--duration",
        "0.5",
    ]);
    let mut times = Vec::new();
    for pair in rows.windows(2) {
        let (prev, line) = (&pair[0].0, &pair[1].0);
        let Some(values) = line.strip_prefix('@') else {
            continue;
        };
        let time = number(field(values, 0));
        times.push(time);
        let load = if time > 0.2995 { "2.0000" } else { "0.0000" };
        assert_eq!(field(values, 3), load, "{line}");
        if !prev.starts_with(['@', '#']) {
            assert!((time - number(field(prev, 0))).abs() < 1e-6);
            assert!((number(field(values, 1)) - number(field(prev, 7))).abs() < 0.00056);
            assert!((number(field(values, 2)) - number(field(prev, 5))).abs() < 0.0051);
        }
    }
    let expected: Vec<f64> = (50..400)
        .chain((400..=500).step_by(10))
        .map(|ms| f64::from(ms) / 1000.0)
        .collect();
    assert_eq!(times.len(), expected.len());
    for (a, b) in times.iter().zip(&expected) {
        assert!((a - b).abs() < 1e-6, "{a} {b}");
    }
}
