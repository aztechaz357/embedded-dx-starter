//! # inv_middleware — \[Middleware 層\] V/f 一定制御・加減速ランプ・過電流保護（連続 N 回の判定器 [`OcFilter`]）・ベクトル制御（[`vector`]）・インバータの入出力（[`inverter_io`]）
//!
//! HAL 層（`inv_hal`）を使うのは [`inverter_io`] だけで、制御の計算は入力から出力を求めるだけの純粋ロジックにする。
//! 共通の数学関数は [`inv_library`] を使う（`#![no_std]`）。
//!
//! Trace: SPEC-ARCH-003（`no_std`）
#![cfg_attr(not(test), no_std)]

pub mod inverter_io;
pub mod param;
pub mod vector;

use inv_library::abs_f64;
use param::{to_count, ParamError, ParamRange};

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

/// V/f 比を変えてよい範囲 \[V/Hz\]
const V_PER_HZ_RANGE: ParamRange = ParamRange::any_time(0.5, 8.0);
/// 加減速レートを変えてよい範囲 \[Hz/s\]
const ACCEL_RATE_RANGE: ParamRange = ParamRange::any_time(1.0, 200.0);
/// 出力電圧上限の最小 \[V\]（最大は、起動したときの値）
const MIN_MAX_VOLTAGE_V: f64 = 10.0;
/// 過電流しきい値の最小 \[A\]（最大は、起動したときの値）
const MIN_OC_THRESHOLD_A: f64 = 1.0;

/// 動作中に変えられる [`ControlConfig`] の値
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum VfParam {
    /// [`ControlConfig::v_per_hz`]
    VPerHz,
    /// [`ControlConfig::accel_rate_hz_s`]
    AccelRate,
    /// [`ControlConfig::max_voltage_v`]
    MaxVoltage,
    /// [`ControlConfig::oc_threshold_a`]
    OcThreshold,
}

impl ControlConfig {
    /// 今の値を返す
    ///
    /// Trace: SPEC-PARAM-001
    pub const fn param(&self, id: VfParam) -> f64 {
        match id {
            VfParam::VPerHz => self.v_per_hz,
            VfParam::AccelRate => self.accel_rate_hz_s,
            VfParam::MaxVoltage => self.max_voltage_v,
            VfParam::OcThreshold => self.oc_threshold_a,
        }
    }

    /// 起動したときの値が `self` のとき、変えてよい範囲と条件を返す
    ///
    /// 出力電圧上限と過電流しきい値は `Stop` のときだけ変えられ、最大は起動したときの値とする（安全な側にだけ変えられる）。
    ///
    /// Trace: SPEC-PARAM-002, SPEC-PARAM-003
    pub const fn param_range(&self, id: VfParam) -> ParamRange {
        match id {
            VfParam::VPerHz => V_PER_HZ_RANGE,
            VfParam::AccelRate => ACCEL_RATE_RANGE,
            VfParam::MaxVoltage => ParamRange::stop_only(MIN_MAX_VOLTAGE_V, self.max_voltage_v),
            VfParam::OcThreshold => ParamRange::stop_only(MIN_OC_THRESHOLD_A, self.oc_threshold_a),
        }
    }

    /// 値を 1 つ変える。`base` は起動したときの値
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003
    pub fn set_param(
        &mut self,
        base: &Self,
        id: VfParam,
        value: f64,
        stopped: bool,
    ) -> Result<(), ParamError> {
        base.param_range(id).check(value, stopped)?;
        match id {
            VfParam::VPerHz => self.v_per_hz = value,
            VfParam::AccelRate => self.accel_rate_hz_s = value,
            VfParam::MaxVoltage => self.max_voltage_v = value,
            VfParam::OcThreshold => self.oc_threshold_a = value,
        }
        Ok(())
    }
}

/// V/f 制御器（加減速ランプの状態を持つ）
#[derive(Debug, Clone, PartialEq)]
pub struct ControlVf {
    /// 制御パラメータ（[`set_param`](Self::set_param) で変えられる）
    cfg: ControlConfig,
    /// 起動したときの制御パラメータ（上限の値は、これより大きくできない）
    base: ControlConfig,
    /// 現在の出力周波数 \[Hz\]
    freq_hz: f64,
    /// 目標周波数 \[Hz\]
    target_hz: f64,
}

