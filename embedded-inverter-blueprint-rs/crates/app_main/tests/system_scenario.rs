//! 標準シナリオのシステムテスト（ST-01〜06、C 言語版 `tests/system/test_sim_scenario.cpp` と同じケース）
//!
//! `sim_inv` をオプションなしで起動し、標準出力の CSV を期待値 `spec/expected/standard-scenario.csv` と比べる。
//! 期待値は C 言語版と共通で、USDM の仕様の式から `sim_inv` とは別に計算した値である。
//! ST-01〜06 で全 251 行を文字列として比べる（書式の違いも失敗にする）。
//! 区間の代表の行は、期待値ファイルの書き換えにも気づけるようにテストにも値を書いている。

use std::ops::RangeInclusive;
use std::process::Command;

/// 期待値の CSV（C 言語版と共通）
const EXPECTED_CSV: &str = concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../../../spec/expected/standard-scenario.csv"
);
/// CSV の行数（ヘッダ ＋ 0.00〜2.50 s の 251 行）
const LINE_COUNT: usize = 252;

/// `sim_inv` を実行し、制御周期 `steps`（時刻 = 番号 × 0.01 s）の行とヘッダが期待値と一致することを確かめて、全行を返す
fn check_rows(steps: RangeInclusive<usize>) -> Vec<String> {
    let text = std::fs::read_to_string(EXPECTED_CSV).expect("read expected CSV");
    let expected: Vec<&str> = text.lines().collect();
    let out = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .output()
        .expect("cannot start sim_inv");
    assert!(out.status.success());
    let stdout = String::from_utf8(out.stdout).expect("utf-8");
    let actual: Vec<String> = stdout.lines().map(str::to_owned).collect();

    assert_eq!(expected.len(), LINE_COUNT);
    assert_eq!(actual.len(), LINE_COUNT);
    assert_eq!(actual[0], expected[0]);
    for k in steps {
        assert_eq!(actual[k + 1], expected[k + 1], "step {k}");
    }
    actual
}

/// ST-01 起動から運転指令の前までは STOP で出力しない
///
/// - **目的**: 運転指令の前に出力しないことと、CSV のヘッダ・書式を確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・同値分割（運転指令の前）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - ヘッダは time_s,state,freq_hz,voltage_v,current_a
///   - 0.00〜0.09 s の 10 行が期待値と一致する（0.00 s は STOP,0.00,0.00,0.000）
/// - **Verifies**: SPEC-CMD-001, SPEC-SIM-002, SPEC-SIM-003
#[test]
fn stops_before_run_command() {
    let rows = check_rows(0..=9);
    assert_eq!(rows[0], "time_s,state,freq_hz,voltage_v,current_a");
    assert_eq!(rows[1], "0.00,STOP,0.00,0.00,0.000");
}

/// ST-02 0.10 s の運転指令で RUN になり V/f で加速する
///
/// - **目的**: 指令を受けた周期のうちに RUN になり、周波数と電圧が比例して増えることを確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・状態遷移テスト（STOP → RUN）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - 0.10〜1.08 s の 99 行が期待値と一致する（0.10 s は RUN,0.50,2.00,0.000）
/// - **Verifies**: SPEC-CMD-002, SPEC-CMD-003, SPEC-VF-001, SPEC-VF-005, SPEC-SIM-001, SPEC-SIM-002
#[test]
fn accelerates_after_run_command() {
    let rows = check_rows(10..=108);
    assert_eq!(rows[11], "0.10,RUN,0.50,2.00,0.000");
}

/// ST-03 50 Hz・200 V に到達し、電流が 10 A に収束する
///
/// - **目的**: 目標周波数を保ち、電流が V / R = 200 V / 20 Ω = 10 A に落ち着くことを確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・同値分割（定常運転）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - 1.09〜1.50 s の 42 行が期待値と一致する（1.09 s で RUN,50.00,200.00、1.50 s の電流は 10.000 A）
/// - **Verifies**: SPEC-VF-002, SPEC-VF-007, SPEC-SIM-001
#[test]
fn holds_target_and_settles() {
    let rows = check_rows(109..=150);
    assert_eq!(rows[110], "1.09,RUN,50.00,200.00,9.750");
    assert_eq!(rows[151], "1.50,RUN,50.00,200.00,10.000");
}

/// ST-04 負荷急変の後、15 A を超えても 2 周期までは RUN のまま
///
/// - **目的**: 負荷抵抗の変更が電流に反映されること、15 A 以下ではトリップしないこと、15 A を超えても連続 N − 1 = 2 周期まではトリップしない（ノイズで誤トリップしない）ことを確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・同値分割（しきい値以下）・境界値分析（連続 N − 1 回）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - 1.51〜1.53 s の 3 行が期待値と一致する（1.51 s は RUN,50.00,200.00,13.000、1.53 s は RUN,50.00,200.00,18.130）
/// - **Verifies**: SPEC-PROT-002, SPEC-PROT-011, SPEC-SIM-001, SPEC-SIM-002
#[test]
fn keeps_running_until_overcurrent_persists() {
    let rows = check_rows(151..=153);
    assert_eq!(rows[152], "1.51,RUN,50.00,200.00,13.000");
    assert_eq!(rows[153], "1.52,RUN,50.00,200.00,15.700");
    assert_eq!(rows[154], "1.53,RUN,50.00,200.00,18.130");
}

/// ST-05 15 A を超えた状態が 3 周期続いた周期のうちに FAULT になり出力を止める
///
/// - **目的**: 過電流が連続 N = 3 周期になった周期に FAULT へ遷移し、周波数と電圧が 0 になることを確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・状態遷移テスト（RUN → FAULT）・境界値分析（連続 N 回）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - 1.54 s の行が期待値と一致する（FAULT,0.00,0.00,20.317）
/// - **Verifies**: SPEC-PROT-002, SPEC-PROT-003, SPEC-PROT-005, SPEC-PROT-011
#[test]
fn trips_on_overcurrent() {
    let rows = check_rows(154..=154);
    assert_eq!(rows[155], "1.54,FAULT,0.00,0.00,20.317");
}

/// ST-06 FAULT を保ち、電流が 0.9 倍ずつ減って 2.50 s で終わる
///
/// - **目的**: FAULT が保持され、ゲート遮断後の電流が 1 − R·dt / L = 0.9 倍ずつ減ることと、シナリオの長さを確認する。
/// - **技法**: システムテスト（期待値 CSV との比較）・状態遷移テスト（FAULT の保持）
/// - **手順**:
///   1. `sim_inv`（オプションなし）を実行し、出力を期待値 CSV と比べる
/// - **期待値**:
///   - 1.55〜2.50 s の 96 行が期待値と一致する（1.55 s は FAULT,0.00,0.00,18.285）
///   - 行はヘッダ ＋ 251 行で終わる
/// - **Verifies**: SPEC-PROT-007, SPEC-SIM-001, SPEC-SIM-002
#[test]
fn holds_fault_while_current_decays() {
    let rows = check_rows(155..=250);
    assert_eq!(rows[156], "1.55,FAULT,0.00,0.00,18.285");
    assert_eq!(rows[251], "2.50,FAULT,0.00,0.00,0.001");
}
