//! Application 層から模擬モータまでのコンポーネント統合テスト
//! （IT-CTRL-01〜05、C 言語版 `tests/integration/test_control_sim.cpp` と同じケース）
//!
//! `ControlTask` → `InverterApp` / `VectorApp` → `InverterIo` → 模擬インバータ → 模擬モータ のインタフェースを確かめる。
//! テストダブルはカウンタだけで、ほかは製品のコンポーネントをつなぐ。
//! `sim_inv` の起動・CSV の出力は通らない（それは `system_*.rs` で確かめる）。
//!
//! 統合の順序はボトムアップ。HAL ＋ 模擬モータ（`03_hal_sim/tests/integration_hal_sim.rs`）を確かめた上に、
//! Application 層と Middleware 層を重ねる。

use inv_app::control_task::ControlTask;
use inv_app::vector::{VecConfig, VectorApp};
use inv_app::{ControlConfig, InverterApp, InverterState};
use inv_hal::{HalInverter, HalVectorInverter};
use inv_hal_sim::{SimInverter, SimVecInverter, SimVecInverterConfig};
use inv_middleware::inverter_io::{InverterIo, VecInverterIo};
use std::cell::Cell;
use std::f64::consts::PI;

/// V/f 制御の制御周期 \[s\]
const DT: f64 = 0.01;
/// 製品と同じ V/f 制御の設定
const VF: ControlConfig = ControlConfig {
    v_per_hz: 4.0,
    max_voltage_v: 200.0,
    accel_rate_hz_s: 50.0,
    oc_threshold_a: 15.0,
};

/// 模擬モータにつないだ V/f 制御のソフト
type VfLoop = InverterApp<InverterIo<SimInverter>>;
/// 仮想 PMSM につないだベクトル制御のソフト
type VectorLoop = VectorApp<VecInverterIo<SimVecInverter>>;

/// V/f 制御のソフトを模擬モータ（20 Ω、0.5 H）につなぐ
fn vf_loop() -> VfLoop {
    InverterApp::new(InverterIo::new(SimInverter::new(20.0, 0.5)), VF)
}

/// 制御周期の処理とモータの 1 ステップを `n` 回くり返す
fn run_vf(app: &mut VfLoop, n: usize) {
    for _ in 0..n {
        app.tick(DT);
        app.io_mut().hal_mut().step(DT);
    }
}

/// ベクトル制御のソフトを仮想 PMSM につなぐ（設定は `sim_inv` と同じ）
fn vector_loop() -> VectorLoop {
    let motor = SimVecInverterConfig {
        r_ohm: 0.5,
        l_h: 0.005,
        flux_wb: 0.2,
        inertia_kgm2: 0.005,
        friction_nms: 0.001,
        pole_pairs: 2.0,
    };
    let vec = VecConfig {
        current_kp: 6.0,
        current_ki: 600.0,
        speed_kp: 0.8,
        speed_ki: 5.0,
        iq_max_a: 10.0,
        max_voltage_v: 200.0,
        l_h: 0.005,
        flux_wb: 0.2,
        pole_pairs: 2.0,
    };
    VectorApp::new(VecInverterIo::new(SimVecInverter::new(motor)), VF, vec)
}

/// 制御周期（100 µs）の処理とモータの 1 ステップを `n` 回くり返す
fn run_vector(app: &mut VectorLoop, n: usize) {
    for _ in 0..n {
        app.tick(1e-4);
        app.io_mut().hal_mut().step(1e-4);
    }
}

/// `actual` と `expected` の差が `tol` 以下か確かめる
fn assert_near(actual: f64, expected: f64, tol: f64) {
    assert!(
        (actual - expected).abs() <= tol,
        "actual {actual}, expected {expected}"
    );
}

/// IT-CTRL-01 V/f 制御の電圧が模擬モータに届き、流れた電流が Application 層に戻る
///
/// - **目的**: 電圧指令（下り）と電流の計測（上り）が、層の間で値も単位も変わらずに伝わることを確認する。
/// - **技法**: 計算式との一致（定常電流 = V ÷ R。電圧が違う値で届けば電流も変わる）
/// - **手順**:
///   1. 50 Hz の運転指令を出し、200 周期（2 s）進める
/// - **期待値**:
///   - `Run` で 50 Hz・200 V
///   - Application 層の電流は 200 ÷ 20 = 10 A（誤差 0.01 A 以内）
/// - **Verifies**: SPEC-ARCH-001, SPEC-VF-004, SPEC-PROT-001
#[test]
fn voltage_goes_down_and_current_comes_back() {
    let mut app = vf_loop();
    app.start(50.0);
    run_vf(&mut app, 200);
    assert_eq!(app.state(), InverterState::Run);
    assert_near(app.freq_hz(), 50.0, 1e-9);
    assert_near(app.voltage_v(), 200.0, 1e-9);
    assert_near(app.current_a(), 10.0, 0.01);
}

