//! Middleware 層のコンポーネントテスト（性質ベース、UT-PBT-01〜06）
//!
//! 決まった値を確かめるテスト（UT-MW-01〜19）に加えて、どんな入力でも成り立つべき性質を、
//! `proptest` が作るランダムな入力で確かめる（1 つの性質につき 256 通り、実行のたびに違う値）。
//!
//! - パラメータの範囲は [`config`]、ランプの入力の範囲は [`targets`] と [`PERIOD_S`] に書く
//! - 失敗すると、同じ失敗を起こすできるだけ単純な入力まで縮めて表示し、その種を
//!   `component_properties.proptest-regressions` に保存する。このファイルをコミットすると、次回から必ず試される

use inv_middleware::{calc_voltage, is_overcurrent, ControlConfig, ControlVf};
use proptest::num::f64::{INFINITE, NEGATIVE, NORMAL, POSITIVE, SUBNORMAL, ZERO};
use proptest::prelude::*;
use proptest::test_runner::FileFailurePersistence;
use std::ops::Range;

/// 制御周期 \[s\] の範囲
const PERIOD_S: Range<f64> = 0.001..0.05;
/// 周波数の比較に許す丸め誤差 \[Hz\]（400 Hz 以下の 1 回の加減算の誤差より十分大きい）
const EPS_HZ: f64 = 1e-9;

/// 制御パラメータ（標準値を含む広めの範囲。どれも正の値）
fn config() -> impl Strategy<Value = ControlConfig> {
    (0.1..20.0, 1.0..1000.0, 10.0..500.0, 0.1..500.0).prop_map(
        |(v_per_hz, max_voltage_v, accel_rate_hz_s, oc_threshold_a)| ControlConfig {
            v_per_hz,
            max_voltage_v,
            accel_rate_hz_s,
            oc_threshold_a,
        },
    )
}

/// 目標周波数 \[Hz\] と、その目標で進める周期数の列（加速・減速・停止・途中での変更を混ぜる）
fn targets() -> impl Strategy<Value = Vec<(f64, usize)>> {
    let target = prop_oneof![4 => 0.0..=400.0, 1 => Just(0.0)];
    prop::collection::vec((target, 1_usize..60), 1..8)
}

/// NaN 以外のすべての `f64`（負の値・0・非正規化数・無限大を含む）
fn any_number() -> impl Strategy<Value = f64> {
    POSITIVE | NEGATIVE | NORMAL | SUBNORMAL | ZERO | INFINITE
}

