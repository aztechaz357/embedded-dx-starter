//! PWM と電流の計算（周辺回路に触らない純粋関数。C 言語版の `stm32_pwm_calc` と同じ式）

use core::f32::consts::TAU;

/// 線間電圧の実効値 → 相電圧の振幅（√2 / √3）
const LINE_RMS_TO_PHASE_PEAK: f32 = 0.816_496_6;

/// 三相（U・V・W）のデューティ比（上アームのオン比率）を計算する
///
/// 各相の正弦波に、三相の最大値と最小値の中点を打ち消す零相電圧を加える。線間電圧は変わらず、
/// 直流電圧を使い切れる（線間の振幅 = 直流電圧まで正弦波を出せる）。
///
/// * `voltage_v` — 線間電圧の実効値 \[V\]
/// * `vdc_v` — 直流電圧 \[V\]（正の値）
/// * `phase_turns` — U 相の位相 \[回転\]（1.0 で 1 周期）
/// * `max_duty` — デューティ比の上限（下限は `1 - max_duty`）
///
/// Trace: SPEC-HW-002, SPEC-HW-005
pub fn duty(voltage_v: f32, vdc_v: f32, phase_turns: f32, max_duty: f32) -> [f32; 3] {
    let amplitude = voltage_v * LINE_RMS_TO_PHASE_PEAK / vdc_v;
    let u = amplitude * libm::sinf(TAU * phase_turns);
    let v = amplitude * libm::sinf(TAU * (phase_turns - 1.0 / 3.0));
    let w = -u - v;
    let center = 0.5 - (u.max(v).max(w) + u.min(v).min(w)) / 2.0;
    [u, v, w].map(|x| (center + x).min(max_duty).max(1.0 - max_duty))
}

/// 二相の電流から、三相のうち絶対値が最大の相の電流 \[A\]（符号付き）を返す
///
/// W 相は三相の和が 0 であることから求める。三相が平衡していれば、どの瞬間に測っても
/// 戻り値の絶対値は振幅の 86.6% 以上になる（1 相だけを見ると 0 A の瞬間がある）。
///
/// Trace: SPEC-HW-007
pub fn peak_current(iu_a: f32, iv_a: f32) -> f32 {
    let mut peak = iu_a;
    for i in [iv_a, -iu_a - iv_a] {
        if libm::fabsf(i) > libm::fabsf(peak) {
            peak = i;
        }
    }
    peak
}

#[cfg(test)]
mod tests {
    //! 計算の単体テスト（UT-STM-01〜03）

    use super::*;
    use std::f64::consts::{PI, SQRT_2};

    /// UT-STM-01 線間電圧の実効値と相順が指令どおりになる
    ///
    /// - **目的**: 電圧指令（線間の実効値）が、デューティ比の差として正しい大きさ・順番で出ることを確認する。
    /// - **技法**: 計算式との一致（1 周期を 360 等分）
    /// - **手順**:
    ///   1. 直流 300 V、指令 200 V で、位相を 1 度ずつ変えてデューティ比を計算する
    /// - **期待値**:
    ///   - U-V・V-W・W-U 間の電圧の実効値 = 200 V（誤差 0.1 V 以内）
    ///   - U-V 間の電圧 = 200√2 × sin(位相 + 30°)、V-W 間はその 120° 遅れ（誤差 0.1 V 以内）
    /// - **Verifies**: SPEC-HW-002
    #[test]
    fn duty_makes_commanded_line_voltage() {
        let mut sum = [0.0_f64; 3];
        for deg in 0..360_u16 {
            let d = duty(200.0, 300.0, f32::from(deg) / 360.0, 1.0).map(f64::from);
            let line = [d[0] - d[1], d[1] - d[2], d[2] - d[0]].map(|x| 300.0 * x);
            let expected =
                |shift: f64| 200.0 * SQRT_2 * ((f64::from(deg) + shift) * PI / 180.0).sin();
            assert!((line[0] - expected(30.0)).abs() < 0.1, "{deg}");
            assert!((line[1] - expected(-90.0)).abs() < 0.1, "{deg}");
            for (s, x) in sum.iter_mut().zip(line) {
                *s += x * x;
            }
        }
        for s in sum {
            assert!(((s / 360.0).sqrt() - 200.0).abs() < 0.1);
        }
    }

    /// UT-STM-02 デューティ比は上限・下限を超えない
    ///
    /// - **目的**: 直流電圧で出せない大きな電圧を指令しても、上アームの駆動電源を充電する時間が残ることを確認する。
    /// - **技法**: 境界値分析（上限と下限に張り付く入力）
    /// - **手順**:
    ///   1. 直流 300 V、上限 0.95、指令 1000 V で、位相を 1 度ずつ変えてデューティ比を計算する
    /// - **期待値**:
    ///   - 全相が 0.05 以上 0.95 以下で、上限と下限の両方に達する
    /// - **Verifies**: SPEC-HW-005
    #[test]
    fn duty_is_limited() {
        let all: Vec<f32> = (0..360_u16)
            .flat_map(|deg| duty(1000.0, 300.0, f32::from(deg) / 360.0, 0.95))
            .collect();
        let lowest = all.iter().copied().fold(1.0, f32::min);
        let highest = all.iter().copied().fold(0.0, f32::max);
        assert!((lowest - 0.05).abs() < 1e-6, "{lowest}");
        assert!((highest - 0.95).abs() < 1e-6, "{highest}");
    }

    /// UT-STM-03 どの瞬間に測っても、電流の計測値は振幅の 86.6% 以上になる
    ///
    /// - **目的**: 交流の 0 A の瞬間に当たって過電流を見落とさないことを確認する。
    /// - **技法**: 計算式との一致（1 周期を 360 等分）
    /// - **手順**:
    ///   1. 振幅 10 A の三相電流の U・V 相を、位相を 1 度ずつ変えて渡す
    /// - **期待値**:
    ///   - 絶対値が 8.66 A 以上で、三相の絶対値の最大と一致する（誤差 0.001 A 以内）
    ///   - 符号も含めて、三相のどれかと一致する
    /// - **Verifies**: SPEC-HW-007
    #[test]
    fn peak_current_covers_all_phases() {
        for deg in 0..360_u16 {
            let rad = f32::from(deg) * TAU / 360.0;
            let i = [0.0, -TAU / 3.0, TAU / 3.0].map(|shift| 10.0 * (rad + shift).sin());
            let peak = peak_current(i[0], i[1]);
            let largest = i.iter().fold(0.0_f32, |m, x| m.max(x.abs()));
            assert!((peak.abs() - largest).abs() < 0.001, "{deg}");
            assert!(i.iter().any(|x| (x - peak).abs() < 0.001), "{deg}");
            assert!(peak.abs() > 8.66 - 0.001, "{deg}");
        }
    }
}