/// IT-CTRL-02 負荷の急変で流れた過電流で止まり、模擬モータの電流も止まる
///
/// - **目的**: 過電流の判定から遮断までが層をまたいで働き、原因を除いてリセットすれば閉ループに戻ることを確認する。
/// - **技法**: 状態遷移（Run → Fault → Stop → Run）
/// - **手順**:
///   1. 50 Hz で 200 周期運転し、負荷抵抗を 5 Ω にして 100 周期進める
///   2. 負荷抵抗を 20 Ω に戻し、リセットと 30 Hz の運転指令を出して 200 周期進める
/// - **期待値**:
///   - 手順 1: `Fault` で、遮断が届いて模擬モータの電流は減衰し 0.1 A 未満
///   - 手順 2: `Run` で、電流は 4 × 30 ÷ 20 = 6 A（誤差 0.01 A 以内）
/// - **Verifies**: SPEC-PROT-003, SPEC-PROT-008, SPEC-PROT-011
#[test]
fn overcurrent_stops_the_motor_and_can_recover() {
    let mut app = vf_loop();
    app.start(50.0);
    run_vf(&mut app, 200);
    app.io_mut().hal_mut().set_load_ohm(5.0);
    run_vf(&mut app, 100);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(app.io().hal().read_current_a().abs() < 0.1);

    app.io_mut().hal_mut().set_load_ohm(20.0);
    app.reset_fault();
    app.start(30.0);
    run_vf(&mut app, 200);
    assert_eq!(app.state(), InverterState::Run);
    assert_near(app.current_a(), 6.0, 0.01);
}

/// IT-CTRL-03 ベクトル制御の閉ループで、速度と電流がモータの式の値に落ち着く
///
/// - **目的**: 三相の電流・機械角（上り）と三相の電圧（下り）を、相や軸を取り違えずにつないでいることを確認する。
///   取り違えると回らないか、d 軸電流が残る。
/// - **技法**: 計算式との一致（定常の q 軸電流 = (負荷 + B × 機械角速度) ÷ (1.5 × 極対数 × 鎖交磁束)）
/// - **手順**:
///   1. 負荷 1 N·m で 30 Hz の運転指令を出し、2 s 進める
/// - **期待値**:
///   - `Run` で、計測した速度は 30 Hz（誤差 0.05 Hz 以内）
///   - q 軸電流は (1 + 0.001 × 30π) ÷ 0.6 A、d 軸電流は 0 A（誤差 0.01 A 以内）
/// - **Verifies**: SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-013, SPEC-VEC-021
#[test]
fn speed_and_current_settle_to_the_motor_equation() {
    let mut app = vector_loop();
    app.io_mut().hal_mut().set_load_torque(1.0);
    app.start(30.0);
    run_vector(&mut app, 20_000);
    assert_eq!(app.state(), InverterState::Run);
    assert_near(app.speed_hz().into(), 30.0, 0.05);
    let i = app.current_dq();
    assert_near(i.q.into(), (1.0 + 0.001 * 30.0 * PI) / 0.6, 0.01);
    assert_near(i.d.into(), 0.0, 0.01);
}

/// IT-CTRL-04 停止指令で減速し、STOP になると仮想 PMSM の電流が止まる
///
/// - **目的**: 停止のときの遮断が、Application 層から仮想 PMSM まで届くことを確認する。
/// - **技法**: 状態遷移（Run → Stop）
/// - **手順**:
///   1. 20 Hz で 1 s 運転し、停止指令を出して 0.5 s 進める
/// - **期待値**:
///   - `Stop` で、三相の電流はどれも 0 A（ゲート遮断中は電流が流れない）
/// - **Verifies**: SPEC-VEC-014, SPEC-VEC-019
#[test]
#[allow(clippy::float_cmp)]
fn stop_opens_the_motor_gate() {
    let mut app = vector_loop();
    app.start(20.0);
    run_vector(&mut app, 10_000);
    assert_eq!(app.state(), InverterState::Run);
    app.stop();
    run_vector(&mut app, 5_000);
    assert_eq!(app.state(), InverterState::Stop);
    assert_eq!(app.io().hal().read_phase_currents(), [0.0; 3]);
}

/// IT-CTRL-05 制御周期の割り込みから、模擬モータまで一続きに動く
///
/// - **目的**: ファームウェアと同じ入口（`ControlTask`）からの運転・停止が、模擬モータまで届くことを確認する。
/// - **技法**: 状態遷移（Stop → Run → Stop）。割り込みはテストが `on_timer` を呼んで起こす
/// - **手順**:
///   1. 25 Hz の運転指令を出し、割り込みを 200 回起こす
///   2. 停止指令を出し、割り込みを 100 回起こす
/// - **期待値**:
///   - 手順 1: `Run`・25 Hz・100 V で、電流は 100 ÷ 20 = 5 A（誤差 0.01 A 以内）
///   - 手順 2: `Stop` で、模擬モータの電流は 0.1 A 未満
/// - **Verifies**: SPEC-TASK-001, SPEC-ARCH-001
#[test]
fn timer_interrupt_drives_the_motor() {
    let task = ControlTask::new(DT, 1000);
    assert!(task.install(vf_loop()).is_none());
    let count = Cell::new(0_u32);
    let run = |n: usize| {
        for _ in 0..n {
            count.set(count.get() + 1000);
            task.on_timer(|| count.get(), |app| app.io_mut().hal_mut().step(DT));
        }
    };

    task.with(|app| app.start(25.0)).expect("installed");
    run(200);
    task.with(|app| {
        assert_eq!(app.state(), InverterState::Run);
        assert_near(app.freq_hz(), 25.0, 1e-9);
        assert_near(app.voltage_v(), 100.0, 1e-9);
        assert_near(app.current_a(), 5.0, 0.01);
    })
    .expect("installed");

    task.with(InverterApp::stop).expect("installed");
    run(100);
    task.with(|app| {
        assert_eq!(app.state(), InverterState::Stop);
        assert!(app.io().hal().read_current_a().abs() < 0.1);
    })
    .expect("installed");
}
