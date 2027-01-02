//! ベクトル制御のシステムテスト（ST-07〜10、C 言語版 `tests/system/test_sim_vector.cpp` と同じケース）
//!
//! `sim_inv --control vector` を起動し、標準出力の CSV をモータの式から求めた値（定常状態の速度・電流）と、
//! 状態遷移・保護の振る舞いで確かめる。C 言語版と CSV がバイト単位で一致することは `just parity` で確かめる。
//!
//! 仮想 PMSM: R = 0.5 Ω、L = 5 mH、鎖交磁束 0.2 Wb、J = 0.005 kg·m²、B = 0.001 N·m·s/rad、極対数 2。
//! 負荷 T \[N·m\]・速度 f \[Hz\]（電気角）の定常の q 軸電流は (T + B × 2πf ÷ 2) ÷ (1.5 × 2 × 0.2)。

use std::f64::consts::PI;
use std::process::Command;

/// ベクトル制御の指令ファイル（C 言語版の `scenarios/`）
const VECTOR_SCENARIO: &str = concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../../../embedded-inverter-blueprint-c/scenarios/vector-torque-stop.txt"
);

/// 制御方式を切り替える指令ファイル（C 言語版の `scenarios/`）
const SWITCH_SCENARIO: &str = concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../../../embedded-inverter-blueprint-c/scenarios/switch-control.txt"
);

/// ベクトル制御の CSV の 1 行
#[derive(Debug)]
struct Row {
    /// 時刻 \[s\]
    t: f64,
    /// 状態
    state: String,
    /// 速度の目標 \[Hz\]
    freq: f64,
    /// 電圧ベクトルの大きさ \[V\]
    volt: f64,
    /// 電流ベクトルの大きさ \[A\]
    cur: f64,
    /// 速度 \[Hz\]
    speed: f64,
    /// d 軸電流 \[A\]
    id: f64,
    /// q 軸電流 \[A\]
    iq: f64,
}

/// `sim_inv --control vector` を `args` を加えて実行し、ヘッダと各行（周期 k の行は k 番目）を返す
fn run(args: &[&str]) -> (String, Vec<Row>) {
    let out = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .args(["--control", "vector"])
        .args(args)
        .output()
        .expect("cannot start sim_inv");
    assert!(out.status.success());
    let stdout = String::from_utf8(out.stdout).expect("utf-8");
    let mut lines = stdout.lines();
    let header = lines.next().expect("header").to_owned();
    let rows = lines
        .map(|line| {
            let c: Vec<&str> = line.split(',').collect();
            assert_eq!(c.len(), 8, "{line}");
            let num = |i: usize| c[i].parse::<f64>().expect("number");
            Row {
                t: num(0),
                state: c[1].to_owned(),
                freq: num(2),
                volt: num(3),
                cur: num(4),
                speed: num(5),
                id: num(6),
                iq: num(7),
            }
        })
        .collect();
    (header, rows)
}

/// 負荷 `load_nm`・速度 `speed_hz` での定常の q 軸電流 \[A\]
fn steady_iq(load_nm: f64, speed_hz: f64) -> f64 {
    let omega_m = 2.0 * PI * speed_hz / 2.0;
    (load_nm + (0.001 * omega_m)) / (1.5 * 2.0 * 0.2)
}

/// `actual` と `expected` の差が `tol` 以下か確かめる
fn assert_near(actual: f64, expected: f64, tol: f64, what: &str) {
    assert!(
        (actual - expected).abs() <= tol,
        "{what}: actual {actual}, expected {expected}"
    );
}