impl ControlVf {
    /// 制御器を生成する（周波数・目標とも 0 Hz）
    ///
    /// Trace: SPEC-CMD-001
    pub const fn new(cfg: ControlConfig) -> Self {
        Self {
            cfg,
            base: cfg,
            freq_hz: 0.0,
            target_hz: 0.0,
        }
    }

    /// 制御パラメータ
    pub const fn config(&self) -> &ControlConfig {
        &self.cfg
    }

    /// 制御パラメータを変えてよい範囲と条件
    ///
    /// Trace: SPEC-PARAM-002, SPEC-PARAM-003
    pub const fn param_range(&self, id: VfParam) -> ParamRange {
        self.base.param_range(id)
    }

    /// 制御パラメータを 1 つ変える（周波数と目標は変わらない）
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003
    pub fn set_param(&mut self, id: VfParam, value: f64, stopped: bool) -> Result<(), ParamError> {
        self.cfg.set_param(&self.base, id, value, stopped)
    }

    /// 周波数・目標を 0 Hz に戻す（パラメータは保持）
    ///
    /// Trace: SPEC-PROT-005
    pub fn reset(&mut self) {
        self.freq_hz = 0.0;
        self.target_hz = 0.0;
    }

    /// 目標周波数 \[Hz\] を設定する
    ///
    /// Trace: SPEC-CMD-002, SPEC-CMD-005
    pub fn set_target(&mut self, target_hz: f64) {
        self.target_hz = target_hz;
    }

    /// 目標周波数 \[Hz\]
    pub const fn target_hz(&self) -> f64 {
        self.target_hz
    }

    /// 現在の出力周波数 \[Hz\]
    ///
    /// Trace: SPEC-CMD-007
    pub const fn freq_hz(&self) -> f64 {
        self.freq_hz
    }

    /// 加減速ランプを 1 周期進め、更新後の出力周波数 \[Hz\] を返す
    ///
    /// 周波数を目標に向けて `accel_rate_hz_s * dt_s` だけ近づける（行き過ぎない）。
    ///
    /// Trace: SPEC-VF-005, SPEC-VF-006, SPEC-VF-007, SPEC-VF-008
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
///
/// Trace: SPEC-VF-001, SPEC-VF-002, SPEC-VF-003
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
///
/// `current_a` が NaN（電流が分からない）のときも `true` を返す。
///
/// Trace: SPEC-PROT-002, SPEC-PROT-010
// 「> しきい値」と書くと、比較が偽になる NaN を正常とみなしてしまう
#[allow(clippy::neg_cmp_op_on_partial_ord)]
pub fn is_overcurrent(cfg: &ControlConfig, current_a: f64) -> bool {
    !(abs_f64(current_a) <= cfg.oc_threshold_a)
}

/// 過電流でトリップするのに要る、過電流の判定が連続した制御周期の数の標準（USDM のパラメータ `oc_trip_count`）
pub const OC_TRIP_COUNT: u32 = 3;

/// 過電流の連続 N 回判定器（N の標準は [`OC_TRIP_COUNT`] で、[`set_trip_count`](Self::set_trip_count) で減らせる）
///
/// 1 制御周期だけの計測ノイズで FAULT にしないよう、過電流の判定が N 周期続いたときだけトリップする。
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct OcFilter {
    /// 過電流の判定が連続した制御周期の数（`trip_count` で飽和する）
    count: u32,
    /// トリップするのに要る連続の数
    trip_count: u32,
}

impl Default for OcFilter {
    fn default() -> Self {
        Self::new()
    }
}

impl OcFilter {
    /// 連続の数 0 で生成する
    ///
    /// Trace: SPEC-PROT-012
    pub const fn new() -> Self {
        Self {
            count: 0,
            trip_count: OC_TRIP_COUNT,
        }
    }

    /// 連続の数を 0 に戻す（初期化と FAULT への遷移で呼ぶ）
    ///
    /// Trace: SPEC-PROT-012
    pub fn reset(&mut self) {
        self.count = 0;
    }

