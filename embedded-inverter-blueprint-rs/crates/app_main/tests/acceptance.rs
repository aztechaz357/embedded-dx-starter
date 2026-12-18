//! 受け入れテスト（AT-01〜06、C 言語版 `tests/acceptance/test_acceptance.cpp` と同じケース）
//!
//! 装置を使う人の要求（USDM の REQ とその理由）が満たされているかを、ビルドした `sim_inv` の
//! 操作（`spec/acceptance/` の指令ファイル。C 言語版と共通）と、見えるもの（CSV）だけで判定する。
//! 仕様の数値の境界は、コンポーネントテストとシステムテストで確かめる。
//!
//! 利用者による受け入れの前に、自動で繰り返し確かめるためのもので、
//! 利用者の判断と実機での受け入れの代わりにはならない。

use std::process::Command;

/// 操作手順のフォルダ（C 言語版と共通）
const ACCEPTANCE_DIR: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/../../../spec/acceptance/");

/// 運転の記録の 1 行
struct Record {
    /// 時刻 \[s\]
    t: f64,
    /// 状態
    state: String,
    /// 出力周波数（ベクトル制御では速度の目標）\[Hz\]
    freq: f64,
    /// 出力電圧 \[V\]
    volt: f64,
    /// 電流 \[A\]
    cur: f64,
    /// 速度 \[Hz\]（ベクトル制御だけ）
    speed: Option<f64>,
}

/// 運転の記録（行 k は時刻 k × 0.01 s）
struct Operation {
    /// CSV のヘッダ
    header: String,
    /// 各行
    rows: Vec<Record>,
}

impl Operation {
    /// 続けて同じ状態を 1 つにまとめた並び（例: "STOP RUN FAULT"）
    fn states(&self) -> String {
        let mut seq: Vec<&str> = self.rows.iter().map(|r| r.state.as_str()).collect();
        seq.dedup();
        seq.join(" ")
    }
}

/// `sim_inv` を動かして記録を読む
fn operate(args: &[&str]) -> Operation {
    let out = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .args(args)
        .output()
        .expect("cannot start sim_inv");
    assert!(out.status.success());
    let text = String::from_utf8(out.stdout).expect("utf-8");
    let mut lines = text.lines();
    let header = lines.next().expect("header").to_owned();
    let rows = lines
        .map(|line| {
            let c: Vec<&str> = line.split(',').collect();
            let num = |i: usize| c[i].parse::<f64>().expect("number");
            Record {
                t: num(0),
                state: c[1].to_owned(),
                freq: num(2),
                volt: num(3),
                cur: num(4),
                speed: (c.len() > 5).then(|| num(5)),
            }
        })
        .collect();
    Operation { header, rows }
}

/// `spec/acceptance/` の操作手順で `sim_inv` を動かす
fn follow(file: &str, control: &str) -> Operation {
    let path = format!("{ACCEPTANCE_DIR}{file}");
    operate(&[
        "--control",
        control,
        "--commands",
        &path,
        "--duration",
        "10",
    ])
}

/// AT-01 操作者が装置を起動し、速度を変え、止められる
///
/// - **要求**: REQ-CMD-01、REQ-VF-01、REQ-VF-02
/// - **目的**: ポンプやファンの日常の操作が、機械に衝撃を与えずにできることを確認する。
/// - **技法**: ユースケース（at-01-pump-operation.txt）
/// - **前提**: 装置は止まっている
/// - **手順**:
///   1. 30 Hz で運転し、途中で 50 Hz に上げ、最後に停止を指令する
/// - **期待値**:
///   - 状態は STOP → RUN → STOP の順に変わり、0.10 s の指令と同じ周期に運転を始める
///   - 速度を変える前は 30 Hz、停止の前は 50 Hz で運転している
///   - 周波数は 1 行（10 ms）に 0.5 Hz を超えて変わらず、運転中の電圧は周波数の 4 倍
///   - 最後は止まっていて、0 Hz・0 V、電流は 0.1 A 未満
/// - **Verifies**: SPEC-CMD-002, SPEC-CMD-005, SPEC-CMD-006, SPEC-VF-001, SPEC-VF-005, SPEC-VF-006
#[test]
#[allow(clippy::float_cmp)]
fn operator_starts_changes_speed_and_stops() {
    let op = follow("at-01-pump-operation.txt", "vf");
    assert_eq!(op.rows.len(), 500);
    assert_eq!(op.states(), "STOP RUN STOP");
    assert_eq!(op.rows[10].state, "RUN");
    assert_eq!(op.rows[149].freq, 30.0);
    assert_eq!(op.rows[299].freq, 50.0);
    for pair in op.rows.windows(2) {
        let (before, r) = (&pair[0], &pair[1]);
        assert!((r.freq - before.freq).abs() <= 0.5 + 1e-9, "{}", r.t);
        if r.state == "RUN" {
            assert!((r.volt - 4.0 * r.freq).abs() <= 0.05, "{}", r.t);
        }
    }
    let last = &op.rows[499];
    assert_eq!((last.freq, last.volt), (0.0, 0.0));
    assert!(last.cur.abs() < 0.1);
}

