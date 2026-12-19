//! Application 層と実機の HAL のコンポーネント統合テスト（IT-STM-01〜03）
//!
//! `InverterApp` → `InverterIo` → `Stm32Inverter` のインタフェースを確かめる。周辺回路は模擬に差し替える。
//! 実機の HAL だけの振る舞いは、クレートの中のコンポーネントテスト（UT-STM）で確かめる。

use fake_board::*;
use inv_app::{ControlConfig, InverterApp, InverterState, OC_TRIP_COUNT};
use inv_hal::HalInverter;
use inv_hal_stm32::{Config, HardwareTrip, InitError, PhaseCurrentAdc, Stm32Inverter};
use inv_middleware::inverter_io::InverterIo;

#[path = "support/fake_board.rs"]
mod fake_board;

/// IT-STM-01 Application 層と組み合わせて、運転・過電流トリップ・遮断ができる
///
/// - **目的**: Application 層を変えずに実機の HAL を差し込め、過電流のときに出力段が止まることを確認する。
/// - **技法**: コンポーネント統合テスト（Application 層 ＋ 実機の HAL ＋ 模擬の周辺回路）
/// - **手順**:
///   1. `start(50.0)` の後、`tick` と `set_frequency` を 10 回行う
///   2. 電流を U = 16 A（しきい値 15 A）にして `tick` を `OC_TRIP_COUNT`（3）回行う
/// - **期待値**:
///   - 手順 1: `Run` になり、ゲートが有効で、線間電圧が出ている
///   - 手順 2: `Fault` になり、ゲートが遮断され、線間電圧が 0 V になる
/// - **Verifies**: SPEC-HW-001, SPEC-HW-008
#[test]
fn works_with_app_layer() {
    let (b, mut app) = running_app();
    assert_eq!(app.state(), InverterState::Run);
    assert!(b.gate.get() && !is_zero_voltage(&b));
    b.counts.set(Some([2848, 1648]));
    tick_trip_count(&mut app);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(!b.gate.get() && is_zero_voltage(&b));
}

/// IT-STM-02 ハードウェアの遮断で Application 層が Fault になり、原因がなくなれば復帰できる
///
/// - **目的**: 電流の計測値が正常でも、遮断が Application 層に伝わって止まり、直れば運転し直せることを確認する。
/// - **技法**: コンポーネント統合テスト（Application 層 ＋ 実機の HAL ＋ 模擬の周辺回路）
/// - **前提**: Application 層に注入し、50 Hz に向けて運転中（電流 0 A）
/// - **手順**:
///   1. 遮断信号を入れて `tick` を 1 回行う
///   2. 遮断信号が続いたまま、`reset_fault`・`start`・`tick` を行う
///   3. 遮断信号を戻して `tick`・`reset_fault`・`start`・`tick` を行う
/// - **期待値**:
///   - 手順 1・2: `Fault`、ゲートは遮断のまま
///   - 手順 3: `Run`、ゲートが有効
/// - **Verifies**: SPEC-HW-016, SPEC-PROT-009
#[test]
fn hardware_trip_causes_fault_and_can_recover() {
    let (b, mut app) = running_app();
    b.trip();
    app.tick(0.01);
    assert_eq!(app.state(), InverterState::Fault);
    assert_stays_stopped(&b, &mut app);

    b.trip_input.set(false);
    app.tick(0.01);
    app.reset_fault();
    app.start(50.0);
    app.tick(0.01);
    assert_eq!(app.state(), InverterState::Run);
    assert!(b.gate.get());
}