    /// 1 制御周期分の過電流の判定（[`is_overcurrent`] の結果）を入れ、トリップするかを返す
    ///
    /// 過電流なら連続の数を 1 増やし（[`trip_count`](Self::trip_count) で飽和）、過電流でなければ 0 に戻す。
    /// 連続の数が [`trip_count`](Self::trip_count) に達したら `true` を返す。
    ///
    /// Trace: SPEC-PROT-011, SPEC-PROT-012
    pub fn update(&mut self, overcurrent: bool) -> bool {
        if !overcurrent {
            self.count = 0;
        } else if self.count < self.trip_count {
            self.count += 1;
        }
        self.count >= self.trip_count
    }

    /// トリップするのに要る連続の数
    ///
    /// Trace: SPEC-PARAM-001
    pub const fn trip_count(&self) -> u32 {
        self.trip_count
    }

    /// トリップするのに要る連続の数を変えてよい範囲（1 以上、[`OC_TRIP_COUNT`] 以下の整数。`Stop` のときだけ）
    ///
    /// Trace: SPEC-PARAM-003
    pub fn trip_count_range() -> ParamRange {
        ParamRange {
            integer: true,
            ..ParamRange::stop_only(1.0, f64::from(OC_TRIP_COUNT))
        }
    }

    /// トリップするのに要る連続の数を変える
    ///
    /// 判定が続いた数は 0 に戻さない。変更を繰り返しても、トリップを遅らせることはできない。
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-001, SPEC-PARAM-002, SPEC-PARAM-003
    pub fn set_trip_count(&mut self, value: f64, stopped: bool) -> Result<(), ParamError> {
        Self::trip_count_range().check(value, stopped)?;
        self.trip_count = to_count(value);
        Ok(())
    }

    /// 過電流の判定が連続した制御周期の数（0〜[`trip_count`](Self::trip_count)）
    ///
    /// Trace: SPEC-PROT-011
    pub const fn count(&self) -> u32 {
        self.count
    }
}

#[cfg(test)]
mod tests {
    //! Middleware 層のコンポーネントテスト（UT-MW-01〜24）
    //!
    //! - 共通の前提: `cfg()` のパラメータ（4.0 V/Hz、200 V、50 Hz/s、15 A）、周期 `DT` = 0.01 s（1 周期のランプ幅 0.5 Hz）
    //! - 浮動小数の比較: `assert_close`（|実測 − 期待| < 1e-9）
    //! - 技法: 同値分割と境界値分析（テスト設計書 4.1 節）
    //! - テストケース ID（UT-xx-nn）は `docs/design/test-design.md`、仕様 ID（SPEC-xx-nnn）は `spec/usdm/*.yaml` と対応する。
    //! - 各テストの doc コメントに、目的・技法・前提・手順・期待値と、検証する仕様（Verifies）を書く。

    use super::*;

    /// テストの制御周期 [s]（1 周期のランプ幅 = 50 Hz/s × 0.01 s = 0.5 Hz）
    const DT: f64 = 0.01;

    /// 標準パラメータ（製品の `main.rs` と同じ値）
    fn cfg() -> ControlConfig {
        ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        }
    }

    /// 浮動小数を許容誤差 1e-9 で比較する（失敗時は期待値と実測値を表示）
    fn assert_close(actual: f64, expected: f64) {
        assert!(
            (actual - expected).abs() < 1e-9,
            "expected {expected}, got {actual}"
        );
    }

    // ---- 初期化・リセット ----
    /// UT-MW-01 生成直後は周波数・目標とも 0 Hz
    ///
    /// - **目的**: 起動直後に出力周波数が 0 Hz であること（意図しない出力が出ないこと）を確認する。
    /// - **技法**: 初期状態の確認
    /// - **前提**: `ControlVf::new(cfg())` 直後
    /// - **期待値**:
    ///   - `freq_hz()` = 0.0、`target_hz()` = 0.0
    ///   - `config()` が渡した `cfg()` と等しい
    /// - **Verifies**: SPEC-CMD-001
    #[test]
    fn new_starts_at_zero() {
        let vf = ControlVf::new(cfg());
        assert_close(vf.freq_hz(), 0.0);
        assert_close(vf.target_hz(), 0.0);
        assert_eq!(vf.config(), &cfg());
    }