/// ST-07 ベクトル制御の標準シナリオで、速度の目標まで加速する
///
/// - **目的**: 4 層と仮想 PMSM を結合し、速度制御と電流制御で 50 Hz まで加速できることと、CSV の形を確認する。
/// - **技法**: システムテスト（ベクトル制御の標準シナリオ。0.1 s で 50 Hz 運転、1.5 s で負荷 1 N·m）
/// - **手順**:
///   1. `sim_inv --control vector` を実行する
/// - **期待値**:
///   - ヘッダは time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a で、0.00〜2.50 s の 251 行
///   - 0.09 s までは STOP で電圧 0 V、0.10 s から RUN
///   - 速度の目標は 50 Hz/s で上がり、1.10 s で 50.00 Hz
///   - 1.10 s の速度は 50 Hz の 1% 以内（加速に遅れずに追従する）
///   - すべての行で d 軸電流の絶対値は 0.005 A 以下、電流の大きさは q 軸電流の上限 10 A 以下
/// - **Verifies**: SPEC-VEC-015, SPEC-VEC-017, SPEC-VEC-009, SPEC-VEC-012
#[test]
#[allow(clippy::float_cmp)]
fn standard_scenario_accelerates() {
    let (header, rows) = run(&[]);
    assert_eq!(
        header,
        "time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a"
    );
    assert_eq!(rows.len(), 251);
    for r in &rows[..10] {
        assert_eq!(r.state, "STOP", "{}", r.t);
        assert_eq!(r.volt, 0.0, "{}", r.t);
    }
    assert_eq!(rows[10].state, "RUN");
    assert_near(rows[60].freq, 25.0, 0.02, "freq 0.60 s");
    assert_eq!(rows[110].freq, 50.0);
    assert_near(rows[110].speed, 50.0, 0.5, "speed 1.10 s");
    for r in &rows {
        assert!(r.id.abs() <= 0.005, "id at {}", r.t);
        assert!(r.cur <= 10.0, "current at {}", r.t);
    }
}

/// ST-08 負荷をかけると速度が一度下がり、定常の速度・電流がモータの式の値に戻る
///
/// - **目的**: 速度制御の積分で負荷の変化を打ち消し、定常の誤差が残らないことと、定常の電流・電圧がモータの式と一致することを確認する。
/// - **技法**: システムテスト（モータの式から求めた定常状態との比較）
/// - **手順**:
///   1. `sim_inv --control vector` を実行する（1.5 s で負荷 1 N·m）
/// - **期待値**:
///   - 1.5〜2.0 s の速度の最小は 49.0 Hz 未満（負荷が効いている）
///   - 2.50 s の速度 = 50 Hz（誤差 0.05 Hz 以内）
///   - 2.50 s の q 軸電流 = (1 + B × 50π) ÷ 0.6 ≒ 1.9285 A（誤差 0.002 A 以内）、d 軸電流 = 0 A（誤差 0.002 A 以内）
///   - 2.50 s の電圧 = √((ω_e L iq)² + (R iq + ω_e × 0.2)²) ≒ 63.87 V（誤差 0.05 V 以内。ω_e = 100π rad/s）
/// - **Verifies**: SPEC-VEC-021, SPEC-VEC-013, SPEC-VEC-020, SPEC-VEC-023
#[test]
fn recovers_speed_after_load_step() {
    let (_, rows) = run(&[]);
    assert_eq!(rows.len(), 251);
    let lowest = rows[150..=200]
        .iter()
        .map(|r| r.speed)
        .fold(f64::INFINITY, f64::min);
    assert!(lowest < 49.0, "lowest {lowest}");

    let last = &rows[250];
    let iq = steady_iq(1.0, 50.0);
    let omega_e = 2.0 * PI * 50.0;
    let vd = omega_e * 0.005 * iq;
    let vq = (0.5 * iq) + (omega_e * 0.2);
    assert_near(last.speed, 50.0, 0.05, "speed");
    assert_near(last.iq, iq, 0.002, "iq");
    assert_near(last.id, 0.0, 0.002, "id");
    assert_near(last.volt, vd.hypot(vq), 0.05, "voltage");
}