/// IT-STM-03 運転中に周辺回路が故障したら、Application 層が FAULT で止まる
///
/// - **目的**: 電流を測れない、PWM やゲートを操作できないまま運転を続けないことを確認する。
/// - **技法**: エラー推測（運転中の故障）
/// - **前提**: Application 層に注入し、50 Hz の運転中
/// - **手順**:
///   1. 電流計測・PWM（U・V・W 相のそれぞれ）・ゲートの遮断のどれか 1 つを故障させ、更新割り込みの処理と `tick` を行う
///      （故障は電流を測れない＝過電流として Application 層に伝わるため、`tick` は `OC_TRIP_COUNT`（3）回行う）
///   2. PWM とゲートの故障では、故障が直ったことにして `reset_fault`・`start`・`tick`（`OC_TRIP_COUNT` 回）を行う
/// - **期待値**:
///   - 手順 1: `Fault` になり、HAL の実装はゲートを遮断する（遮断の操作ができないときは、線間電圧を 0 V にする）。PWM の故障では `tick` を待たずに遮断する
///   - 手順 2: 再び `Fault` になり、その間もゲートを有効にしない（運転を再開しない）
/// - **Verifies**: SPEC-HW-014, SPEC-HW-017
#[test]
fn hardware_failure_trips_app() {
    // 電流計測の故障
    let (b, mut app) = running_app();
    b.counts.set(None);
    tick_trip_count(&mut app);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(!b.gate.get());

    // PWM の故障（1 相だけでも止める）
    for phase in 0..3 {
        let (b, mut app) = running_app();
        b.pwm_broken[phase].set(true);
        app.io_mut().hal_mut().on_pwm_update();
        assert!(!b.gate.get(), "phase {phase}"); // 制御周期を待たずに遮断する
        tick_trip_count(&mut app);
        assert_eq!(app.state(), InverterState::Fault, "phase {phase}");
        b.pwm_broken[phase].set(false);
        assert_stays_stopped(&b, &mut app);
    }

    // ゲートを遮断できない故障
    let (b, mut app) = running_app();
    b.gate_low_broken.set(true);
    b.counts.set(Some([2848, 1648])); // 16 A: 過電流
    tick_trip_count(&mut app);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(is_zero_voltage(&b));
    b.gate_low_broken.set(false);
    b.counts.set(Some([2048; 2]));
    assert_stays_stopped(&b, &mut app);

    // ゲートを有効にできない故障
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    b.gate_high_broken.set(true);
    inv.set_pwm_voltage(10.0);
    assert!(!inv.gate_on());
    assert_eq!(inv.read_current_a(), f64::INFINITY);
    b.gate_high_broken.set(false);
    inv.set_pwm_voltage(10.0); // 故障が直っても、HAL の実装単独では再開しない
    assert!(!inv.gate_on() && !b.gate_was_high.get());
}

/// Application 層に HAL の実装を注入し、50 Hz に向けて 10 周期だけ運転する
fn running_app() -> (
    Board,
    InverterApp<InverterIo<FakeInverter<impl PhaseCurrentAdc>>>,
) {
    let b = board();
    let cfg = ControlConfig {
        v_per_hz: 4.0,
        max_voltage_v: 200.0,
        accel_rate_hz_s: 50.0,
        oc_threshold_a: 15.0,
    };
    let mut app = InverterApp::new(InverterIo::new(build(&b, CFG).unwrap()), cfg);
    app.start(50.0);
    for _ in 0..10 {
        app.tick(0.01);
        let freq_hz = app.freq_hz();
        app.io_mut().hal_mut().set_frequency(freq_hz);
        app.io_mut().hal_mut().on_pwm_update();
    }
    (b, app)
}

/// 過電流でトリップするのに要る回数（`OC_TRIP_COUNT`）だけ `tick` を行う
fn tick_trip_count<H: HalInverter>(app: &mut InverterApp<InverterIo<H>>) {
    for _ in 0..OC_TRIP_COUNT {
        app.tick(0.01);
    }
}

/// 異常リセットと運転指令をしても、ゲートが有効にならないことを確かめる
fn assert_stays_stopped<H: HalInverter>(b: &Board, app: &mut InverterApp<InverterIo<H>>) {
    b.gate_was_high.set(false);
    app.reset_fault();
    app.start(50.0);
    tick_trip_count(app);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(!b.gate_was_high.get());
}
