//! HAL 層の模擬インバータと Hardware 層の模擬モータのコンポーネント統合テスト（IT-HSIM-01〜07。C 版の `test_hal_sim.cpp` と同じケース）
//!
//! モータの式そのものは、Hardware 層のテスト（UT-DRV・UT-PMSM）で確かめる。

use inv_hal::{HalInverter, HalVectorInverter};
use inv_hal_sim::{SimInverter, SimVecInverter, SimVecInverterConfig, SimVecMeasure};

/// 製品と同じ仮想 PMSM のパラメータ
const PMSM: SimVecInverterConfig = SimVecInverterConfig {
    r_ohm: 0.5,
    l_h: 0.005,
    flux_wb: 0.2,
    inertia_kgm2: 0.005,
    friction_nms: 0.001,
    pole_pairs: 2.0,
};

/// IT-HSIM-01 電圧を指令すると RL 回路の電流が流れ、遮断すると減衰する
///
/// - **目的**: HAL の電圧指令・電流計測・遮断が、模擬モータにつながっていることを確認する。
/// - **技法**: 計算式との一致（i += dt × (V − R i) ÷ L）
/// - **手順**:
///   1. R = 20 Ω、L = 0.5 H で、指令前に 1 ステップ（0.01 s）進める
///   2. 100 V を指令して 2 ステップ進める
///   3. 遮断して 1 ステップ進める
/// - **期待値**:
///   - 手順 1: 0 A。手順 2: 2 A → 3.2 A。手順 3: 1.92 A（誤差 1e-9 A 以内）
/// - **Verifies**: SPEC-ARCH-001, SPEC-SIM-001
#[test]
#[allow(clippy::float_cmp)]
fn voltage_drives_current_until_shutdown() {
    let mut inv = SimInverter::new(20.0, 0.5);
    inv.step(0.01);
    assert_eq!(inv.read_current_a(), 0.0);
    inv.set_pwm_voltage(100.0);
    inv.step(0.01);
    assert!((inv.read_current_a() - 2.0).abs() < 1e-9);
    inv.step(0.01);
    assert!((inv.read_current_a() - 3.2).abs() < 1e-9);
    inv.gate_shutdown();
    inv.step(0.01);
    assert!((inv.read_current_a() - 1.92).abs() < 1e-9);
    assert!(!inv.poll_hw_trip());
}

/// IT-HSIM-02 負荷抵抗を変えると、次のステップから電流の変わり方が変わる
///
/// - **目的**: 負荷の急変（標準シナリオの 1.5 s）を、HAL 層の関数で起こせることを確認する。
/// - **技法**: 計算式との一致
/// - **手順**:
///   1. R = 20 Ω、L = 0.5 H、100 V で 1 ステップ進め、抵抗を 5 Ω にして 1 ステップ進める
/// - **期待値**:
///   - 2 A → 2 + 0.01 × (100 − 5 × 2) ÷ 0.5 = 3.8 A（誤差 1e-9 A 以内）
/// - **Verifies**: SPEC-SIM-002
#[test]
#[allow(clippy::float_cmp)]
fn load_change_takes_effect() {
    let mut inv = SimInverter::new(20.0, 0.5);
    inv.set_pwm_voltage(100.0);
    inv.step(0.01);
    inv.set_load_ohm(5.0);
    assert_eq!(inv.load_ohm(), 5.0);
    inv.step(0.01);
    assert!((inv.read_current_a() - 3.8).abs() < 1e-9);
}

/// IT-HSIM-03 三相の電圧を指令すると三相の電流が流れ、遮断すると 0 A になる
///
/// - **目的**: HAL の三相の電圧指令・電流計測・遮断が、相を取り違えずに仮想 PMSM につながっていることを確認する。
/// - **技法**: 代表値（機械角 0 では d 軸が U 相と重なる）
/// - **手順**:
///   1. 初期状態の電流と機械角を読む
///   2. (U, V, W) = (10, −5, −5) V を指令して 1 ステップ（100 µs）進める
///   3. 遮断して 1 ステップ進める
/// - **期待値**:
///   - 手順 1: 0 A・0 rad。手順 2: (0.2, −0.1, −0.1) A（誤差 1e-5 A 以内）。手順 3: 0 A。遮断の記録は常に false
/// - **Verifies**: SPEC-ARCH-001, SPEC-VEC-018, SPEC-VEC-019
#[test]
#[allow(clippy::float_cmp)]
fn phase_voltages_drive_phase_currents() {
    let mut inv = SimVecInverter::new(PMSM);
    assert_eq!(inv.read_phase_currents(), [0.0; 3]);
    assert_eq!(inv.read_rotor_angle_rad(), 0.0);
    inv.set_phase_voltages(10.0, -5.0, -5.0);
    inv.step(1e-4);
    for (actual, expected) in inv.read_phase_currents().iter().zip([0.2, -0.1, -0.1]) {
        assert!((actual - expected).abs() <= 1e-5, "{actual} / {expected}");
    }
    inv.gate_shutdown();
    inv.step(1e-4);
    assert_eq!(inv.read_phase_currents(), [0.0; 3]);
    assert!(!inv.poll_hw_trip());
}

