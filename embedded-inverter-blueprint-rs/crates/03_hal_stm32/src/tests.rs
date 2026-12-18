//! 実機の HALの単体テスト（UT-STM-04〜14）
//!
//! - 周辺回路は、`embedded-hal` のトレイトを実装した模擬（`FakePwm`・`FakePin`・`adc`）に差し替える。
//!   書き込んだ値はテストからも見えるよう、[`Board`] で共有する
//! - 共通の前提: キャリア 10 kHz、PWM の周期 8500 カウント、直流電圧 320 V、デューティ比の上限 0.95、
//!   電流の換算 0.02 A/カウント、0 A で 2048 カウント

use super::*;
use core::convert::Infallible;
use embedded_hal::{digital, pwm};
use inv_app::{ControlConfig, InverterApp, InverterState, OC_TRIP_COUNT};
use inv_middleware::inverter_io::InverterIo;
use std::cell::Cell;
use std::rc::Rc;

/// 模擬の故障
#[derive(Debug, Clone, Copy)]
struct Broken;

impl digital::Error for Broken {
    fn kind(&self) -> digital::ErrorKind {
        digital::ErrorKind::Other
    }
}

impl pwm::Error for Broken {
    fn kind(&self) -> pwm::ErrorKind {
        pwm::ErrorKind::Other
    }
}

/// 模擬の周辺回路の状態（HAL の実装とテストで共有する）
#[derive(Default)]
struct State {
    /// 各相の比較値 \[カウント\]
    duty: [Cell<u16>; 3],
    /// PWM の周期 \[カウント\]
    period: Cell<u16>,
    /// ゲートの許可端子が High か
    gate: Cell<bool>,
    /// 一度でもゲートが High になったか
    gate_was_high: Cell<bool>,
    /// U・V 相の AD 変換値（`None` なら計測の失敗）
    counts: Cell<Option<[u16; 2]>>,
    /// 各相の PWM の操作を失敗させる
    pwm_broken: [Cell<bool>; 3],
    /// ゲートを High にする操作を失敗させる
    gate_high_broken: Cell<bool>,
    /// ゲートを Low にする操作を失敗させる
    gate_low_broken: Cell<bool>,
    /// 外部の遮断信号が続いているか
    trip_input: Cell<bool>,
    /// ハードウェアの遮断の記録
    trip_latched: Cell<bool>,
}

impl State {
    /// 外部の遮断信号を入れる（ハードウェアがその場でゲートを遮断し、記録を残す）
    fn trip(&self) {
        self.trip_input.set(true);
        self.trip_latched.set(true);
        self.gate.set(false);
    }
}

type Board = Rc<State>;

/// 模擬の PWM チャネル（番号は相）
struct FakePwm(Board, usize);

impl pwm::ErrorType for FakePwm {
    type Error = Broken;
}

impl SetDutyCycle for FakePwm {
    fn max_duty_cycle(&self) -> u16 {
        self.0.period.get()
    }
    fn set_duty_cycle(&mut self, duty: u16) -> Result<(), Broken> {
        if self.0.pwm_broken[self.1].get() {
            return Err(Broken);
        }
        self.0.duty[self.1].set(duty);
        Ok(())
    }
}

/// 模擬のゲート許可端子
struct FakePin(Board);

impl digital::ErrorType for FakePin {
    type Error = Broken;
}

impl OutputPin for FakePin {
    fn set_low(&mut self) -> Result<(), Broken> {
        if self.0.gate_low_broken.get() {
            return Err(Broken);
        }
        self.0.gate.set(false);
        Ok(())
    }
    fn set_high(&mut self) -> Result<(), Broken> {
        if self.0.gate_high_broken.get() {
            return Err(Broken);
        }
        self.0.gate.set(true);
        self.0.gate_was_high.set(true);
        Ok(())
    }
}

/// 模擬のハードウェアの遮断の記録
struct FakeTrip(Board);

impl HardwareTrip for FakeTrip {
    fn is_tripped(&self) -> bool {
        self.0.trip_latched.get()
    }
    fn clear(&mut self) {
        self.0.trip_latched.set(self.0.trip_input.get());
    }
}

const CFG: Config = Config {
    carrier_hz: 10_000,
    vdc_v: 320.0,
    max_duty: 0.95,
    current_a_per_count: 0.02,
    current_offset_count: 2048.0,
};

/// 正常な周辺回路（電流 0 A。ゲートは直前まで有効だったことにする）
fn board() -> Board {
    let b = Board::default();
    b.period.set(8500);
    b.gate.set(true);
    b.counts.set(Some([2048; 2]));
    b
}

/// 模擬の周辺回路につないだ HAL の実装
type FakeInverter<A> = Stm32Inverter<FakePwm, FakePwm, FakePwm, FakePin, A, FakeTrip>;

