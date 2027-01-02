//! PWM と電流の計算（周辺回路に触らない純粋関数。C 言語版の `stm32_pwm_calc` と同じ式）

use inv_library::TWO_PI;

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
    let u = amplitude * libm::sinf(TWO_PI * phase_turns);
    let v = amplitude * libm::sinf(TWO_PI * (phase_turns - 1.0 / 3.0));
    let w = -u - v;
    let center = 0.5 - (u.max(v).max(w) + u.min(v).min(w)) / 2.0;
    [u, v, w].map(|x| (center + x).min(max_duty).max(1.0 - max_duty))
}

/// デューティ比から、モータの中性点に対する三相の電圧 \[V\]（キャリア周期の平均。和は 0）を計算する
///
/// Trace: SPEC-HW-018
pub fn phase_voltage(duty: [f32; 3], vdc_v: f32) -> [f32; 3] {
    let neutral = duty.iter().sum::<f32>() / 3.0;
    duty.map(|d| (d - neutral) * vdc_v)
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

/// デッドタイムを、STM32 のタイマの設定値（BDTR の DTG）に変換する
///
/// 設定できる刻みに合わないときは、指定より長い側に丸める。0 と、長すぎる値（1008 カウントを超える）は `None`。
///
/// * `timer_clock_hz` — タイマのクロック \[Hz\]
/// * `dead_time_ns` — デッドタイム \[ns\]
///
/// Trace: SPEC-HW-004
#[allow(clippy::cast_possible_truncation)]
pub const fn dead_time_code(timer_clock_hz: u32, dead_time_ns: u32) -> Option<u8> {
    let ticks = (timer_clock_hz as u64 * dead_time_ns as u64).div_ceil(1_000_000_000);
    let code = match ticks {
        1..=127 => ticks,                               // 0xxxxxxx: DTG × 1
        128..=254 => 0x80 | (ticks.div_ceil(2) - 64),   // 10xxxxxx: (64 + x) × 2
        255..=504 => 0xC0 | (ticks.div_ceil(8) - 32),   // 110xxxxx: (32 + x) × 8
        505..=1008 => 0xE0 | (ticks.div_ceil(16) - 32), // 111xxxxx: (32 + x) × 16
        _ => return None,
    };
    Some(code as u8)
}

#[cfg(test)]
mod tests {
    //! 計算のコンポーネントテスト（UT-STM-01〜03・15）

    use super::*;
    use std::f32::consts::TAU;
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

    /// UT-STM-15 デッドタイムは指定より短くならない
    ///
    /// - **目的**: 丸めでデッドタイムが短くなり、上下アームが同時にオンになることを防ぐ。
    /// - **技法**: 全数（設定できる 1〜1008 カウント）・境界値分析（0、1009 カウント）
    /// - **手順**:
    ///   1. 1 GHz（1 カウント = 1 ns）で 1〜1008 ns を変換し、設定値をカウントに戻す
    ///   2. 0 ns と 1009 ns を変換する
    ///   3. 170 MHz で 1000 ns を変換する
    /// - **期待値**:
    ///   - 手順 1: 指定以上で、指定より 16 カウント以上は長くならない
    ///   - 手順 2: `None`
    ///   - 手順 3: 0x95（170 カウント）
    /// - **Verifies**: SPEC-HW-004
    #[test]
    fn dead_time_is_never_shorter_than_requested() {
        for ns in 1..=1008_u32 {
            let code = u32::from(dead_time_code(1_000_000_000, ns).unwrap());
            let ticks = match code {
                0..=0x7F => code,
                0x80..=0xBF => (64 + (code & 0x3F)) * 2,
                0xC0..=0xDF => (32 + (code & 0x1F)) * 8,
                _ => (32 + (code & 0x1F)) * 16,
            };
            assert!((ns..ns + 16).contains(&ticks), "{ns} ns -> {ticks}");
        }
        assert_eq!(dead_time_code(1_000_000_000, 0), None);
        assert_eq!(dead_time_code(1_000_000_000, 1009), None);
        assert_eq!(dead_time_code(170_000_000, 1000), Some(0x95));
    }
}