/// IT-HSIM-04 q 軸に電圧を掛けると回り出し、負荷トルクを掛けると遅くなる
///
/// - **目的**: 機械角の計測と負荷トルクの変更が、仮想 PMSM につながっていることを確認する。
/// - **技法**: 同じ電圧で、負荷なしと負荷ありを比べる
/// - **手順**:
///   1. q 軸の向き（V 相 5 V・W 相 −5 V）を 20 ms 掛ける。負荷 0 N·m と 0.3 N·m の 2 台で行う
/// - **期待値**:
///   - どちらも機械角 > 0 で、負荷ありのほうが小さい
/// - **Verifies**: SPEC-ARCH-001, SPEC-VEC-018, SPEC-VEC-020
#[test]
#[allow(clippy::float_cmp)]
fn angle_advances_and_load_slows() {
    let [free, loaded] = [0.0, 0.3].map(|load_nm| {
        let mut inv = SimVecInverter::new(PMSM);
        inv.set_load_torque(load_nm);
        assert_eq!(inv.load_nm(), load_nm);
        inv.set_phase_voltages(0.0, 5.0, -5.0);
        for _ in 0..200 {
            inv.step(1e-4);
        }
        inv.read_rotor_angle_rad()
    });
    assert!(loaded > 0.0);
    assert!(free > loaded, "{free} / {loaded}");
}

/// IT-HSIM-05 模擬モータの定数と、使える範囲を読み書きできる
///
/// - **目的**: main が Hardware 層を直接使わずに、モータの定数を変えて範囲を確かめられることを確認する。
/// - **技法**: 計算式との一致（最大の抵抗 = L ÷ dt、最小のインダクタンス = R × dt）
/// - **手順**:
///   1. R = 20 Ω、L = 0.5 H で作り、刻み 10 ms での範囲を読む
///   2. L を 1 H、R を 80 Ω に変え、もう一度読む
///   3. 電圧を指令し、遮断する
/// - **期待値**:
///   - 手順 1: 今の値は 20 Ω・0.5 H、範囲は 50 Ω まで・0.2 H から（誤差 1e-9 未満）
///   - 手順 2: 今の値は 80 Ω・1 H、範囲は 100 Ω まで・0.8 H から
///   - 手順 3: ゲートは、始めは遮断、指令の後は有効、遮断の後は遮断
/// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-004, SPEC-PARAM-005, SPEC-PARAM-006
#[test]
#[allow(clippy::float_cmp)]
fn motor_constants_and_limits() {
    let mut inv = SimInverter::new(20.0, 0.5);
    assert_eq!((inv.load_ohm(), inv.inductance_h()), (20.0, 0.5));
    assert!((inv.max_load_ohm(0.01) - 50.0).abs() < 1e-9);
    assert!((inv.min_inductance_h(0.01) - 0.2).abs() < 1e-9);

    inv.set_inductance_h(1.0);
    inv.set_load_ohm(80.0);
    assert_eq!((inv.load_ohm(), inv.inductance_h()), (80.0, 1.0));
    assert!((inv.max_load_ohm(0.01) - 100.0).abs() < 1e-9);
    assert!((inv.min_inductance_h(0.01) - 0.8).abs() < 1e-9);

    assert!(!inv.gate_on());
    inv.set_pwm_voltage(1.0);
    assert!(inv.gate_on());
    inv.gate_shutdown();
    assert!(!inv.gate_on());
}