/// 模擬の周辺回路で HAL の実装を組み立てる
fn build(b: &Board, cfg: Config) -> Result<FakeInverter<impl PhaseCurrentAdc>, InitError> {
    let ch = |i| FakePwm(b.clone(), i);
    let adc = {
        let b = b.clone();
        move || b.counts.get().ok_or(Broken)
    };
    let pwm = (ch(0), ch(1), ch(2));
    Stm32Inverter::new(pwm, FakePin(b.clone()), adc, FakeTrip(b.clone()), cfg)
}

/// U-V 間の電圧 \[V\]
fn line_uv(b: &Board) -> f64 {
    320.0 * (f64::from(b.duty[0].get()) - f64::from(b.duty[1].get())) / 8500.0
}

/// 三相の比較値がすべて等しいか（線間電圧 0 V）
fn is_zero_voltage(b: &Board) -> bool {
    b.duty[0] == b.duty[1] && b.duty[0] == b.duty[2]
}

/// UT-STM-04 最初の電圧指令まではゲートが遮断されている
///
/// - **目的**: 電源投入から運転指令までの間に、モータへ通電しないことを確認する。
/// - **技法**: 初期状態の確認
/// - **手順**:
///   1. 組み立てて、更新割り込みの処理を 1 回行う
///   2. 電圧を指令する
/// - **期待値**:
///   - 手順 1 では一度もゲートが有効にならず、三相のデューティ比は等しい
///   - 手順 2 でゲートが有効になる
/// - **Verifies**: SPEC-HW-009
#[test]
fn gate_stays_off_until_first_command() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.on_pwm_update();
    assert!(!b.gate.get() && !b.gate_was_high.get() && !inv.gate_on());
    assert!(is_zero_voltage(&b));
    inv.set_pwm_voltage(10.0);
    assert!(b.gate.get() && inv.gate_on());
}

/// UT-STM-05 指令した周波数で位相が進み、デューティ比が PWM に出る
///
/// - **目的**: 更新割り込みごとに位相が進み、電圧と周波数が指令と一致することを確認する。
/// - **技法**: 計算式との一致
/// - **手順**:
///   1. 200 V・50 Hz を指令し、0.1 秒分（1000 回）更新割り込みの処理を行う
/// - **期待値**:
///   - U-V 間の電圧が負から正に変わる回数が 5 回（50 Hz × 0.1 s）
///   - U-V 間の電圧の最大が 200√2 V（誤差 0.5 V 以内）
/// - **Verifies**: SPEC-HW-002
#[test]
fn pwm_update_advances_phase() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.set_pwm_voltage(200.0);
    inv.set_frequency(50.0);
    let uv: Vec<f64> = (0..1000)
        .map(|_| {
            inv.on_pwm_update();
            line_uv(&b)
        })
        .collect();
    let rising = uv.windows(2).filter(|w| w[0] < 0.0 && w[1] >= 0.0).count();
    let highest = uv.iter().copied().fold(0.0, f64::max);
    assert_eq!(rising, 5);
    assert!((highest - 200.0 * 2.0_f64.sqrt()).abs() < 0.5, "{highest}");
}

/// UT-STM-06 周波数を渡さなければ 0 V のまま
///
/// - **目的**: `set_frequency` の呼び忘れで、モータに直流を流し続けないことを確認する。
/// - **技法**: エラー推測（呼び忘れ）
/// - **手順**:
///   1. 200 V だけを指令して、更新割り込みの処理を 10 回行う
///   2. 50 Hz を渡して、更新割り込みの処理を 1 回行う
/// - **期待値**:
///   - 手順 1 では三相のデューティ比が等しい（線間電圧 0 V）
///   - 手順 2 では三相のデューティ比が異なる
/// - **Verifies**: SPEC-HW-012
#[test]
fn outputs_zero_voltage_without_frequency() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.set_pwm_voltage(200.0);
    for _ in 0..10 {
        inv.on_pwm_update();
        assert!(is_zero_voltage(&b));
    }
    inv.set_frequency(50.0);
    inv.on_pwm_update();
    assert!(!is_zero_voltage(&b));
}