/// AT-02 過負荷で自動的に止まり、操作者が解除するまで動き出さない
///
/// - **要求**: REQ-PROT-01、REQ-PROT-02
/// - **目的**: 過電流で装置を壊さないことと、止まった装置が作業者の意図なしに動き出さないことを確認する。
/// - **技法**: ユースケース（at-02-overload.txt）
/// - **前提**: 50 Hz で運転している
/// - **手順**:
///   1. 負荷を重くし、止まった後、解除せずに運転を指令する
///   2. 負荷を戻して異常を解除し、運転を指令する
/// - **期待値**:
///   - 状態は STOP → RUN → FAULT → STOP → RUN の順に変わる
///   - 電流が初めて 15 A を超えた行から 3 行目までに FAULT になる
///   - 解除するまでの行はすべて FAULT・0 V（運転の指令では動き出さない）
///   - 解除だけでは動き出さず、運転を指令してから 30 Hz まで運転できる
/// - **Verifies**: SPEC-PROT-003, SPEC-PROT-005, SPEC-PROT-006, SPEC-PROT-007, SPEC-PROT-008, SPEC-PROT-011
#[test]
#[allow(clippy::float_cmp)]
fn overload_stops_until_the_operator_resets() {
    let op = follow("at-02-overload.txt", "vf");
    assert_eq!(op.rows.len(), 400);
    assert_eq!(op.states(), "STOP RUN FAULT STOP RUN");
    let over = op.rows.iter().position(|r| r.cur.abs() > 15.0);
    let fault = op.rows.iter().position(|r| r.state == "FAULT");
    let (over, fault) = (over.expect("overcurrent"), fault.expect("fault"));
    assert!(fault < 200, "解除前の運転指令（2.00 s）より前に止まること");
    assert!((over..=over + 2).contains(&fault));
    for r in &op.rows[fault..250] {
        assert_eq!((r.state.as_str(), r.volt), ("FAULT", 0.0), "{}", r.t);
    }
    assert!(op.rows[250..260].iter().all(|r| r.state == "STOP"));
    assert_eq!(op.rows[399].freq, 30.0);
}

/// AT-03 一瞬の過電流では止まらず、運転を続ける
///
/// - **要求**: REQ-PROT-03
/// - **目的**: 短い乱れのたびに装置が止まり、操作者が解除に行くことにならないことを確認する。
/// - **技法**: ユースケース（at-03-momentary-overcurrent.txt）
/// - **前提**: 50 Hz で運転している
/// - **手順**:
///   1. 負荷を 2 周期（20 ms）だけ重くして戻す
/// - **期待値**:
///   - 電流は一度 15 A を超えるが、状態は RUN のまま
///   - 最後は元の電流 10 A に戻る（誤差 0.05 A 以内）
/// - **Verifies**: SPEC-PROT-011, SPEC-PROT-012
#[test]
fn momentary_overcurrent_does_not_stop_the_machine() {
    let op = follow("at-03-momentary-overcurrent.txt", "vf");
    assert_eq!(op.rows.len(), 250);
    assert_eq!(op.states(), "STOP RUN");
    assert!(op.rows.iter().any(|r| r.cur > 15.0));
    assert!((op.rows[249].cur - 10.0).abs() <= 0.05);
}

