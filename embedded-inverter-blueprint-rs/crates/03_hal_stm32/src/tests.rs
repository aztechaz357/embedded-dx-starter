//! 実機の HAL のコンポーネントテスト（UT-STM-04〜10・13・16・18）
//!
//! - 周辺回路は模擬（[`fake_board`]）に差し替える
//! - Application 層と組み合わせるテストは `tests/integration_app.rs`（IT-STM-01〜03）にある

use super::*;
use core::convert::Infallible;
use fake_board::*;

#[path = "../tests/support/fake_board.rs"]
mod fake_board;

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

/// UT-STM-16 PWM やゲートの操作に失敗したら、その場で遮断し、有効に戻さない
///
/// - **目的**: 更新割り込みの中や電圧の指令で見つけた故障で、Application 層の判定を待たずに止まることを確認する。
/// - **技法**: エラー推測（1 か所ずつの故障）
/// - **手順**:
///   1. 運転中に U・V・W 相のどれか 1 つを書けなくして、更新割り込みの処理を 1 回行う
///   2. 故障が直ったことにして、電圧を指令する
///   3. 停止中にゲートを有効にする操作を失敗させ、電圧を指令する。直ったことにして、もう一度指令する
///   4. 運転中にゲートを遮断する操作を失敗させ、遮断を指示する
/// - **期待値**:
///   - 手順 1: ゲートが遮断される。電流の計測値は無限大（Application 層が過電流と判定する値）
///   - 手順 2・3: ゲートは遮断のまま
///   - 手順 4: 線間電圧が 0 V になり、電流の計測値は無限大
/// - **Verifies**: SPEC-HW-017
#[test]
fn output_failure_shuts_down_and_stays_off() {
    for phase in 0..3 {
        let b = board();
        let mut inv = build(&b, CFG).unwrap();
        inv.set_pwm_voltage(100.0);
        inv.set_frequency(50.0);
        assert!(b.gate.get(), "phase {phase}");
        b.pwm_broken[phase].set(true);
        inv.on_pwm_update();
        assert!(!b.gate.get() && !inv.gate_on(), "phase {phase}");
        assert!(inv.read_current_a().is_infinite(), "phase {phase}");
        b.pwm_broken[phase].set(false);
        inv.set_pwm_voltage(100.0);
        assert!(!b.gate.get() && !inv.gate_on(), "phase {phase}");
    }

    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    b.gate_high_broken.set(true);
    inv.set_pwm_voltage(100.0);
    assert!(!b.gate.get() && !inv.gate_on());
    b.gate_high_broken.set(false);
    inv.set_pwm_voltage(100.0);
    assert!(!b.gate.get() && !inv.gate_on());

    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    inv.set_pwm_voltage(100.0);
    inv.set_frequency(50.0);
    for _ in 0..10 {
        inv.on_pwm_update();
    }
    assert!(!is_zero_voltage(&b));
    b.gate_low_broken.set(true);
    inv.gate_shutdown();
    assert!(is_zero_voltage(&b) && inv.read_current_a().is_infinite());
}

/// UT-STM-18 今の値をまとめて読んでも、計測と保護に影響しない
///
/// - **目的**: 観測用の値が実際の出力と合い、読むことで AD 変換値を読み直さないことを確認する。
/// - **技法**: 状態遷移テスト（起動直後・運転・ハードウェアの遮断・計測の失敗）
/// - **手順**:
///   1. 組み立てた直後に読む
///   2. 200 V・50 Hz で 30 回更新し、U 相 3 A・V 相 -5 A の電流を読んでから、ADC を失敗させて値を読む
///   3. ハードウェアの遮断を起こして読む
///   4. 計測が失敗する状態で電流を読んでから、値を読む
/// - **期待値**:
///   - 手順 1: ゲートは遮断、電流・電圧・位相は 0、デューティ比は 0.5
///   - 手順 2: 電流は 3・-5・2 A（ADC を読み直さない）。デューティ比は PWM に書いた値、電圧の和は 0 で、U-V 間の電圧はデューティ比の差 × 320 V。位相は 30 × 50 / 10000 回転
///   - 手順 3: ゲートは遮断、電圧は 0
///   - 手順 4: 電流の大きさは三相とも無限大
/// - **Verifies**: SPEC-HW-018
#[test]
fn measure_does_not_disturb_protection() {
    let b = board();
    let mut inv = build(&b, CFG).unwrap();
    let first = Measure {
        duty: [0.5; 3],
        ..Measure::default()
    };
    assert_eq!(inv.measure(), first);

    inv.set_pwm_voltage(200.0);
    inv.set_frequency(50.0);
    for _ in 0..30 {
        inv.on_pwm_update();
    }
    b.counts.set(Some([2048 + 150, 2048 - 250]));
    inv.read_current_a();
    b.counts.set(None);
    let m = inv.measure();
    let near = |a: f32, b: f32, tolerance: f32| assert!((a - b).abs() < tolerance, "{a} {b}");
    assert!(m.gate_on);
    for (i, expected) in [3.0, -5.0, 2.0].into_iter().enumerate() {
        near(m.current_a[i], expected, 1e-4);
        near(m.duty[i], f32::from(b.duty[i].get()) / 8500.0, 1e-4);
    }
    assert!((m.duty[0] - m.duty[1]).abs() > 0.1);
    near(m.voltage_v.iter().sum(), 0.0, 1e-3);
    near(
        m.voltage_v[0] - m.voltage_v[1],
        (m.duty[0] - m.duty[1]) * 320.0,
        1e-3,
    );
    near(m.phase_rad, 0.15 * TWO_PI, 1e-4);

    b.trip();
    let m = inv.measure();
    assert!(!m.gate_on);
    assert!(m.voltage_v.iter().all(|v| v.abs() < 1e-6));

    assert!(inv.read_current_a().is_infinite());
    assert!(inv.measure().current_a.iter().all(|i| i.is_infinite()));
}

/// 失敗しないクロージャも電流計測として使えること（型の確認だけ）
const _: fn() = || {
    fn accepts<A: PhaseCurrentAdc<Error = Infallible>>(_: A) {}
    accepts(|| Ok([0; 2]));
};