/// UT-STM-07 ゲート遮断はその場で効き、次の指令まで続く
///
/// - **目的**: 遮断の指示から出力停止までに、割り込みや次の制御周期を待たないことを確認する。
/// - **技法**: 状態遷移テスト（有効 → 遮断 → 有効）
/// - **手順**:
///   1. 200 V・50 Hz で 100 回更新してから、ゲートを遮断する
///   2. 更新割り込みの処理を行う
///   3. もう一度 200 V・50 Hz を指令し、更新割り込みの処理を行う
/// - **期待値**:
///   - 手順 1 の直後にゲートが遮断され、三相のデューティ比が等しい
///   - 手順 2 の後も遮断のまま
///   - 手順 3 でゲートが有効になり、位相 0 から出力を始める
/// - **Verifies**: SPEC-HW-008
#[test]
fn gate_shutdown_is_immediate_and_held() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.set_pwm_voltage(200.0);
    inv.set_frequency(50.0);
    inv.on_pwm_update();
    let at_zero = b.duty.clone();
    for _ in 0..99 {
        inv.on_pwm_update();
    }
    assert_ne!(b.duty, at_zero);

    inv.gate_shutdown();
    assert!(!b.gate.get() && is_zero_voltage(&b));
    inv.on_pwm_update();
    assert!(!b.gate.get() && is_zero_voltage(&b));

    inv.set_pwm_voltage(200.0);
    inv.set_frequency(50.0);
    inv.on_pwm_update();
    assert!(b.gate.get());
    assert_eq!(b.duty, at_zero);
}

/// UT-STM-08 ADC の値を電流に換算する
///
/// - **目的**: オフセットと係数、符号が正しく、計算で求める W 相も対象になることを確認する。
/// - **技法**: 同値分割（最大の相が U / V / W、0 A）
/// - **手順**:
///   1. (U, V) = (0, 0)、(12, -6)、(3, -14)、(8, 8) A にあたる ADC 値を設定し、電流を読む
/// - **期待値**:
///   - 0、12、-14、-16 A（誤差 0.001 A 以内）
/// - **Verifies**: SPEC-HW-007
#[test]
fn read_current_converts_adc_counts() {
    let b = board();
    let inv = build(&b, CFG).unwrap();
    for (counts, expected) in [
        ([2048, 2048], 0.0),
        ([2648, 1748], 12.0),
        ([2198, 1348], -14.0),
        ([2448, 2448], -16.0),
    ] {
        b.counts.set(Some(counts));
        assert!((inv.read_current_a() - expected).abs() < 0.001);
    }
}

/// UT-STM-09 異常な指令では 0 V になる
///
/// - **目的**: 計算の誤りで NaN などが来ても、意図しない電圧を出さないことを確認する。
/// - **技法**: 同値分割・境界値分析（周波数の上限 = キャリアの半分）
/// - **手順**:
///   1. 200 V・50 Hz で 30 回更新してから、異常な電圧または周波数を指令して 1 回更新する
///   2. 200 V・5000 Hz（上限ちょうど）を指令して 1 回更新する
/// - **期待値**:
///   - 手順 1: 三相のデューティ比が等しい（線間電圧 0 V）
///   - 手順 2: 三相のデューティ比が異なる（指令として受け付ける）
/// - **Verifies**: SPEC-HW-011
#[test]
fn invalid_command_outputs_zero_voltage() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    for (voltage, freq) in [
        (f64::NAN, 50.0),
        (-1.0, 50.0),
        (f64::INFINITY, 50.0),
        (f64::MAX, 50.0), // f32 に変換すると無限大になる
        (200.0, f64::NAN),
        (200.0, f64::INFINITY),
        (200.0, -1.0),
        (200.0, 5000.1),
    ] {
        inv.set_pwm_voltage(200.0);
        inv.set_frequency(50.0);
        for _ in 0..30 {
            inv.on_pwm_update();
        }
        assert!(!is_zero_voltage(&b));
        inv.set_pwm_voltage(voltage);
        inv.set_frequency(freq);
        inv.on_pwm_update();
        assert!(is_zero_voltage(&b), "{voltage} V, {freq} Hz");
    }
    inv.set_pwm_voltage(200.0);
    inv.set_frequency(5000.0);
    inv.on_pwm_update();
    assert!(!is_zero_voltage(&b));
}