proptest! {
    #![proptest_config(ProptestConfig {
        failure_persistence: Some(Box::new(FileFailurePersistence::WithSource("proptest-regressions"))),
        ..ProptestConfig::default()
    })]

    /// UT-PBT-01 ランプは目標を行き過ぎず、目標から遠ざからない
    ///
    /// - **目的**: 加速・減速の途中で目標が変わっても、周波数が目標を越えたり逆向きに動いたりしないことを確認する。
    /// - **技法**: 性質ベーステスト（不変条件）
    /// - **手順**:
    ///   1. ランダムなパラメータと周期で、目標を 1〜7 回変えながら `ramp_step` を繰り返す
    /// - **期待値**:
    ///   - どの周期でも、更新後の周波数は更新前の周波数と目標の間（両端を含む）にある
    ///   - 目標に一致した後は、目標が変わるまで動かない
    /// - **Verifies**: SPEC-VF-007, SPEC-VF-008
    #[test]
    fn ramp_stays_between_previous_frequency_and_target(
        cfg in config(), dt in PERIOD_S, targets in targets()
    ) {
        let mut vf = ControlVf::new(cfg);
        for (target, steps) in targets {
            vf.set_target(target);
            for _ in 0..steps {
                let before = vf.freq_hz();
                let after = vf.ramp_step(dt);
                prop_assert!(
                    before.min(target) <= after && after <= before.max(target),
                    "before={before} after={after} target={target}"
                );
            }
        }
    }

    /// UT-PBT-02 1 周期の変化量は accel_rate × dt で、目標の手前だけ残りの分になる
    ///
    /// - **目的**: 周波数を急変させないこと、加速と減速で同じ変化量になることを確認する。
    /// - **技法**: 性質ベーステスト（計算式との一致）
    /// - **手順**:
    ///   1. ランダムなパラメータと周期で、目標を 1〜7 回変えながら `ramp_step` を繰り返す
    /// - **期待値**:
    ///   - どの周期でも、変化量の大きさ = min(`accel_rate_hz_s` × `dt`, 目標までの残り)（誤差 1e-9 Hz 以内）
    /// - **Verifies**: SPEC-VF-005, SPEC-VF-006
    #[test]
    fn ramp_changes_by_accel_rate_times_dt(
        cfg in config(), dt in PERIOD_S, targets in targets()
    ) {
        let mut vf = ControlVf::new(cfg);
        for (target, steps) in targets {
            vf.set_target(target);
            for _ in 0..steps {
                let before = vf.freq_hz();
                let change = (vf.ramp_step(dt) - before).abs();
                let expected = (cfg.accel_rate_hz_s * dt).min((target - before).abs());
                prop_assert!(
                    (change - expected).abs() <= EPS_HZ,
                    "change={change} expected={expected}"
                );
            }
        }
    }

    /// UT-PBT-03 ランプは計算どおりの周期数で目標にちょうど到達する
    ///
    /// - **目的**: 丸め誤差が積み重なっても、目標の手前で止まり続けたり、目標の近くで振動したりしないことを確認する。
    /// - **技法**: 性質ベーステスト（到達性）
    /// - **手順**:
    ///   1. ランダムな周波数まで加速してから、別のランダムな目標に変える
    ///   2. それぞれ 距離 ÷ (`accel_rate_hz_s` × `dt`) を切り上げた数 ＋ 1 周期だけ進める
    /// - **期待値**:
    ///   - どちらも周波数が目標と完全に一致する
    /// - **Verifies**: SPEC-VF-007, SPEC-VF-008
    #[test]
    fn ramp_reaches_target_in_expected_steps(
        cfg in config(), dt in PERIOD_S, first in 0.0..=400.0, second in 0.0..=400.0
    ) {
        let mut vf = ControlVf::new(cfg);
        for target in [first, second] {
            let distance: f64 = target - vf.freq_hz();
            #[allow(clippy::cast_possible_truncation, clippy::cast_sign_loss)]
            let steps = (distance.abs() / (cfg.accel_rate_hz_s * dt)).ceil() as usize + 1;
            vf.set_target(target);
            for _ in 0..steps {
                vf.ramp_step(dt);
            }
            prop_assert_eq!(vf.freq_hz(), target);
        }
    }

    /// UT-PBT-04 電圧はどんな周波数でも 0 以上、上限以下に収まる
    ///
    /// - **目的**: 想定外の周波数（負の値・巨大な値・無限大）が来ても、範囲の外の電圧を指令しないことを確認する。
    /// - **技法**: 性質ベーステスト（不変条件）
    /// - **前提**: NaN は対象外（周波数はランプの計算結果で、NaN にならない）
    /// - **手順**:
    ///   1. ランダムなパラメータと、NaN 以外のすべての `f64` から選んだ周波数で `calc_voltage` を呼ぶ
    /// - **期待値**:
    ///   - 0 ≦ 電圧 ≦ `max_voltage_v`
    /// - **Verifies**: SPEC-VF-002, SPEC-VF-003
    #[test]
    fn voltage_is_always_within_limits(cfg in config(), freq in any_number()) {
        let v = calc_voltage(&cfg, freq);
        prop_assert!((0.0..=cfg.max_voltage_v).contains(&v), "v={v}");
    }

    /// UT-PBT-05 電圧は上限までは周波数に比例し、上限を超えると一定になる
    ///
    /// - **目的**: V/f 特性の折れ点が、どのパラメータでも 上限電圧 ÷ V/f 比 の周波数にあることを確認する。
    /// - **技法**: 性質ベーステスト（計算式との一致）
    /// - **手順**:
    ///   1. 折れ点の周波数の 0〜3 倍の周波数で `calc_voltage` を呼ぶ
    /// - **期待値**:
    ///   - 折れ点より下: 電圧 ÷ 周波数 = `v_per_hz`（相対誤差 1e-12 以内）
    ///   - 折れ点より上: 電圧 = `max_voltage_v`
    /// - **Verifies**: SPEC-VF-001, SPEC-VF-002
    #[test]
    fn voltage_follows_vf_curve(cfg in config(), ratio in 0.001..3.0) {
        let freq = ratio * cfg.max_voltage_v / cfg.v_per_hz;
        let v = calc_voltage(&cfg, freq);
        if ratio < 0.999_999 {
            prop_assert!((v / freq / cfg.v_per_hz - 1.0).abs() <= 1e-12, "v={v} freq={freq}");
        } else if ratio > 1.000_001 {
            prop_assert_eq!(v, cfg.max_voltage_v);
        }
    }

    /// UT-PBT-06 過電流の判定は電流の向きによらず、しきい値を境に切り替わる
    ///
    /// - **目的**: 正負どちらの電流でも同じ判定になり、しきい値ちょうどは正常、わずかでも超えれば過電流になることを確認する。
    /// - **技法**: 性質ベーステスト（対称性）・境界値分析（しきい値ちょうど / 隣の `f64`）
    /// - **手順**:
    ///   1. ランダムなしきい値と、NaN 以外のすべての `f64` から選んだ電流で `is_overcurrent` を呼ぶ
    ///   2. しきい値ちょうどの電流と、それより 1 段だけ大きい `f64` の電流で、正負とも呼ぶ
    /// - **期待値**:
    ///   - 手順 1: 電流の符号を変えても結果が同じで、|電流| > しきい値 と一致する
    ///   - 手順 2: しきい値ちょうどは `false`、1 段大きい電流は `true`
    /// - **Verifies**: SPEC-PROT-002
    #[test]
    fn overcurrent_is_symmetric_with_exact_threshold(cfg in config(), current in any_number()) {
        prop_assert_eq!(is_overcurrent(&cfg, current), current.abs() > cfg.oc_threshold_a);
        prop_assert_eq!(is_overcurrent(&cfg, current), is_overcurrent(&cfg, -current));
        for sign in [1.0, -1.0] {
            prop_assert!(!is_overcurrent(&cfg, sign * cfg.oc_threshold_a));
            prop_assert!(is_overcurrent(&cfg, sign * cfg.oc_threshold_a.next_up()));
        }
    }
}
