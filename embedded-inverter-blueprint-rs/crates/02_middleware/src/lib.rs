//! # inv_middleware — \[ミドルウェア層\] V/f 一定制御・加減速ランプ・過電流保護
//!
//! 他層に一切依存しない純粋ロジック（`#![no_std]`・外部依存ゼロ）。
//! 浮動小数点の絶対値も `core` の範囲で自前実装している（`f64::abs` は `std` 側のため）。
#![cfg_attr(not(test), no_std)]

/// V/f 制御パラメータ
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ControlConfig {
    /// V/f 比 \[V/Hz\]
    pub v_per_hz: f64,
    /// 出力電圧上限 \[V\]
    pub max_voltage_v: f64,
    /// 加減速レート \[Hz/s\]（加速・減速共通）
    pub accel_rate_hz_s: f64,
    /// 過電流しきい値 \[A\]（絶対値で判定）
    pub oc_threshold_a: f64,
}

/// V/f 制御器（加減速ランプの状態を持つ）
#[derive(Debug, Clone, PartialEq)]
pub struct ControlVf {
    cfg: ControlConfig,
    freq_hz: f64,
    target_hz: f64,
}

impl ControlVf {
    /// 制御器を生成する（周波数・目標とも 0 Hz）
    pub const fn new(cfg: ControlConfig) -> Self {
        Self {
            cfg,
            freq_hz: 0.0,
            target_hz: 0.0,
        }
    }

    /// 制御パラメータ
    pub const fn config(&self) -> &ControlConfig {
        &self.cfg
    }

    /// 周波数・目標を 0 Hz に戻す（パラメータは保持）
    pub fn reset(&mut self) {
        self.freq_hz = 0.0;
        self.target_hz = 0.0;
    }

    /// 目標周波数 \[Hz\] を設定する
    pub fn set_target(&mut self, target_hz: f64) {
        self.target_hz = target_hz;
    }

    /// 目標周波数 \[Hz\]
    pub const fn target_hz(&self) -> f64 {
        self.target_hz
    }

    /// 現在の出力周波数 \[Hz\]
    pub const fn freq_hz(&self) -> f64 {
        self.freq_hz
    }

    /// 加減速ランプを 1 周期進め、更新後の出力周波数 \[Hz\] を返す
    ///
    /// 周波数を目標に向けて `accel_rate_hz_s * dt_s` だけ近づける（行き過ぎない）。
    pub fn ramp_step(&mut self, dt_s: f64) -> f64 {
        let step = self.cfg.accel_rate_hz_s * dt_s;
        if self.freq_hz < self.target_hz {
            self.freq_hz += step;
            if self.freq_hz > self.target_hz {
                self.freq_hz = self.target_hz;
            }
        } else if self.freq_hz > self.target_hz {
            self.freq_hz -= step;
            if self.freq_hz < self.target_hz {
                self.freq_hz = self.target_hz;
            }
        }
        self.freq_hz
    }
}

/// V/f 一定制御による出力電圧 \[V\]
///
/// `V = v_per_hz * freq_hz` を `[0, max_voltage_v]` にクリップする。
pub fn calc_voltage(cfg: &ControlConfig, freq_hz: f64) -> f64 {
    let v = cfg.v_per_hz * freq_hz;
    if v > cfg.max_voltage_v {
        cfg.max_voltage_v
    } else if v < 0.0 {
        0.0
    } else {
        v
    }
}

/// 過電流判定（正負の絶対値判定）: `|current_a| > oc_threshold_a` なら `true`
pub fn is_overcurrent(cfg: &ControlConfig, current_a: f64) -> bool {
    abs(current_a) > cfg.oc_threshold_a
}

/// 絶対値（`no_std` 対応の自前実装）
const fn abs(x: f64) -> f64 {
    if x < 0.0 {
        -x
    } else {
        x
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const DT: f64 = 0.01;

    fn cfg() -> ControlConfig {
        ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        }
    }

    fn assert_close(actual: f64, expected: f64) {
        assert!(
            (actual - expected).abs() < 1e-9,
            "expected {expected}, got {actual}"
        );
    }

    // ---- 初期化・リセット ----
    #[test]
    fn new_starts_at_zero() {
        let vf = ControlVf::new(cfg());
        assert_close(vf.freq_hz(), 0.0);
        assert_close(vf.target_hz(), 0.0);
        assert_eq!(vf.config(), &cfg());
    }

    #[test]
    fn reset_clears_frequency_and_target_but_keeps_config() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(50.0);
        vf.ramp_step(DT);
        vf.reset();
        assert_close(vf.freq_hz(), 0.0);
        assert_close(vf.target_hz(), 0.0);
        assert_close(vf.config().v_per_hz, 4.0);
    }

    // ---- ランプ上昇 ----
    #[test]
    fn ramp_up_increases_by_accel_rate_times_dt() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(50.0);
        assert_close(vf.ramp_step(DT), 0.5);
        assert_close(vf.ramp_step(DT), 1.0);
    }

    #[test]
    fn ramp_up_does_not_overshoot_target() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(0.3);
        assert_close(vf.ramp_step(DT), 0.3);
    }

    #[test]
    fn ramp_up_reaches_target_after_one_second() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(50.0);
        for _ in 0..120 {
            vf.ramp_step(DT);
        }
        assert_close(vf.freq_hz(), 50.0);
    }

    // ---- ランプ下降 ----
    #[test]
    fn ramp_down_decreases_by_accel_rate_times_dt() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(10.0);
        for _ in 0..20 {
            vf.ramp_step(DT);
        }
        vf.set_target(0.0);
        assert_close(vf.ramp_step(DT), 9.5);
    }

    #[test]
    fn ramp_down_does_not_undershoot_target() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(0.2);
        vf.ramp_step(DT);
        vf.set_target(0.0);
        assert_close(vf.ramp_step(DT), 0.0);
    }

    #[test]
    fn ramp_holds_when_at_target() {
        let mut vf = ControlVf::new(cfg());
        assert_close(vf.ramp_step(DT), 0.0);
    }

    // ---- V/f 一定制御・電圧クリップ ----
    #[test]
    fn voltage_is_proportional_to_frequency() {
        assert_close(calc_voltage(&cfg(), 25.0), 100.0);
    }

    #[test]
    fn voltage_is_clipped_at_max() {
        assert_close(calc_voltage(&cfg(), 50.0), 200.0);
        assert_close(calc_voltage(&cfg(), 80.0), 200.0);
    }

    #[test]
    fn voltage_is_clipped_at_zero_for_negative_frequency() {
        assert_close(calc_voltage(&cfg(), -10.0), 0.0);
    }

    // ---- 過電流判定（正負の絶対値） ----
    #[test]
    fn overcurrent_positive() {
        assert!(is_overcurrent(&cfg(), 15.1));
    }

    #[test]
    fn overcurrent_negative() {
        assert!(is_overcurrent(&cfg(), -15.1));
    }

    #[test]
    fn no_overcurrent_within_threshold() {
        assert!(!is_overcurrent(&cfg(), 14.9));
        assert!(!is_overcurrent(&cfg(), -14.9));
        assert!(!is_overcurrent(&cfg(), 15.0)); // しきい値ちょうどは正常
        assert!(!is_overcurrent(&cfg(), -15.0));
    }
}