/// AT-04 ベクトル制御では、負荷が増えても速度を保てる
///
/// - **要求**: REQ-VEC-03
/// - **目的**: 搬送機のように負荷が変わる装置でも、決めた速度で動かせることを確認する。
/// - **技法**: ユースケース（at-04-load-change.txt、--control vector）
/// - **前提**: 40 Hz・負荷なしで運転している
/// - **手順**:
///   1. 負荷トルクを 2 N·m にする
/// - **期待値**:
///   - 止まらずに運転を続ける
///   - 負荷が増えた直後は速度が 1 % を超えて下がるが、0.8 s 後からは 40 Hz の 1 % 以内に戻る
/// - **Verifies**: SPEC-VEC-013, SPEC-VEC-023
#[test]
fn vector_control_holds_speed_under_load() {
    let op = follow("at-04-load-change.txt", "vector");
    assert_eq!(op.rows.len(), 250);
    assert_eq!(op.states(), "STOP RUN");
    let error = |r: &Record| (r.speed.expect("speed") - 40.0).abs();
    assert!(error(&op.rows[149]) <= 0.4);
    assert!(op.rows[150..].iter().any(|r| error(r) > 0.4));
    for r in &op.rows[230..] {
        assert!(error(r) <= 0.4, "{}", r.t);
    }
}

/// AT-05 どちらの制御方式を選んでも、同じ操作で運転・停止できる
///
/// - **要求**: REQ-VEC-04、REQ-CMD-01
/// - **目的**: 制御方式を変えても、操作を覚え直さなくてよいことを確認する。
/// - **技法**: ユースケース（at-05-start-stop.txt）を、2 つの制御方式で比べる
/// - **手順**:
///   1. 同じ操作手順を --control vf と --control vector で動かす
/// - **期待値**:
///   - どちらも STOP → RUN → STOP の順に変わり、状態が変わる時刻の差は 1 行（10 ms）以内
/// - **Verifies**: SPEC-VEC-012, SPEC-VEC-014, SPEC-VEC-015
#[test]
fn same_operation_works_for_both_control_modes() {
    let run_rows = ["vf", "vector"].map(|control| {
        let op = follow("at-05-start-stop.txt", control);
        assert_eq!(op.rows.len(), 250, "{control}");
        assert_eq!(op.states(), "STOP RUN STOP", "{control}");
        assert_eq!(op.rows[10].state, "RUN", "{control}");
        op.rows.iter().filter(|r| r.state == "RUN").count()
    });
    assert!(run_rows[0].abs_diff(run_rows[1]) <= 1, "{run_rows:?}");
}

/// AT-06 運転の記録から、いつ何が起きたかが分かる
///
/// - **要求**: REQ-CMD-02
/// - **目的**: 異常停止の後に、操作者や保守の担当者が原因を調べられることを確認する。
/// - **技法**: ユースケース（標準シナリオ）
/// - **手順**:
///   1. 標準シナリオ（運転 → 負荷の急変 → 異常停止）を動かし、記録を読む
/// - **期待値**:
///   - 見出しに、時刻・状態・周波数・電圧・電流の名前と単位がある
///   - 10 ms ごとの記録が欠けずに並び、状態は STOP・RUN・FAULT の文字で読める
///   - 異常停止の前の行に、しきい値 15 A を超えた電流が残っている
/// - **Verifies**: SPEC-CMD-007, SPEC-CMD-008, SPEC-SIM-003
#[test]
fn record_tells_what_happened_and_when() {
    let op = operate(&[]);
    assert_eq!(op.header, "time_s,state,freq_hz,voltage_v,current_a");
    assert_eq!(op.rows.len(), 251);
    let mut expected_t = 0.0;
    for r in &op.rows {
        assert!((r.t - expected_t).abs() < 1e-6, "{}", r.t);
        assert!(["STOP", "RUN", "FAULT"].contains(&r.state.as_str()));
        expected_t += 0.01;
    }
    let fault = op.rows.iter().position(|r| r.state == "FAULT");
    assert!(op.rows[fault.expect("fault") - 1].cur > 15.0);
}