/// UT-STM-10 組み立てに失敗したら、ゲートは遮断のまま
///
/// - **目的**: 誤った設定や、電流を測れない状態のまま運転を始めないことを確認する。
/// - **技法**: 同値分割（項目ごとに範囲外の値を 1 つずつ）・エラー推測（周辺回路の故障）
/// - **前提**: 直前までゲートが有効だった状態から始める
/// - **手順**:
///   1. 標準の設定から 1 項目だけを範囲外の値に変えて組み立てる
///   2. PWM の周期が 99 カウント、電流計測の失敗、PWM の故障のそれぞれで組み立てる
/// - **期待値**:
///   - すべて対応する `InitError` を返し、ゲートは遮断のまま
/// - **Verifies**: SPEC-HW-013
#[test]
fn init_failure_keeps_gate_off() {
    let bad = [
        Config {
            carrier_hz: 1999,
            ..CFG
        },
        Config { vdc_v: 0.0, ..CFG },
        Config {
            vdc_v: f32::NAN,
            ..CFG
        },
        Config {
            vdc_v: f32::INFINITY,
            ..CFG
        },
        Config {
            max_duty: 0.5,
            ..CFG
        },
        Config {
            max_duty: 1.01,
            ..CFG
        },
        Config {
            current_a_per_count: 0.0,
            ..CFG
        },
        Config {
            current_a_per_count: f32::NAN,
            ..CFG
        },
        Config {
            current_offset_count: -1.0,
            ..CFG
        },
        Config {
            current_offset_count: 4096.0,
            ..CFG
        },
    ];
    for cfg in bad {
        let b = board();
        assert_eq!(
            build(&b, cfg).err(),
            Some(InitError::InvalidConfig),
            "{cfg:?}"
        );
        assert!(!b.gate.get() && !b.gate_was_high.get());
    }
    type Break = fn(&State);
    let faults: [(Break, InitError); 3] = [
        (|b| b.period.set(99), InitError::PwmResolution),
        (|b| b.counts.set(None), InitError::CurrentAdc),
        (|b| b.pwm_broken[0].set(true), InitError::Output),
    ];
    for (break_it, expected) in faults {
        let b = board();
        break_it(&b);
        assert_eq!(build(&b, CFG).err(), Some(expected));
        assert!(!b.gate.get() && !b.gate_was_high.get());
    }
}

/// UT-STM-11 運転中に周辺回路が故障したら、Application 層が FAULT で止まる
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

/// UT-STM-12 Application 層と組み合わせて、運転・過電流トリップ・遮断ができる
///
/// - **目的**: Application 層を変えずに実機の HAL を差し込め、過電流のときに出力段が止まることを確認する。
/// - **技法**: 結合テスト（Application 層 ＋ 実機の HAL ＋ 模擬の周辺回路）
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

/// UT-STM-13 ハードウェアが遮断したら、電圧の指令ではゲートを有効に戻さない
///
/// - **目的**: 遮断の直後に来た電圧の指令が、ハードウェアの遮断を打ち消さないことを確認する。
/// - **技法**: エラー推測（遮断と指令の競合）
/// - **手順**:
///   1. 運転中に遮断信号を入れ、電圧を指令する
///   2. ゲートの遮断を指示してから、電圧を指令する
///   3. 遮断信号が続いたまま記録を 2 回読み、電圧を指令する
///   4. 遮断信号を戻して記録を 2 回読み、電圧を指令する
/// - **期待値**:
///   - 手順 1〜3: ゲートは遮断のまま。手順 3 で読んだ記録は 2 回とも遮断あり
///   - 手順 4: 記録は 1 回目だけ遮断あり。指令でゲートが有効になる
/// - **Verifies**: SPEC-HW-016
#[test]
fn command_does_not_override_hardware_trip() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.set_pwm_voltage(10.0);
    b.trip();
    inv.set_pwm_voltage(20.0);
    assert!(!b.gate.get());

    inv.gate_shutdown();
    inv.set_pwm_voltage(20.0);
    assert!(!b.gate.get() && !inv.gate_on());

    assert!(inv.poll_hw_trip() && inv.poll_hw_trip());
    inv.set_pwm_voltage(20.0);
    assert!(!b.gate.get());

    b.trip_input.set(false);
    assert!(inv.poll_hw_trip());
    assert!(!inv.poll_hw_trip());
    inv.set_pwm_voltage(20.0);
    assert!(b.gate.get() && inv.gate_on());
}

/// UT-STM-14 ハードウェアの遮断で Application 層が Fault になり、原因がなくなれば復帰できる
///
/// - **目的**: 電流の計測値が正常でも、遮断が Application 層に伝わって止まり、直れば運転し直せることを確認する。
/// - **技法**: 結合テスト（Application 層 ＋ 実機の HAL ＋ 模擬の周辺回路）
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

/// 異常リセットと運転指令をしても、ゲートが有効にならないことを確かめる
/// 過電流でトリップするのに要る回数（`OC_TRIP_COUNT`）だけ `tick` を行う
fn tick_trip_count<H: HalInverter>(app: &mut InverterApp<InverterIo<H>>) {
    for _ in 0..OC_TRIP_COUNT {
        app.tick(0.01);
    }
}

fn assert_stays_stopped<H: HalInverter>(b: &Board, app: &mut InverterApp<InverterIo<H>>) {
    b.gate_was_high.set(false);
    app.reset_fault();
    app.start(50.0);
    tick_trip_count(app);
    assert_eq!(app.state(), InverterState::Fault);
    assert!(!b.gate_was_high.get());
}

/// 失敗しないクロージャも電流計測として使えること（型の確認だけ）
const _: fn() = || {
    fn accepts<A: PhaseCurrentAdc<Error = Infallible>>(_: A) {}
    accepts(|| Ok([0; 2]));
};