    /// UT-MW-02 リセットで周波数・目標が 0 に戻り、パラメータは保持される
    ///
    /// - **目的**: 過電流トリップ時・異常リセット時に呼ばれる `reset()` が、運転状態だけを消して設定値を壊さないことを確認する。
    /// - **技法**: 正常系
    /// - **前提**: 目標 50 Hz で 1 周期ランプ済み（0.5 Hz）
    /// - **手順**:
    ///   1. `reset()` を呼ぶ
    /// - **期待値**:
    ///   - `freq_hz()` = 0.0、`target_hz()` = 0.0
    ///   - `config().v_per_hz` = 4.0（保持）
    /// - **Verifies**: SPEC-PROT-005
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
    /// UT-MW-03 加速ランプは 1 周期に accel_rate × dt だけ増える
    ///
    /// - **目的**: 加速レート 50 Hz/s が周期 0.01 s あたり 0.5 Hz の増分として反映されることを確認する。
    /// - **技法**: 同値分割（目標までの残差 > 1 周期の幅）
    /// - **前提**: 周波数 0 Hz、目標 50 Hz
    /// - **手順**:
    ///   1. `ramp_step(DT)` を 2 回呼ぶ
    /// - **期待値**:
    ///   - 1 回目の戻り値 = 0.5 Hz
    ///   - 2 回目の戻り値 = 1.0 Hz
    /// - **Verifies**: SPEC-VF-005
    #[test]
    fn ramp_up_increases_by_accel_rate_times_dt() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(50.0);
        assert_close(vf.ramp_step(DT), 0.5);
        assert_close(vf.ramp_step(DT), 1.0);
    }

    /// UT-MW-04 加速ランプは目標を行き過ぎない
    ///
    /// - **目的**: 残差が 1 周期の幅より小さいとき、目標ちょうどで止まる（オーバーシュートしない）ことを確認する。
    /// - **技法**: 境界値分析（残差 0.3 Hz < 幅 0.5 Hz）
    /// - **前提**: 周波数 0 Hz、目標 0.3 Hz
    /// - **手順**:
    ///   1. `ramp_step(DT)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 0.3 Hz（0.5 Hz にならない）
    /// - **Verifies**: SPEC-VF-007
    #[test]
    fn ramp_up_does_not_overshoot_target() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(0.3);
        assert_close(vf.ramp_step(DT), 0.3);
    }

    /// UT-MW-05 加速を続けると目標周波数に到達して保持する
    ///
    /// - **目的**: 0 → 50 Hz の加速（理論上 100 周期 = 1.0 s）で目標に到達し、その後も目標を保つことを確認する。
    /// - **技法**: 正常系（長時間の繰り返し）
    /// - **前提**: 周波数 0 Hz、目標 50 Hz
    /// - **手順**:
    ///   1. `ramp_step(DT)` を 120 回呼ぶ（到達に必要な 100 回より多い）
    /// - **期待値**:
    ///   - `freq_hz()` = 50.0 Hz（誤差が蓄積しても目標でクランプされる）
    /// - **Verifies**: SPEC-VF-005, SPEC-VF-007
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
    /// UT-MW-06 減速ランプは 1 周期に accel_rate × dt だけ減る
    ///
    /// - **目的**: 停止指令後の減速が加速と同じレート（0.5 Hz/周期）で行われることを確認する。
    /// - **技法**: 同値分割（目標までの残差 > 1 周期の幅）
    /// - **前提**: 目標 10 Hz で 20 周期ランプして 10 Hz（フィールドは非公開のため公開 API で状態を作る）
    /// - **手順**:
    ///   1. 目標を 0 Hz にする
    ///   2. `ramp_step(DT)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 9.5 Hz
    /// - **Verifies**: SPEC-VF-006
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

    /// UT-MW-07 減速ランプは目標を下回らない
    ///
    /// - **目的**: 残差が 1 周期の幅より小さいとき、0 Hz ちょうどで止まる（負の周波数にならない）ことを確認する。
    /// - **技法**: 境界値分析（残差 0.2 Hz < 幅 0.5 Hz）
    /// - **前提**: 目標 0.2 Hz で 1 周期ランプして 0.2 Hz
    /// - **手順**:
    ///   1. 目標を 0 Hz にする
    ///   2. `ramp_step(DT)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 0.0 Hz（−0.3 Hz にならない）
    /// - **Verifies**: SPEC-VF-007
    #[test]
    fn ramp_down_does_not_undershoot_target() {
        let mut vf = ControlVf::new(cfg());
        vf.set_target(0.2);
        vf.ramp_step(DT);
        vf.set_target(0.0);
        assert_close(vf.ramp_step(DT), 0.0);
    }

    /// UT-MW-08 目標に到達済みならランプは周波数を変えない
    ///
    /// - **目的**: 周波数 = 目標のとき、ランプ処理が周波数を変化させないことを確認する。
    /// - **技法**: 同値分割（残差 = 0）
    /// - **前提**: 周波数 0 Hz、目標 0 Hz
    /// - **手順**:
    ///   1. `ramp_step(DT)` を 1 回呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 0.0 Hz
    /// - **Verifies**: SPEC-VF-008
    #[test]
    fn ramp_holds_when_at_target() {
        let mut vf = ControlVf::new(cfg());
        assert_close(vf.ramp_step(DT), 0.0);
    }

    // ---- V/f 一定制御・電圧クリップ ----
    /// UT-MW-09 比例領域では電圧 = V/f 比 × 周波数
    ///
    /// - **目的**: V/f 一定制御の基本式（V = 4.0 × f）を確認する。
    /// - **技法**: 同値分割（比例領域の代表値）
    /// - **手順**:
    ///   1. `calc_voltage(&cfg(), 25.0)` を呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 100.0 V
    /// - **Verifies**: SPEC-VF-001
    #[test]
    fn voltage_is_proportional_to_frequency() {
        assert_close(calc_voltage(&cfg(), 25.0), 100.0);
    }

    /// UT-MW-10 電圧は上限 max_voltage_v でクリップされる
    ///
    /// - **目的**: 出力電圧が上限 200 V を超えないこと（境界ちょうどと上限超えの両方）を確認する。
    /// - **技法**: 境界値分析（50 Hz → ちょうど 200 V）・同値分割（80 Hz → 上限超え）
    /// - **手順**:
    ///   1. `calc_voltage` を 50 Hz で呼ぶ
    ///   2. `calc_voltage` を 80 Hz で呼ぶ
    /// - **期待値**:
    ///   - どちらも 200.0 V（80 Hz でも 320 V にならない）
    /// - **Verifies**: SPEC-VF-002
    #[test]
    fn voltage_is_clipped_at_max() {
        assert_close(calc_voltage(&cfg(), 50.0), 200.0);
        assert_close(calc_voltage(&cfg(), 80.0), 200.0);
    }

    /// UT-MW-11 負の周波数では電圧は 0 V にクリップされる
    ///
    /// - **目的**: 異常な入力（負の周波数）でも負の電圧指令を出さないことを確認する（防御的設計）。
    /// - **技法**: 同値分割（無効な入力クラス）
    /// - **手順**:
    ///   1. `calc_voltage` を −10 Hz で呼ぶ
    /// - **期待値**:
    ///   - 戻り値 = 0.0 V（−40 V にならない）
    /// - **Verifies**: SPEC-VF-003
    #[test]
    fn voltage_is_clipped_at_zero_for_negative_frequency() {
        assert_close(calc_voltage(&cfg(), -10.0), 0.0);
    }

    // ---- 過電流判定（正負の絶対値） ----
    /// UT-MW-12 正方向の過電流を検出する
    ///
    /// - **目的**: しきい値 15 A をわずかに超える正の電流で過電流と判定することを確認する。
    /// - **技法**: 境界値分析（しきい値 + 0.1 A）
    /// - **手順**:
    ///   1. `is_overcurrent(&cfg(), 15.1)` を呼ぶ
    /// - **期待値**:
    ///   - `true`
    /// - **Verifies**: SPEC-PROT-002
    #[test]
    fn overcurrent_positive() {
        assert!(is_overcurrent(&cfg(), 15.1));
    }

    /// UT-MW-13 負方向の過電流も検出する
    ///
    /// - **目的**: 電流は符号付きで計測されるため、絶対値で判定して負の過電流も見逃さないことを確認する。
    /// - **技法**: 境界値分析（−しきい値 − 0.1 A）
    /// - **手順**:
    ///   1. `is_overcurrent(&cfg(), -15.1)` を呼ぶ
    /// - **期待値**:
    ///   - `true`
    /// - **Verifies**: SPEC-PROT-002
    #[test]
    fn overcurrent_negative() {
        assert!(is_overcurrent(&cfg(), -15.1));
    }

    /// UT-MW-14 しきい値以内（しきい値ちょうどを含む）は過電流ではない
    ///
    /// - **目的**: 判定が「>」（しきい値ちょうどは正常）であること、正常範囲で誤トリップしないことを確認する。
    /// - **技法**: 境界値分析（±14.9 A：境界の内側、±15.0 A：境界ちょうど）
    /// - **手順**:
    ///   1. `is_overcurrent` を 14.9、−14.9、15.0、−15.0 A で呼ぶ
    /// - **期待値**:
    ///   - すべて `false`
    /// - **Verifies**: SPEC-PROT-002
    #[test]
    fn no_overcurrent_within_threshold() {
        assert!(!is_overcurrent(&cfg(), 14.9));
        assert!(!is_overcurrent(&cfg(), -14.9));
        assert!(!is_overcurrent(&cfg(), 15.0)); // しきい値ちょうどは正常
        assert!(!is_overcurrent(&cfg(), -15.0));
    }

    /// UT-MW-15 電流が NaN のときは過電流と判定する
    ///
    /// - **目的**: 電流が分からないときに、正常とみなして運転を続けないこと（安全側に倒すこと）を確認する。
    /// - **技法**: 同値分割（無効な入力クラス）
    /// - **手順**:
    ///   1. `is_overcurrent(&cfg(), f64::NAN)` を呼ぶ
    /// - **期待値**:
    ///   - `true`
    /// - **Verifies**: SPEC-PROT-010
    #[test]
    fn nan_current_is_overcurrent() {
        assert!(is_overcurrent(&cfg(), f64::NAN));
    }

    // ---- 過電流の連続 N 回判定器（N = OC_TRIP_COUNT = 3） ----
    /// 判定器に同じ判定を n 回入れ、最後の戻り値を返す
    fn update_times(filter: &mut OcFilter, overcurrent: bool, n: u32) -> bool {
        let mut tripped = false;
        for _ in 0..n {
            tripped = filter.update(overcurrent);
        }
        tripped
    }

    /// UT-MW-16 過電流が N − 1 回連続してもトリップしない
    ///
    /// - **目的**: 1〜2 周期だけの計測ノイズで FAULT にならないことを確認する。
    /// - **技法**: 境界値分析（連続 N − 1 = 2 回：境界の内側）
    /// - **前提**: `OcFilter::new()` 直後（連続の数 0）
    /// - **手順**:
    ///   1. `update(true)` を 2 回呼ぶ
    /// - **期待値**:
    ///   - どちらの戻り値も `false`
    ///   - `count()` = 2
    /// - **Verifies**: SPEC-PROT-011
    #[test]
    fn oc_filter_does_not_trip_before_n_consecutive() {
        let mut filter = OcFilter::new();
        assert!(!filter.update(true));
        assert!(!filter.update(true));
        assert_eq!(filter.count(), 2);
    }

    /// UT-MW-17 過電流が N 回連続したらトリップし、続けて入れてもトリップを保つ
    ///
    /// - **目的**: N（= 3）回目の連続でトリップすることと、連続の数が N で飽和して桁あふれしないことを確認する。
    /// - **技法**: 境界値分析（連続 N = 3 回：境界ちょうど、N + 1 = 4 回：境界の外側）
    /// - **前提**: `OcFilter::new()` 直後（連続の数 0）
    /// - **手順**:
    ///   1. `update(true)` を 3 回呼ぶ
    ///   2. さらに 1 回呼ぶ
    /// - **期待値**:
    ///   - 手順 1: 3 回目の戻り値 = `true`、`count()` = 3
    ///   - 手順 2: 戻り値 = `true`、`count()` = 3 のまま（飽和）
    /// - **Verifies**: SPEC-PROT-011
    #[test]
    fn oc_filter_trips_on_n_consecutive_and_saturates() {
        let mut filter = OcFilter::new();
        assert!(update_times(&mut filter, true, OC_TRIP_COUNT));
        assert_eq!(filter.count(), OC_TRIP_COUNT);
        assert!(filter.update(true));
        assert_eq!(filter.count(), OC_TRIP_COUNT);
    }

    /// UT-MW-18 途中で正常値に戻ると連続の数が 0 に戻る
    ///
    /// - **目的**: 過電流が途切れたら数え直すこと（飛び飛びの過電流ではトリップしないこと）を確認する。
    /// - **技法**: 状態遷移テスト（連続の数 2 → 0 → 1 → 2 → 3）
    /// - **前提**: `OcFilter::new()` 直後（連続の数 0）
    /// - **手順**:
    ///   1. 過電流を 2 回、正常を 1 回入れる
    ///   2. 過電流を 2 回入れる
    ///   3. 過電流を 1 回入れる
    /// - **期待値**:
    ///   - 手順 1: 戻り値 = `false`、`count()` = 0
    ///   - 手順 2: 戻り値 = `false`、`count()` = 2（過電流は計 4 回でも、連続していない）
    ///   - 手順 3: 戻り値 = `true`
    /// - **Verifies**: SPEC-PROT-011, SPEC-PROT-012
    #[test]
    fn oc_filter_normal_sample_resets_count() {
        let mut filter = OcFilter::new();
        update_times(&mut filter, true, OC_TRIP_COUNT - 1);
        assert!(!filter.update(false));
        assert_eq!(filter.count(), 0);

        assert!(!update_times(&mut filter, true, OC_TRIP_COUNT - 1));
        assert_eq!(filter.count(), 2);
        assert!(filter.update(true));
    }

    /// UT-MW-19 リセットで連続の数が 0 に戻り、数え直す
    ///
    /// - **目的**: FAULT への遷移・初期化で呼ぶ `reset()` が、トリップの状態を残さないことを確認する。
    /// - **技法**: 正常系
    /// - **前提**: 過電流を 3 回入れてトリップした状態
    /// - **手順**:
    ///   1. `reset()` を呼ぶ
    ///   2. 過電流を 1 回入れる
    /// - **期待値**:
    ///   - 手順 1: `count()` = 0
    ///   - 手順 2: 戻り値 = `false`、`count()` = 1
    /// - **Verifies**: SPEC-PROT-012
    #[test]
    fn oc_filter_reset_clears_count() {
        let mut filter = OcFilter::default();
        assert!(update_times(&mut filter, true, OC_TRIP_COUNT));

        filter.reset();
        assert_eq!(filter.count(), 0);
        assert!(!filter.update(true));
        assert_eq!(filter.count(), 1);
    }
    // ---- 動作中の設定値の変更 ----

    /// UT-MW-21 設定値は範囲の端まで変えられ、その外と NaN は断る
    ///
    /// - **目的**: 誤った値を受け付けず、断ったときは前の値を保つことを確認する。
    /// - **技法**: 境界値分析（範囲の両端とその外）と同値分割（NaN・無限大）
    /// - **前提**: 標準パラメータ（4 V/Hz、200 V、50 Hz/s、15 A、3 回）、`Stop`
    /// - **手順**:
    ///   1. 5 つの設定値それぞれに、範囲の最小と最大を指定する
    ///   2. 最小より小さい値、最大より大きい値、NaN、無限大を指定する
    /// - **期待値**:
    ///   - 手順 1: すべて受け付け、読み出した値が指定した値と同じ
    ///   - 手順 2: すべて `OutOfRange` で、値は手順 1 の最後（最大）のまま
    /// - **Verifies**: SPEC-PARAM-001, SPEC-PARAM-002
    #[test]
    fn params_accept_range_ends_and_reject_outside() {
        let mut vf = ControlVf::new(cfg());
        for (id, min, max, below, above) in [
            (VfParam::VPerHz, 0.5, 8.0, 0.49, 8.01),
            (VfParam::AccelRate, 1.0, 200.0, 0.99, 200.1),
            (VfParam::MaxVoltage, 10.0, 200.0, 9.9, 200.1),
            (VfParam::OcThreshold, 1.0, 15.0, 0.9, 15.01),
        ] {
            for ok in [min, max] {
                assert_eq!(vf.set_param(id, ok, true), Ok(()), "{id:?}");
                assert_close(vf.config().param(id), ok);
            }
            for bad in [below, above, f64::NAN, f64::INFINITY, f64::NEG_INFINITY] {
                assert_eq!(
                    vf.set_param(id, bad, true),
                    Err(ParamError::OutOfRange),
                    "{id:?} {bad}"
                );
                assert_close(vf.config().param(id), max);
            }
        }
        let mut filter = OcFilter::new();
        for (ok, count) in [(1.0, 1), (3.0, 3)] {
            assert_eq!(filter.set_trip_count(ok, true), Ok(()));
            assert_eq!(filter.trip_count(), count);
        }
        for bad in [0.0, 4.0, f64::NAN, f64::INFINITY, f64::NEG_INFINITY] {
            assert_eq!(
                filter.set_trip_count(bad, true),
                Err(ParamError::OutOfRange)
            );
            assert_eq!(filter.trip_count(), 3);
        }
    }

    /// UT-MW-22 保護と上限の値は `Stop` のときだけ変えられる
    ///
    /// - **目的**: 運転中に保護の条件が変わらないことを確認する。
    /// - **技法**: デシジョンテーブル（設定値の種類 × `Stop` かどうか）
    /// - **手順**:
    ///   1. `Stop` でないとして、電圧上限 100 V・しきい値 10 A・判定回数 2 回を指定する
    ///   2. `Stop` でないとして、V/f 比 5 と加減速 100 Hz/s を指定する
    /// - **期待値**:
    ///   - 手順 1: すべて `NotStopped` で、値は変わらない
    ///   - 手順 2: どちらも受け付ける
    /// - **Verifies**: SPEC-PARAM-003
    #[test]
    fn protection_values_need_stop() {
        let mut vf = ControlVf::new(cfg());
        let mut filter = OcFilter::new();
        let locked = Err(ParamError::NotStopped);
        assert_eq!(vf.set_param(VfParam::MaxVoltage, 100.0, false), locked);
        assert_eq!(vf.set_param(VfParam::OcThreshold, 10.0, false), locked);
        assert_eq!(filter.set_trip_count(2.0, false), locked);
        assert_eq!(vf.config(), &cfg());
        assert_eq!(filter, OcFilter::new());
        assert_eq!(vf.set_param(VfParam::VPerHz, 5.0, false), Ok(()));
        assert_eq!(vf.set_param(VfParam::AccelRate, 100.0, false), Ok(()));
    }

    /// UT-MW-23 保護の値は、下げた後でも起動したときの値までしか戻せない
    ///
    /// - **目的**: 変更を繰り返しても、保護が起動したときより弱くならないことを確認する。
    /// - **技法**: 境界値分析
    /// - **手順**:
    ///   1. しきい値を 5 A に下げ、15 A に戻し、15.5 A を指定する
    /// - **期待値**:
    ///   - 15.5 A だけ `OutOfRange` で、15 A のまま。範囲の最大は、いつも 15 A
    /// - **Verifies**: SPEC-PARAM-003
    #[test]
    fn protection_never_exceeds_initial_value() {
        let mut vf = ControlVf::new(cfg());
        assert_eq!(vf.set_param(VfParam::OcThreshold, 5.0, true), Ok(()));
        assert_close(vf.param_range(VfParam::OcThreshold).max, 15.0);
        assert_eq!(vf.set_param(VfParam::OcThreshold, 15.0, true), Ok(()));
        assert_eq!(
            vf.set_param(VfParam::OcThreshold, 15.5, true),
            Err(ParamError::OutOfRange)
        );
        assert_close(vf.config().oc_threshold_a, 15.0);
    }

    /// UT-MW-24 整数でない判定回数は断る
    ///
    /// - **目的**: 2.5 回のような意味のない値を、切り捨てて受け付けないことを確認する。
    /// - **技法**: 同値分割（整数・整数でない値）
    /// - **手順**:
    ///   1. 判定回数に 2.5 と 2 を指定し、過電流を 2 回入れる
    /// - **期待値**:
    ///   - 2.5 は `NotInteger`、2 は受け付ける。2 回目でトリップする
    /// - **Verifies**: SPEC-PARAM-002
    #[test]
    fn trip_count_must_be_integer() {
        let mut filter = OcFilter::new();
        assert_eq!(
            filter.set_trip_count(2.5, true),
            Err(ParamError::NotInteger)
        );
        assert_eq!(filter.set_trip_count(2.0, true), Ok(()));
        assert!(!filter.update(true));
        assert!(filter.update(true));
    }
}