/// ST-09 停止指令で減速して STOP になり、負荷で止まった後に再び運転できる
///
/// - **目的**: ベクトル制御でも、停止と再運転の状態遷移が V/f 制御と同じであることと、ゲート遮断後に電流が 0 A になることを確認する。
/// - **技法**: システムテスト・状態遷移テスト（RUN → STOP → RUN）
/// - **手順**:
///   1. `sim_inv --control vector --commands scenarios/vector-torque-stop.txt --duration 4` を実行する
///      （0.10 s run 30、1.00 s torque 2、1.60 s stop、2.50 s torque 0、2.60 s run 20、3.50 s quit）
/// - **期待値**:
///   - 1.60 s の速度 = 30 Hz（誤差 0.2 Hz 以内）、q 軸電流 = 負荷 2 N·m の定常値（誤差 0.02 A 以内）
///   - 速度の目標が 0 Hz に達した 2.20 s に STOP になり、2.21 s 以降は電流 0 A・電圧 0 V
///   - 2.50 s の速度の絶対値は 0.05 Hz 以下（負荷で止まり、逆向きには回らない）
///   - 2.60 s から RUN、3.40 s の速度 = 20 Hz（誤差 0.2 Hz 以内）。quit で 3.49 s の行（350 行）で終わる
/// - **Verifies**: SPEC-VEC-014, SPEC-VEC-019, SPEC-VEC-023, SPEC-CMD-006
#[test]
#[allow(clippy::float_cmp)]
fn stops_and_restarts_with_commands() {
    let (_, rows) = run(&["--commands", VECTOR_SCENARIO, "--duration", "4"]);
    assert_eq!(rows.len(), 350);
    assert_near(rows[160].speed, 30.0, 0.2, "speed 1.60 s");
    assert_near(rows[160].iq, steady_iq(2.0, 30.0), 0.02, "iq 1.60 s");
    assert_eq!(rows[219].state, "RUN");
    assert_eq!(rows[220].state, "STOP");
    for r in &rows[221..260] {
        assert_eq!(r.state, "STOP", "{}", r.t);
        assert_eq!(r.cur, 0.0, "{}", r.t);
        assert_eq!(r.volt, 0.0, "{}", r.t);
    }
    assert!(rows[250].speed.abs() <= 0.05);
    assert_eq!(rows[260].state, "RUN");
    assert_near(rows[340].speed, 20.0, 0.2, "speed 3.40 s");
}

/// ST-10 停止中に制御方式を切り替え、それぞれの方式で運転できる
///
/// - **目的**: 起動し直さずに V/f 制御とベクトル制御を行き来できることと、出力の形が切り替わることを確認する。
/// - **技法**: システムテスト・状態遷移テスト（V/f 制御 → ベクトル制御 → V/f 制御）
/// - **手順**:
///   1. `sim_inv --commands scenarios/switch-control.txt --duration 2` を実行する
///      （0.05 s でベクトル制御、0.10 s run 20、0.30 s の切り替えは運転中、0.80 s stop、1.40 s で V/f 制御、1.50 s run 20）
/// - **期待値**:
///   - ヘッダは、始め・0.05 s・1.40 s の 3 回で、列の数は 5・8・5
///   - 0.30 s・1.30 s の指令は、理由を出して断る
///   - 0.80 s の速度は 20 Hz（誤差 0.5 Hz 以内）。1.95 s は V/f 制御の 20 Hz・80 V
///   - 時刻は 0.00 s から 2.00 s まで、抜けも戻りもない
/// - **Verifies**: SPEC-PARAM-013
#[test]
fn switches_control_while_stopped() {
    let out = Command::new(env!("CARGO_BIN_EXE_sim_inv"))
        .args(["--commands", SWITCH_SCENARIO, "--duration", "2"])
        .output()
        .expect("cannot start sim_inv");
    assert!(out.status.success());
    let stdout = String::from_utf8(out.stdout).expect("utf-8");
    let mut headers = Vec::new();
    let mut rows: Vec<Vec<&str>> = Vec::new();
    for line in stdout.lines().filter(|l| !l.starts_with(['#', '@'])) {
        let cells: Vec<&str> = line.split(',').collect();
        if line.starts_with("time_s") {
            headers.push((rows.len(), cells.len()));
        } else {
            assert_eq!(cells.len(), headers.last().expect("header").1, "{line}");
            rows.push(cells);
        }
    }
    assert_eq!(headers, [(0, 5), (5, 8), (140, 5)]);
    for reply in [
        "# ok set control_mode 1 0.05",
        "# error set control_mode STOP のときだけ変えられます（今は RUN）",
        "# error set control_mode 整数で",
        "# ok set control_mode 0 1.40",
    ] {
        assert!(stdout.contains(reply), "{reply}");
    }
    assert_eq!(rows.len(), 201);
    for (k, row) in (0_u32..).zip(&rows) {
        let t: f64 = row[0].parse().expect("number");
        assert_near(t, f64::from(k) * 0.01, 0.001, "time");
    }
    assert_near(rows[80][5].parse().expect("number"), 20.0, 0.5, "speed");
    assert_eq!(rows[195][..4], ["1.95", "RUN", "20.00", "80.00"]);
}