/// IT-HSIM-06 仮想 PMSM の定数・負荷トルク・ゲートの状態を読み書きできる
///
/// - **目的**: main が Hardware 層を直接使わずに、モータの条件を変え、今の値を波形に出せることを確認する。
/// - **技法**: 書いた値と読んだ値の一致、状態の変化（ゲート遮断 → 有効 → 遮断）
/// - **手順**:
///   1. 標準の定数で作って読む
///   2. 負荷トルクを 2 N·m、鎖交磁束を 0.4 Wb に変えて読む
///   3. HAL から電圧を出し、続けて遮断する
/// - **期待値**:
///   - 手順 1: 標準の定数、0 N·m、ゲート遮断
///   - 手順 2: 2 N·m、0.4 Wb。ほかの定数は変わらない
///   - 手順 3: ゲートは有効、遮断の順
/// - **Verifies**: SPEC-PARAM-009, SPEC-PARAM-010
#[test]
#[allow(clippy::float_cmp)]
fn pmsm_constants_load_and_gate() {
    let mut inv = SimVecInverter::new(PMSM);
    assert_eq!(inv.config(), &PMSM);
    assert_eq!(inv.load_nm(), 0.0);
    assert!(!inv.gate_on());

    let changed = SimVecInverterConfig {
        flux_wb: 0.4,
        ..PMSM
    };
    inv.set_load_torque(2.0);
    inv.set_config(changed);
    assert_eq!(inv.load_nm(), 2.0);
    assert_eq!(inv.config(), &changed);

    inv.set_phase_voltages(1.0, -0.5, -0.5);
    assert!(inv.gate_on());
    inv.gate_shutdown();
    assert!(!inv.gate_on());
}

/// IT-HSIM-07 仮想 PMSM の物理量をまとめて読める
///
/// - **目的**: 波形で観測する三相の電流と電圧・機械角・速度・トルクが、仮想 PMSM の今の値であることを確認する。
/// - **技法**: 計算式との一致、HAL から読んだ値との一致、状態の変化（通電 → 遮断）
/// - **手順**:
///   1. 始めの値を読む
///   2. U・V・W 相に 0・5√3・−5√3 V（電気角 0 では q 軸に 10 V）を指令し、100 µs を 2 回進めて読む
///   3. 遮断して、1 回進めて読む
/// - **期待値**:
///   - 手順 1: すべて 0
///   - 手順 2: 電圧は指令した値。電流と角度は HAL から読んだ値と同じ。
///     速度は、1 回目に流れた 0.2 A（10 V × 100 µs ÷ 5 mH）によるトルク 0.12 N·m が 100 µs 働いた 0.0024 rad/s（誤差 1e-5 以内）、
///     トルクは 1.5 × 極対数 2 × 0.2 Wb × q 軸電流（三相の電流から求めた大きさ。誤差 1e-4 N·m 以内）
///   - 手順 3: 電流・電圧・トルクは 0、速度は 0 より大きい
/// - **Verifies**: SPEC-PARAM-009
#[test]
#[allow(clippy::float_cmp)]
fn measures_physical_quantities() {
    let mut inv = SimVecInverter::new(PMSM);
    let zero = SimVecMeasure {
        currents_a: [0.0; 3],
        voltages_v: [0.0; 3],
        angle_rad: 0.0,
        speed_rad_s: 0.0,
        torque_nm: 0.0,
    };
    assert_eq!(inv.measure(), zero);

    let v = 5.0 * 3.0_f32.sqrt();
    inv.set_phase_voltages(0.0, v, -v);
    inv.step(1e-4);
    inv.step(1e-4);
    let m = inv.measure();
    assert_eq!(m.currents_a, inv.read_phase_currents());
    assert_eq!(m.voltages_v, [0.0, v, -v]);
    assert_eq!(m.angle_rad, inv.read_rotor_angle_rad());
    assert!((m.speed_rad_s - 0.0024).abs() < 1e-5);
    let square: f32 = m.currents_a.iter().map(|i| i * i).sum();
    assert!((m.torque_nm - (0.6 * (square * 2.0 / 3.0).sqrt())).abs() < 1e-4);

    inv.gate_shutdown();
    inv.step(1e-4);
    let m = inv.measure();
    assert_eq!(m.currents_a, [0.0; 3]);
    assert_eq!(m.voltages_v, [0.0; 3]);
    assert_eq!(m.torque_nm, 0.0);
    assert!(m.speed_rad_s > 0.0);
}
