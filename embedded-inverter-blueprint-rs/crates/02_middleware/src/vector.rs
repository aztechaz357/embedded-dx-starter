//! ベクトル制御（座標変換・電流制御・速度制御）
//!
//! - 変換は振幅を保つ形とする（三相の振幅と、αβ 軸・dq 軸のベクトルの大きさが等しい）。
//! - 角度 θ は電気角 \[rad\] で、U 相の巻線の向きから回転の向きに測る。
//! - 正弦・平方根などの数学関数は、共通の部品 [`inv_library`] を使う（SPEC-ARCH-003）。
//! - C 版（`control_vec.c`）と同じ単精度・同じ定数・同じ順序で計算し、シミュレーションの CSV を一致させる
//!   （SPEC-SIM-004）。式を変えるときは両方を同時に変え、`just parity` で確かめる。

use inv_library::{
    abs, sin, sqrt, wrap_pi, ANGLE_LIMIT_RAD, HALF_PI, INV_SQRT3, SQRT3_HALF, TWO_PI,
};

use crate::param::{ParamError, ParamRange};

/// 三相の量（U・V・W 相）
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Abc {
    /// U 相
    pub u: f32,
    /// V 相
    pub v: f32,
    /// W 相
    pub w: f32,
}

/// 静止座標の αβ 軸の量（α 軸は U 相の巻線の向き）
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct AlphaBeta {
    /// α 軸
    pub alpha: f32,
    /// β 軸
    pub beta: f32,
}

/// 回転子に固定した dq 軸の量（d 軸は磁石の磁束の向き）
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Dq {
    /// d 軸
    pub d: f32,
    /// q 軸
    pub q: f32,
}

/// 1 つの角度の正弦と余弦（Park 変換と逆変換で使い回す）
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SinCos {
    /// sin θ
    pub sin: f32,
    /// cos θ
    pub cos: f32,
}

impl SinCos {
    /// 角度 `theta` \[rad\] の正弦と余弦をまとめて計算する
    ///
    /// 角度を −π〜π に戻し、さらに −π/2〜π/2 に折り返してから、11 次までの多項式で計算する
    /// （余弦は cos θ = sin(θ + π/2)）。−4π〜4π での誤差は 1e-5 以下。
    /// |θ| が [`ANGLE_LIMIT_RAD`] を超えるときと NaN のときは、どちらも 0 にする。
    ///
    /// Trace: SPEC-VEC-004
    pub fn new(theta: f32) -> Self {
        // θ が上限ちょうどのとき、θ + π/2 が上限を超えて 0 になるのを防ぐため、先に −π〜π に戻す
        let cos = if abs(theta) <= ANGLE_LIMIT_RAD {
            sin(wrap_pi(theta) + HALF_PI)
        } else {
            0.0
        };
        Self {
            sin: sin(theta),
            cos,
        }
    }
}

/// dq 軸のベクトルの大きさ √(d² + q²)
///
/// d・q のどちらかが NaN のときは 0、2 乗の和が f32 の範囲を超えるときは無限大を返す。
///
/// Trace: SPEC-VEC-004
pub fn magnitude(v: &Dq) -> f32 {
    sqrt((v.d * v.d) + (v.q * v.q))
}

/// 三相の量を αβ 軸の量に変換する（Clarke 変換）: α = (2u − v − w) / 3、β = (v − w) / √3
///
/// Trace: SPEC-VEC-001
pub fn clarke(abc: &Abc) -> AlphaBeta {
    AlphaBeta {
        alpha: ((2.0 * abc.u) - abc.v - abc.w) / 3.0,
        beta: (abc.v - abc.w) * INV_SQRT3,
    }
}

/// αβ 軸の量を三相の量に戻す（Clarke 変換の逆）: u = α、v = −α/2 + (√3/2)β、w = −α/2 − (√3/2)β
///
/// Trace: SPEC-VEC-003
pub fn inv_clarke(ab: &AlphaBeta) -> Abc {
    let half_alpha = 0.5 * ab.alpha;
    let beta_part = SQRT3_HALF * ab.beta;
    Abc {
        u: ab.alpha,
        v: -half_alpha + beta_part,
        w: -half_alpha - beta_part,
    }
}

/// αβ 軸の量を dq 軸の量に変換する（Park 変換）: d = α cos θ + β sin θ、q = −α sin θ + β cos θ
///
/// `sc` は回転子の電気角 θ の正弦と余弦（[`SinCos::new`]）。
///
/// Trace: SPEC-VEC-002
pub fn park(ab: &AlphaBeta, sc: &SinCos) -> Dq {
    Dq {
        d: (ab.alpha * sc.cos) + (ab.beta * sc.sin),
        q: (ab.beta * sc.cos) - (ab.alpha * sc.sin),
    }
}

/// dq 軸の量を αβ 軸の量に戻す（Park 変換の逆）: α = d cos θ − q sin θ、β = d sin θ + q cos θ
///
/// Trace: SPEC-VEC-003
pub fn inv_park(dq: &Dq, sc: &SinCos) -> AlphaBeta {
    AlphaBeta {
        alpha: (dq.d * sc.cos) - (dq.q * sc.sin),
        beta: (dq.d * sc.sin) + (dq.q * sc.cos),
    }
}

/// ベクトル制御のパラメータ
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VecConfig {
    /// 電流制御の比例ゲイン \[V/A\]
    pub current_kp: f32,
    /// 電流制御の積分ゲイン \[V/(A·s)\]
    pub current_ki: f32,
    /// 速度制御の比例ゲイン \[A/Hz\]（速度は電気角の周波数）
    pub speed_kp: f32,
    /// 速度制御の積分ゲイン \[A/(Hz·s)\]
    pub speed_ki: f32,
    /// q 軸電流の目標の上限 \[A\]（正の値）
    pub iq_max_a: f32,
    /// 電圧ベクトルの大きさの上限 \[V\]（正の値）
    pub max_voltage_v: f32,
    /// モータの d 軸・q 軸のインダクタンス \[H\]（非干渉化に使う）
    pub l_h: f32,
    /// 磁石による鎖交磁束 \[Wb\]（非干渉化に使う）
    pub flux_wb: f32,
    /// 極対数（電気角 = 極対数 × 機械角）
    pub pole_pairs: f32,
}

/// 動作中に変えられるベクトル制御のパラメータ
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum VecParam {
    /// [`VecConfig::current_kp`]
    CurrentKp,
    /// [`VecConfig::current_ki`]
    CurrentKi,
    /// [`VecConfig::speed_kp`]
    SpeedKp,
    /// [`VecConfig::speed_ki`]
    SpeedKi,
    /// [`VecConfig::iq_max_a`]
    IqMax,
    /// [`VecConfig::max_voltage_v`]
    MaxVoltage,
}

impl VecConfig {
    /// 変える値の置き場所
    fn slot(&mut self, id: VecParam) -> &mut f32 {
        match id {
            VecParam::CurrentKp => &mut self.current_kp,
            VecParam::CurrentKi => &mut self.current_ki,
            VecParam::SpeedKp => &mut self.speed_kp,
            VecParam::SpeedKi => &mut self.speed_ki,
            VecParam::IqMax => &mut self.iq_max_a,
            VecParam::MaxVoltage => &mut self.max_voltage_v,
        }
    }
}

/// ベクトル制御器（電流制御・速度制御の積分項と、速度を求めるための前の角度を持つ）
#[derive(Debug, Clone, PartialEq)]
pub struct VectorController {
    /// パラメータ（[`set_param`](Self::set_param) で変えられる）
    cfg: VecConfig,
    /// 起動したときのパラメータ（上限の値は、これより大きくできない）
    base: VecConfig,
    /// d 軸の電流制御の積分項 \[V\]
    id_integral_v: f32,
    /// q 軸の電流制御の積分項 \[V\]
    iq_integral_v: f32,
    /// 速度制御の積分項 \[A\]
    speed_integral_a: f32,
    /// 前の周期の電気角 \[rad\]（リセット直後は `None`）
    prev_angle_rad: Option<f32>,
    /// 直近に求めた回転速度（電気角の周波数）\[Hz\]
    speed_hz: f32,
    /// 直近の [`current_pi`](Self::current_pi) で電圧を上限の円に収めたか
    voltage_limited: bool,
}

impl VectorController {
    /// 制御器を生成する（積分項・速度を 0 にし、前の角度を持たない）
    ///
    /// Trace: SPEC-VEC-005
    pub const fn new(cfg: VecConfig) -> Self {
        Self {
            cfg,
            base: cfg,
            id_integral_v: 0.0,
            iq_integral_v: 0.0,
            speed_integral_a: 0.0,
            prev_angle_rad: None,
            speed_hz: 0.0,
            voltage_limited: false,
        }
    }

    /// パラメータ
    pub const fn config(&self) -> &VecConfig {
        &self.cfg
    }

    /// 積分項・速度・前の角度を消す（パラメータは保持）
    ///
    /// Trace: SPEC-VEC-005
    pub fn reset(&mut self) {
        *self = Self {
            base: self.base,
            ..Self::new(self.cfg)
        };
    }

    /// パラメータの今の値
    ///
    /// Trace: SPEC-PARAM-008
    pub fn param(&self, id: VecParam) -> f32 {
        let mut cfg = self.cfg;
        *cfg.slot(id)
    }

    /// パラメータを変えてよい範囲と条件
    ///
    /// ゲインはいつでも変えられる。q 軸電流の目標の上限と電圧の上限は `Stop` のときだけ変えられ、最大は起動したときの値とする。
    ///
    /// Trace: SPEC-PARAM-008
    pub fn param_range(&self, id: VecParam) -> ParamRange {
        match id {
            VecParam::CurrentKp => ParamRange::any_time(0.5, 20.0),
            VecParam::CurrentKi => ParamRange::any_time(0.0, 3000.0),
            VecParam::SpeedKp => ParamRange::any_time(0.0, 5.0),
            VecParam::SpeedKi => ParamRange::any_time(0.0, 50.0),
            VecParam::IqMax => ParamRange::stop_only(0.5, f64::from(self.base.iq_max_a)),
            VecParam::MaxVoltage => ParamRange::stop_only(10.0, f64::from(self.base.max_voltage_v)),
        }
    }

    /// パラメータを 1 つ変える
    ///
    /// 積分項は電圧・電流の単位で持っているので、積分ゲインを変えても、変えた瞬間の出力は変わらない。
    ///
    /// # Errors
    /// 受け付けないとき、理由を返す（何も変えない）。
    ///
    /// Trace: SPEC-PARAM-008
    pub fn set_param(&mut self, id: VecParam, value: f32, stopped: bool) -> Result<(), ParamError> {
        self.param_range(id).check(f64::from(value), stopped)?;
        *self.cfg.slot(id) = value;
        Ok(())
    }

    /// 電流制御の積分項 \[V\]（d 軸・q 軸）
    ///
    /// Trace: SPEC-PARAM-009
    pub const fn current_integral_v(&self) -> Dq {
        Dq {
            d: self.id_integral_v,
            q: self.iq_integral_v,
        }
    }

    /// 速度制御の積分項 \[A\]
    ///
    /// Trace: SPEC-PARAM-009
    pub const fn speed_integral_a(&self) -> f32 {
        self.speed_integral_a
    }

    /// 直近に求めた回転速度（電気角の周波数）\[Hz\]
    pub const fn speed_hz(&self) -> f32 {
        self.speed_hz
    }

    /// 直近の [`current_pi`](Self::current_pi) で電圧を上限の円に収めたか
    pub const fn voltage_limited(&self) -> bool {
        self.voltage_limited
    }

    /// 回転子の機械角 `mech_angle` \[rad\] から回転速度（電気角の周波数）\[Hz\] を求める
    ///
    /// 電気角 = 極対数 × 機械角 とし、前の周期からの変化を −π〜π に戻してから、変化 ÷ (2π × 制御周期) とする。
    /// リセット後の最初の呼び出しは、前の角度がないので 0 Hz とする。
    /// 変化の絶対値が [`ANGLE_LIMIT_RAD`] を超えるとき（角度が NaN のときを含む）も 0 Hz とする。
    ///
    /// Trace: SPEC-VEC-011
    pub fn update_speed(&mut self, mech_angle: f32, dt_s: f32) -> f32 {
        let angle = self.cfg.pole_pairs * mech_angle;
        let mut speed = 0.0;
        if let Some(prev) = self.prev_angle_rad {
            let delta = angle - prev;
            // 範囲外と NaN は 0 Hz（C 版で商を int に収めるため）
            if abs(delta) <= ANGLE_LIMIT_RAD {
                speed = wrap_pi(delta) / (TWO_PI * dt_s);
            }
        }
        self.prev_angle_rad = Some(angle);
        self.speed_hz = speed;
        speed
    }

    /// 速度制御（PI）で q 軸電流の目標 \[A\] を求める
    ///
    /// 目標 = `speed_kp` × 誤差 + 積分項 を ±`iq_max_a` に制限する。制限しなかった周期だけ、
    /// 積分項に `speed_ki` × 誤差 × 制御周期 を足す。
    ///
    /// Trace: SPEC-VEC-013
    pub fn speed_pi(&mut self, speed_ref_hz: f32, speed_hz: f32, dt_s: f32) -> f32 {
        let err = speed_ref_hz - speed_hz;
        let limit = self.cfg.iq_max_a;
        let iq_ref = (self.cfg.speed_kp * err) + self.speed_integral_a;
        if iq_ref > limit {
            limit
        } else if iq_ref < -limit {
            -limit
        } else {
            self.speed_integral_a += self.cfg.speed_ki * err * dt_s;
            iq_ref
        }
    }

    /// 電流制御（PI）と非干渉化で dq 軸の電圧 \[V\] を求め、大きさを上限の円に収める
    ///
    /// - d 軸: 電圧 = `current_kp` × 誤差 + 積分項 − ω × L × q 軸電流
    /// - q 軸: 電圧 = `current_kp` × 誤差 + 積分項 + ω × (L × d 軸電流 + 鎖交磁束)
    /// - 大きさが `max_voltage_v` を超えるときは、向きを保ったまま `max_voltage_v` にし、積分項を更新しない
    /// - 超えないときは、積分項に `current_ki` × 誤差 × 制御周期 を足す
    ///
    /// `omega_e` は電気角速度 \[rad/s\]。制限したかは [`voltage_limited`](Self::voltage_limited) で分かる。
    ///
    /// Trace: SPEC-VEC-005, SPEC-VEC-006, SPEC-VEC-007, SPEC-VEC-008
    pub fn current_pi(&mut self, reference: &Dq, meas: &Dq, omega_e: f32, dt_s: f32) -> Dq {
        let err_d = reference.d - meas.d;
        let err_q = reference.q - meas.q;
        let l_h = self.cfg.l_h;
        let vmax = self.cfg.max_voltage_v;
        let mut v = Dq {
            d: ((self.cfg.current_kp * err_d) + self.id_integral_v) - (omega_e * l_h * meas.q),
            q: ((self.cfg.current_kp * err_q) + self.iq_integral_v)
                + (omega_e * ((l_h * meas.d) + self.cfg.flux_wb)),
        };
        let mag = sqrt((v.d * v.d) + (v.q * v.q));
        if mag > vmax {
            let scale = vmax / mag;
            v.d *= scale;
            v.q *= scale;
            self.voltage_limited = true;
        } else {
            self.id_integral_v += self.cfg.current_ki * err_d * dt_s;
            self.iq_integral_v += self.cfg.current_ki * err_q * dt_s;
            self.voltage_limited = false;
        }
        v
    }
}

#[cfg(test)]
mod tests {
    //! ベクトル制御のコンポーネントテスト（UT-VEC-01〜16。C 版の `test_middleware_vec.cpp` と同じケース）
    //!
    //! - 期待値は `std` の倍精度の関数（`f64::sin` など）で計算する
    //! - 座標変換の比較に許す誤差は [`TOL`]（単精度の計算と正弦・余弦の誤差を含めた幅）

    use super::*;

    /// 座標変換の比較に許す誤差
    const TOL: f64 = 1e-5;
    /// 円周率（倍精度）
    const PI64: f64 = std::f64::consts::PI;

    /// `actual` と `expected` の差が `tol` 以下であることを確かめる（失敗時は値を表示）
    fn assert_near(actual: f32, expected: f64, tol: f64) {
        assert!(
            (f64::from(actual) - expected).abs() <= tol,
            "expected {expected}, got {actual} (tol {tol})"
        );
    }

    /// 振幅 `amp`・U 相の位相 `theta` の三相平衡の量
    #[allow(clippy::cast_possible_truncation)]
    fn balanced(amp: f64, theta: f64) -> Abc {
        Abc {
            u: (amp * theta.cos()) as f32,
            v: (amp * (theta - 2.0 * PI64 / 3.0).cos()) as f32,
            w: (amp * (theta + 2.0 * PI64 / 3.0).cos()) as f32,
        }
    }

    /// f64 の角度を f32 にする
    #[allow(clippy::cast_possible_truncation)]
    const fn f32_of(x: f64) -> f32 {
        x as f32
    }

    /// UT-VEC-01 正弦・余弦の誤差は −4π〜4π で 1e-5 以下
    ///
    /// - **目的**: `std` を使わずに計算した正弦・余弦が、ベクトル制御で使う角度の範囲（電気角 0〜4π と負の角度）で十分正確なことを確認する。
    /// - **技法**: 範囲の全体を細かく刻んだ網羅（折り返しの境界 ±π/2・±π を含む）
    /// - **手順**:
    ///   1. −4π〜4π を 0.001 rad 刻みで `SinCos::new` を呼ぶ
    /// - **期待値**:
    ///   - `f64::sin`・`f64::cos` との差がすべて 1e-5 以下
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    fn sin_cos_are_accurate_within_four_pi() {
        let mut worst: f64 = 0.0;
        let mut x = -4.0 * PI64;
        while x <= 4.0 * PI64 {
            let xf = f32_of(x);
            let sc = SinCos::new(xf);
            let es = (f64::from(sc.sin) - f64::from(xf).sin()).abs();
            let ec = (f64::from(sc.cos) - f64::from(xf).cos()).abs();
            worst = worst.max(es).max(ec);
            x += 0.001;
        }
        assert!(worst <= 1e-5, "worst error {worst}");
    }

    /// UT-VEC-02 範囲外の角度と NaN では 0 を返し、上限ちょうどは計算する
    ///
    /// - **目的**: 角度を −π〜π に戻す処理が、異常な入力で整数に収まらない商を作ったり NaN を出したりしないことを確認する。
    /// - **技法**: 境界値分析（上限 1024 rad ちょうど・上限超え）と無効な入力クラス（NaN・無限大）
    /// - **手順**:
    ///   1. `SinCos::new` を ±1024、±1025、NaN、±∞ で呼ぶ
    /// - **期待値**:
    ///   - ±1024 rad: `f64::sin`・`f64::cos` との差が 1e-3 以下（大きな角度は f32 の丸めで精度が落ちる）
    ///   - ±1025 rad・NaN・±∞: 正弦・余弦とも 0
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    fn out_of_range_angle_returns_zero() {
        for x in [1024.0_f32, -1024.0] {
            let sc = SinCos::new(x);
            assert_near(sc.sin, f64::from(x).sin(), 1e-3);
            assert_near(sc.cos, f64::from(x).cos(), 1e-3);
        }
        for x in [
            1025.0_f32,
            -1025.0,
            f32::NAN,
            f32::INFINITY,
            f32::NEG_INFINITY,
        ] {
            let sc = SinCos::new(x);
            assert_eq!(sc.sin.to_bits(), 0.0_f32.to_bits());
            assert_eq!(sc.cos.to_bits(), 0.0_f32.to_bits());
        }
    }

    /// UT-VEC-03 ベクトルの大きさを相対誤差 1e-6 以下で求め、NaN では 0、範囲を超えると無限大を返す
    ///
    /// - **目的**: 電圧・電流ベクトルの大きさが、小さな値から f32 の最大値付近まで正しく求まることを確認する（平方根の前に値を 1〜4 に移す、すべての分岐を通る値を選ぶ）。
    /// - **技法**: 同値分割（2 乗の和が 1 以上 / 1 未満 / 0.25 未満）と境界値分析（f32 の最大値付近・最小の正規化数付近・0）、無効な入力クラス（NaN・範囲超え）
    /// - **手順**:
    ///   1. `magnitude` を (3, 4)、(0, 200)、(0.4472, 0)、(1e-3, 0)、(1.1e-19, 0)、(1.8e19, 0)、(1.2e19, 1.2e19) で呼ぶ
    ///   2. `magnitude` を (0, 0)、(NaN, 1)、(1e20, 0) で呼ぶ
    /// - **期待値**:
    ///   - 手順 1: `f64::hypot` との相対誤差が 1e-6 以下（(3, 4) → 5、(0, 200) → 200 はちょうど）
    ///   - 手順 2: 0、0、無限大
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    #[allow(clippy::float_cmp)]
    fn magnitude_is_accurate() {
        let inputs = [
            (3.0_f32, 4.0_f32),
            (0.0, 200.0),
            (0.4472, 0.0),
            (1e-3, 0.0),
            (1.1e-19, 0.0),
            (1.8e19, 0.0),
            (1.2e19, 1.2e19),
        ];
        for (d, q) in inputs {
            let expected = f64::from(d).hypot(f64::from(q));
            let rel = (f64::from(magnitude(&Dq { d, q })) - expected).abs() / expected;
            assert!(rel <= 1e-6, "magnitude({d}, {q}): relative error {rel}");
        }
        assert_eq!(magnitude(&Dq { d: 3.0, q: 4.0 }), 5.0);
        assert_eq!(magnitude(&Dq { d: 0.0, q: 200.0 }), 200.0);
        assert_eq!(magnitude(&Dq { d: 0.0, q: 0.0 }), 0.0);
        assert_eq!(
            magnitude(&Dq {
                d: f32::NAN,
                q: 1.0
            }),
            0.0
        );
        assert_eq!(magnitude(&Dq { d: 1e20, q: 0.0 }), f32::INFINITY);
    }

    /// UT-VEC-04 Clarke 変換は三相平衡の量を振幅を保って αβ 軸に移す
    ///
    /// - **目的**: U 相の向きが α 軸、位相が 90° 進んだ向きが β 軸になること（式と符号の向き）を確認する。
    /// - **技法**: 代表値（位相 0°・90°・振幅 10）
    /// - **手順**:
    ///   1. 位相 0°（u = 1、v = w = −0.5）を `clarke` で変換する
    ///   2. 振幅 10・位相 90° の三相平衡の量を `clarke` で変換する
    /// - **期待値**:
    ///   - 0°: α = 1、β = 0
    ///   - 90°: α = 0、β = 10（振幅を保つ）
    /// - **Verifies**: SPEC-VEC-001
    #[test]
    fn clarke_keeps_amplitude() {
        let ab0 = clarke(&Abc {
            u: 1.0,
            v: -0.5,
            w: -0.5,
        });
        assert_near(ab0.alpha, 1.0, TOL);
        assert_near(ab0.beta, 0.0, TOL);

        let ab90 = clarke(&balanced(10.0, PI64 / 2.0));
        assert_near(ab90.alpha, 0.0, 10.0 * TOL);
        assert_near(ab90.beta, 10.0, 10.0 * TOL);
    }

    /// UT-VEC-05 Clarke 変換の逆は αβ 軸の量を三相に戻す
    ///
    /// - **目的**: 逆変換の式と符号の向き（V 相が β の正の向き）を確認する。
    /// - **技法**: 代表値（α 軸・β 軸の単位ベクトル）
    /// - **手順**:
    ///   1. (α, β) = (1, 0) と (0, 1) を `inv_clarke` で変換する
    /// - **期待値**:
    ///   - (1, 0): u = 1、v = w = −0.5
    ///   - (0, 1): u = 0、v = √3/2、w = −√3/2
    /// - **Verifies**: SPEC-VEC-003
    #[test]
    fn inverse_clarke_restores_phases() {
        let a = inv_clarke(&AlphaBeta {
            alpha: 1.0,
            beta: 0.0,
        });
        assert_near(a.u, 1.0, TOL);
        assert_near(a.v, -0.5, TOL);
        assert_near(a.w, -0.5, TOL);

        let b = inv_clarke(&AlphaBeta {
            alpha: 0.0,
            beta: 1.0,
        });
        assert_near(b.u, 0.0, TOL);
        assert_near(b.v, 3.0_f64.sqrt() / 2.0, TOL);
        assert_near(b.w, -(3.0_f64.sqrt()) / 2.0, TOL);
    }

    /// UT-VEC-06 回転子と同じ向きのベクトルは、どの角度でも d 軸だけの量になる
    ///
    /// - **目的**: Park 変換の式と符号の向きを、代表的な角度で確認する（回転子から見ると、同期して回る量は直流になる）。
    /// - **技法**: 代表値（θ = 0、π/6、π/2、π、−π/2、7π/4）
    /// - **手順**:
    ///   1. 振幅 5・位相 θ の三相平衡の量を Clarke 変換し、角度 θ で `park` に渡す
    ///   2. 同じ量を角度 θ − π/2 で `park` に渡す（回転子が 90° 遅れている）
    /// - **期待値**:
    ///   - 角度 θ: d = 5、q = 0
    ///   - 角度 θ − π/2: d = 0、q = 5（電流が回転子より 90° 進むと q 軸になる）
    /// - **Verifies**: SPEC-VEC-002
    #[test]
    fn park_makes_synchronous_vector_dc() {
        for theta in [
            0.0,
            PI64 / 6.0,
            PI64 / 2.0,
            PI64,
            -PI64 / 2.0,
            7.0 * PI64 / 4.0,
        ] {
            let ab = clarke(&balanced(5.0, theta));

            let dq = park(&ab, &SinCos::new(f32_of(theta)));
            assert_near(dq.d, 5.0, 5.0 * TOL);
            assert_near(dq.q, 0.0, 5.0 * TOL);

            let dq_lag = park(&ab, &SinCos::new(f32_of(theta - PI64 / 2.0)));
            assert_near(dq_lag.d, 0.0, 5.0 * TOL);
            assert_near(dq_lag.q, 5.0, 5.0 * TOL);
        }
    }

    /// UT-VEC-07 Park 変換の逆は dq 軸の量を αβ 軸に戻す
    ///
    /// - **目的**: 逆変換の式と符号の向きを、代表的な角度で確認する。
    /// - **技法**: 代表値（θ = 0、π/2）
    /// - **手順**:
    ///   1. (d, q) = (0, 2) を角度 0 と π/2 で `inv_park` に渡す
    /// - **期待値**:
    ///   - 角度 0: α = 0、β = 2
    ///   - 角度 π/2: α = −2、β = 0
    /// - **Verifies**: SPEC-VEC-003
    #[test]
    fn inverse_park_rotates_back() {
        let dq = Dq { d: 0.0, q: 2.0 };
        let ab0 = inv_park(&dq, &SinCos::new(0.0));
        assert_near(ab0.alpha, 0.0, TOL);
        assert_near(ab0.beta, 2.0, TOL);

        let ab90 = inv_park(&dq, &SinCos::new(f32_of(PI64 / 2.0)));
        assert_near(ab90.alpha, -2.0, 2.0 * TOL);
        assert_near(ab90.beta, 0.0, 2.0 * TOL);
    }

    /// UT-VEC-08 三相 → αβ → dq → αβ → 三相 の往復変換で元の値に戻る
    ///
    /// - **目的**: 変換と逆変換が互いに逆になっていること（式の組み合わせの誤り）を、角度と値を変えて確認する。
    /// - **技法**: 性質のテスト（往復で元に戻る）。角度は −2π〜4π を 0.37 rad 刻み、値は和が 0 の三相の組を 3 通り
    /// - **手順**:
    ///   1. `clarke` → `park` → `inv_park` → `inv_clarke` の順に変換する
    /// - **期待値**:
    ///   - 各相の値が元の値と 1e-5 × 値の大きさ 以内で一致する
    /// - **Verifies**: SPEC-VEC-001, SPEC-VEC-002, SPEC-VEC-003
    #[test]
    fn round_trip_restores_original() {
        let inputs = [
            Abc {
                u: 1.0,
                v: -0.5,
                w: -0.5,
            },
            Abc {
                u: 12.5,
                v: -20.0,
                w: 7.5,
            },
            Abc {
                u: -0.3,
                v: 0.1,
                w: 0.2,
            },
        ];
        for input in inputs {
            let scale = f64::from(abs(input.u).max(abs(input.v)).max(abs(input.w)));
            let mut theta = -2.0 * PI64;
            while theta <= 4.0 * PI64 {
                let sc = SinCos::new(f32_of(theta));
                let out = inv_clarke(&inv_park(&park(&clarke(&input), &sc), &sc));
                assert_near(out.u, f64::from(input.u), scale * TOL);
                assert_near(out.v, f64::from(input.v), scale * TOL);
                assert_near(out.w, f64::from(input.w), scale * TOL);
                theta += 0.37;
            }
        }
    }

    // ---- 電流制御・速度制御 ----

    /// ベクトル制御の制御周期 \[s\]
    const VEC_DT: f32 = 1e-4;

    /// 標準パラメータ（製品と同じ値。`spec/usdm/25_vector_control.yaml`）
    fn vec_cfg() -> VecConfig {
        VecConfig {
            current_kp: 6.0,
            current_ki: 600.0,
            speed_kp: 0.8,
            speed_ki: 5.0,
            iq_max_a: 10.0,
            max_voltage_v: 200.0,
            l_h: 0.005,
            flux_wb: 0.2,
            pole_pairs: 2.0,
        }
    }

    /// UT-VEC-09 初期化とリセットで積分項・速度・前の角度が消え、パラメータは残る
    ///
    /// - **目的**: 異常停止の後に、前の運転の積分項が残って急な電圧を出さないことを確認する。
    /// - **技法**: 初期状態の確認と正常系
    /// - **前提**: `VectorController::new(vec_cfg())` 直後
    /// - **手順**:
    ///   1. 初期状態を確かめる
    ///   2. 電流制御（電圧を制限する大きさ）・速度の算出・速度制御を呼んでから、`reset()` を呼ぶ
    /// - **期待値**:
    ///   - 手順 1・2: 積分項 = 0、速度 = 0、前の角度なし、電圧の制限の記録なし
    ///   - 手順 2: パラメータ（`current_kp` = 6.0）は残る
    /// - **Verifies**: SPEC-VEC-005
    #[test]
    #[allow(clippy::float_cmp)]
    fn init_and_reset_clear_state() {
        let mut vec = VectorController::new(vec_cfg());
        let fresh = vec.clone();
        assert_eq!(vec.speed_hz(), 0.0);
        assert!(!vec.voltage_limited());
        assert_eq!(vec.prev_angle_rad, None);

        let meas = Dq::default();
        vec.current_pi(&Dq { d: 1.0, q: 2.0 }, &meas, 0.0, VEC_DT);
        vec.current_pi(&Dq { d: 0.0, q: 100.0 }, &meas, 0.0, VEC_DT);
        vec.update_speed(1.0, VEC_DT);
        vec.update_speed(1.1, VEC_DT);
        vec.speed_pi(10.0, 0.0, VEC_DT);
        assert!(vec.voltage_limited());
        vec.reset();

        assert_eq!(vec, fresh);
        assert_eq!(vec.config().current_kp, 6.0);
    }

    /// UT-VEC-10 電流制御は 比例 ＋ 積分 で電圧を出し、出した後に積分項を足す
    ///
    /// - **目的**: PI の式と、積分項を足す順序（今の周期の電圧には前の周期までの積分項を使う）を確認する。
    /// - **技法**: 代表値（停止中 ω = 0 で、q 軸の誤差 2 A、d 軸の誤差 −1 A）
    /// - **手順**:
    ///   1. 目標 (0, 2) A、計測 (1, 0) A で `current_pi` を 2 回呼ぶ
    /// - **期待値**:
    ///   - 1 回目: vd = 6.0 × (−1) = −6.0 V、vq = 6.0 × 2 = 12.0 V
    ///   - 積分項は 1 回ごとに d 軸 −0.06 V、q 軸 0.12 V（= 600 × 誤差 × 100 µs）ずつ増える
    ///   - 2 回目: vd = −6.06 V、vq = 12.12 V
    /// - **Verifies**: SPEC-VEC-005
    #[test]
    fn current_pi_adds_proportional_and_integral() {
        let mut vec = VectorController::new(vec_cfg());
        let reference = Dq { d: 0.0, q: 2.0 };
        let meas = Dq { d: 1.0, q: 0.0 };

        let v1 = vec.current_pi(&reference, &meas, 0.0, VEC_DT);
        assert_near(v1.d, -6.0, 1e-5);
        assert_near(v1.q, 12.0, 1e-5);
        assert_near(vec.id_integral_v, -0.06, 1e-6);
        assert_near(vec.iq_integral_v, 0.12, 1e-6);
        assert!(!vec.voltage_limited());

        let v2 = vec.current_pi(&reference, &meas, 0.0, VEC_DT);
        assert_near(v2.d, -6.06, 1e-5);
        assert_near(v2.q, 12.12, 1e-5);
    }

    /// UT-VEC-11 非干渉化で、回転による d 軸・q 軸の電圧の干渉と誘起電圧を打ち消す
    ///
    /// - **目的**: 誤差が 0 でも、回転中は L・鎖交磁束による電圧を前もって出すこと（符号の向き）を確認する。
    /// - **技法**: 代表値（電気角速度 ω = 100π rad/s（50 Hz）、電流 (1, 2) A、誤差 0）
    /// - **手順**:
    ///   1. 目標 = 計測 = (1, 2) A、ω = 100π で `current_pi` を呼ぶ
    /// - **期待値**:
    ///   - vd = −ω × L × iq = −π V
    ///   - vq = ω × (L × id ＋ 鎖交磁束) = 100π × 0.205 ≒ 64.40 V
    ///   - 誤差が 0 なので、積分項は 0 のまま
    /// - **Verifies**: SPEC-VEC-006
    #[test]
    #[allow(clippy::float_cmp)]
    fn decoupling_cancels_cross_terms() {
        let mut vec = VectorController::new(vec_cfg());
        let i = Dq { d: 1.0, q: 2.0 };
        let v = vec.current_pi(&i, &i, f32_of(100.0 * PI64), VEC_DT);
        assert_near(v.d, -PI64, 1e-4);
        assert_near(v.q, 100.0 * PI64 * 0.205, 1e-3);
        assert_eq!(vec.id_integral_v, 0.0);
        assert_eq!(vec.iq_integral_v, 0.0);
    }

    /// UT-VEC-12 電流のステップ応答は、行き過ぎずに目標に収束する
    ///
    /// - **目的**: 製品のゲインで電流制御を閉じたとき、目標の変化に速く・安定に追従し、定常の誤差が残らないことを確認する。
    /// - **技法**: 閉ループのシミュレーション。モータの代わりに、停止中の dq 軸の回路（R = 0.5 Ω、L = 5 mH）を前進オイラー法で 100 µs ごとに積分する
    /// - **手順**:
    ///   1. 目標 (0, 5) A で 200 周期（20 ms）動かす
    /// - **期待値**:
    ///   - q 軸電流は 5 ms で 5 A の 99% 以上に達し、5.05 A を超えない
    ///   - 20 ms で q 軸電流と 5 A の差は 0.001 A 以下、d 軸電流は 0.001 A 以下
    /// - **Verifies**: SPEC-VEC-005
    #[test]
    fn current_step_response_converges() {
        let (r, l) = (0.5_f32, 0.005_f32);
        let mut vec = VectorController::new(vec_cfg());
        let reference = Dq { d: 0.0, q: 5.0 };
        let mut i = Dq::default();
        let mut peak: f32 = 0.0;
        for k in 1..=200 {
            let v = vec.current_pi(&reference, &i, 0.0, VEC_DT);
            i.d += VEC_DT * (v.d - (r * i.d)) / l;
            i.q += VEC_DT * (v.q - (r * i.q)) / l;
            peak = peak.max(i.q);
            if k == 50 {
                assert!(i.q >= 4.95, "5 ms: {}", i.q);
            }
        }
        assert!(peak <= 5.05, "peak {peak}");
        assert_near(i.q, 5.0, 1e-3);
        assert_near(i.d, 0.0, 1e-3);
    }

    /// UT-VEC-13 電圧ベクトルの大きさは上限の円に収まり、向きは変わらない
    ///
    /// - **目的**: 誤差が大きいときも、インバータが出せない電圧を指令しないこと、制限で電圧の向き（電流を流す向き）が変わらないことを確認する。
    /// - **技法**: 境界値分析（上限ちょうど付近）と網羅（誤差の向きを 10° ずつ 36 通り × 大きさ 4 通り）
    /// - **手順**:
    ///   1. 誤差の大きさ 10・33.3・33.4・100 A、向き 0〜350° で、それぞれ新しい制御器の `current_pi` を呼ぶ（ω = 0）
    /// - **期待値**:
    ///   - 電圧の大きさは 200 V × (1 ＋ 1e-6) 以下
    ///   - 比例だけの電圧（6.0 × 誤差）が 200 V を超える組（33.4・100 A）は、大きさがちょうど 200 V（誤差 1e-3 V 以内）で、向きが比例だけの電圧と同じ（外積が大きさの 1e-5 倍以内）。`voltage_limited` = true
    ///   - 超えない組（10・33.3 A）は制限しない（`voltage_limited` = false）
    /// - **Verifies**: SPEC-VEC-007
    #[test]
    fn voltage_stays_inside_circle() {
        for amp in [10.0_f32, 33.3, 33.4, 100.0] {
            for deg in (0..360).step_by(10) {
                let rad = f64::from(deg) * PI64 / 180.0;
                let reference = Dq {
                    d: f32_of(f64::from(amp) * rad.cos()),
                    q: f32_of(f64::from(amp) * rad.sin()),
                };
                let mut vec = VectorController::new(vec_cfg());
                let v = vec.current_pi(&reference, &Dq::default(), 0.0, VEC_DT);
                let mag = f64::from(v.d).hypot(f64::from(v.q));
                assert!(mag <= 200.0 * (1.0 + 1e-6), "{amp} {deg}: {mag}");
                let over = 6.0 * f64::from(amp) > 200.0;
                assert_eq!(vec.voltage_limited(), over, "{amp} {deg}");
                if over {
                    assert!((mag - 200.0).abs() <= 1e-3, "{amp} {deg}: {mag}");
                    let cross = f64::from(v.d) * f64::from(reference.q)
                        - f64::from(v.q) * f64::from(reference.d);
                    assert!(cross.abs() <= 1e-5 * mag * f64::from(amp), "{amp} {deg}");
                }
            }
        }
    }

    /// UT-VEC-14 電圧を制限している間は積分項を増やさず、制限が外れると積分を再開する
    ///
    /// - **目的**: 制限中に積分項がたまり続け（ワインドアップ）、目標を下げた後も大きな電圧が残って行き過ぎるのを防ぐことを確認する。
    /// - **技法**: 状態の変化（制限あり → なし）
    /// - **手順**:
    ///   1. 目標 (0, 2) A で 1 回呼び、積分項を作る
    ///   2. 目標 (0, 100) A で 1000 回呼ぶ（比例だけで 600 V。ずっと制限される）
    ///   3. 目標 (0, 2) A に戻して 1 回呼ぶ
    /// - **期待値**:
    ///   - 手順 2: 積分項は手順 1 の値（q 軸 0.12 V）のまま。`voltage_limited` = true
    ///   - 手順 3: 電圧は手順 1 と同じ 12.0 ＋ 0.12 V で、積分項が再び増える。`voltage_limited` = false
    /// - **Verifies**: SPEC-VEC-008
    #[test]
    #[allow(clippy::float_cmp)]
    fn integral_holds_while_limited() {
        let mut vec = VectorController::new(vec_cfg());
        let small = Dq { d: 0.0, q: 2.0 };
        let big = Dq { d: 0.0, q: 100.0 };
        let meas = Dq::default();

        vec.current_pi(&small, &meas, 0.0, VEC_DT);
        let iq_int = vec.iq_integral_v;
        for _ in 0..1000 {
            vec.current_pi(&big, &meas, 0.0, VEC_DT);
        }
        assert!(vec.voltage_limited());
        assert_eq!(vec.iq_integral_v, iq_int);
        assert_eq!(vec.id_integral_v, 0.0);

        let v = vec.current_pi(&small, &meas, 0.0, VEC_DT);
        assert!(!vec.voltage_limited());
        assert_near(v.q, 12.0 + 0.12, 1e-5);
        assert!(vec.iq_integral_v > iq_int);
    }

    /// UT-VEC-15 回転子の角度の変化から速度を求め、2π をまたいでも正しい
    ///
    /// - **目的**: 角度が 2π から 0 に戻る瞬間に、速度が大きく跳ねないこと（符号と大きさ）と、角度が分からないときに大きな速度を出さないことを確認する。
    /// - **技法**: 代表値と境界値分析（2π をまたぐ・逆転・最初の呼び出し）、無効な入力クラス（NaN）
    /// - **手順**:
    ///   1. 機械角 6.265 rad で呼ぶ（最初の呼び出し）
    ///   2. 機械角を 0.01 rad ずつ増やして 2 回呼ぶ（2 回目は 2π をまたいで 0.0018 rad 付近）
    ///   3. 機械角を 0.005 rad 減らして呼ぶ（逆転）
    ///   4. 機械角 NaN で呼び、続けて 0.003 rad で呼ぶ
    /// - **期待値**:
    ///   - 手順 1: 0 Hz（前の角度がない）
    ///   - 手順 2: どちらも 極対数 2 × 0.01 rad ÷ (2π × 100 µs) ≒ 31.83 Hz（誤差 0.05 Hz 以内）
    ///   - 手順 3: ≒ −15.92 Hz（誤差 0.05 Hz 以内）。`speed_hz()` にも記録される
    ///   - 手順 4: どちらも 0 Hz（前の角度が NaN）
    /// - **Verifies**: SPEC-VEC-011
    #[test]
    #[allow(clippy::float_cmp)]
    fn speed_from_angle_handles_wrap() {
        let mut vec = VectorController::new(vec_cfg());
        let expected = 2.0 * 0.01 / (2.0 * PI64 * 1e-4);
        assert_eq!(vec.update_speed(6.265, VEC_DT), 0.0);
        assert_near(vec.update_speed(6.275, VEC_DT), expected, 0.05);
        let wrapped = 6.285 - f32_of(2.0 * PI64);
        assert_near(vec.update_speed(wrapped, VEC_DT), expected, 0.05);
        assert_near(
            vec.update_speed(wrapped - 0.005, VEC_DT),
            -expected / 2.0,
            0.05,
        );
        assert_near(vec.speed_hz(), -expected / 2.0, 0.05);

        assert_eq!(vec.update_speed(f32::NAN, VEC_DT), 0.0);
        assert_eq!(vec.update_speed(0.003, VEC_DT), 0.0);
    }

    /// UT-VEC-16 速度制御は q 軸電流の目標を上限で制限し、制限中は積分しない
    ///
    /// - **目的**: 速度の誤差が大きい加速中に、過電流しきい値より小さい上限 10 A を超える電流を求めないこと、制限中に積分項がたまらないことを確認する。
    /// - **技法**: 同値分割（制限なし / 正の上限 / 負の上限）
    /// - **手順**:
    ///   1. 目標 15 Hz・計測 10 Hz（誤差 5 Hz）で 1 回呼ぶ
    ///   2. 誤差 +100 Hz で呼ぶ
    ///   3. 誤差 −100 Hz で呼ぶ
    /// - **期待値**:
    ///   - 手順 1: 0.8 × 5 = 4 A、積分項 = 5 × 5 × 100 µs = 0.0025 A
    ///   - 手順 2: 10 A、手順 3: −10 A。どちらも積分項は 0.0025 A のまま
    /// - **Verifies**: SPEC-VEC-013
    #[test]
    #[allow(clippy::float_cmp)]
    fn speed_pi_limits_current() {
        let mut vec = VectorController::new(vec_cfg());
        assert_near(vec.speed_pi(15.0, 10.0, VEC_DT), 4.0, 1e-6);
        assert_near(vec.speed_integral_a, 0.0025, 1e-8);
        assert_eq!(vec.speed_pi(100.0, 0.0, VEC_DT), 10.0);
        assert_eq!(vec.speed_pi(-100.0, 0.0, VEC_DT), -10.0);
        assert_near(vec.speed_integral_a, 0.0025, 1e-8);
    }
    /// UT-VEC-17 ゲインはいつでも、上限の値は `Stop` のときだけ、始めの値より小さい側にだけ変えられる
    ///
    /// - **目的**: 調整の途中の操作で、電流と電圧の上限が要求仕様の値を超えないことを確認する。
    /// - **技法**: 境界値分析（範囲の端とそのすぐ外）、デシジョンテーブル（設定値 × `Stop` か）、異常系（NaN）
    /// - **手順**:
    ///   1. 6 つの設定値ごとに、`Stop` で、最小・最大・最小のすぐ下・最大のすぐ上・NaN を指定する
    ///   2. `Stop` でないときに、範囲の中の値を指定する
    ///   3. 上限の値を下げてから `reset` を呼び、範囲を読む
    /// - **期待値**:
    ///   - 手順 1: 端の値は受け付け、読み出すと同じ値になる。外の値と NaN は断り、前の値のまま
    ///   - 手順 2: 4 つのゲインは受け付け、q 軸電流の上限と電圧の上限は断る
    ///   - 手順 3: 範囲の最大は、起動したときの値のまま
    /// - **Verifies**: SPEC-PARAM-008
    #[test]
    #[allow(clippy::float_cmp)]
    fn param_range_and_condition() {
        let mut vec = VectorController::new(vec_cfg());
        for (id, min, max, stop_only) in [
            (VecParam::CurrentKp, 0.5, 20.0, false),
            (VecParam::CurrentKi, 0.0, 3000.0, false),
            (VecParam::SpeedKp, 0.0, 5.0, false),
            (VecParam::SpeedKi, 0.0, 50.0, false),
            (VecParam::IqMax, 0.5, 10.0, true),
            (VecParam::MaxVoltage, 10.0, 200.0, true),
        ] {
            for ok in [min, max] {
                assert_eq!(vec.set_param(id, ok, true), Ok(()), "{id:?}");
                assert_eq!(vec.param(id), ok, "{id:?}");
            }
            for bad in [min - 0.01, max + 0.01, f32::NAN] {
                let refused = Err(ParamError::OutOfRange);
                assert_eq!(vec.set_param(id, bad, true), refused, "{id:?}");
            }
            assert_eq!(vec.param(id), max, "{id:?}");
            let running = vec.set_param(id, min, false);
            assert_eq!(running == Err(ParamError::NotStopped), stop_only, "{id:?}");
            assert_eq!(running.is_ok(), !stop_only, "{id:?}");
        }
        assert_eq!(vec.set_param(VecParam::IqMax, 2.0, true), Ok(()));
        vec.reset();
        assert_eq!(vec.param(VecParam::IqMax), 2.0);
        assert_eq!(vec.param_range(VecParam::IqMax).max, 10.0);
    }

    /// UT-VEC-18 積分ゲインを変えた瞬間に、出力が飛ばない
    ///
    /// - **目的**: 運転中にゲインを変えても、積分項がたまった分だけ電圧が急に変わることがないと確認する。
    /// - **技法**: 状態の変化の前後の比較
    /// - **手順**:
    ///   1. 電流の誤差 1 A で 100 周期進め、積分項をためる
    ///   2. 誤差 0 A で計算し、`current_ki` を 600 から 3000 に変えて、もう一度計算する
    /// - **期待値**:
    ///   - 2 つの q 軸の電圧は同じ（どちらも、たまった積分項だけ）
    /// - **Verifies**: SPEC-PARAM-008
    #[test]
    #[allow(clippy::float_cmp)]
    fn changing_integral_gain_does_not_jump() {
        let mut vec = VectorController::new(vec_cfg());
        let reference = Dq { d: 0.0, q: 1.0 };
        for _ in 0..100 {
            vec.current_pi(&reference, &Dq::default(), 0.0, VEC_DT);
        }
        let before = vec.current_pi(&reference, &reference, 0.0, VEC_DT);
        assert_eq!(vec.set_param(VecParam::CurrentKi, 3000.0, false), Ok(()));
        let after = vec.current_pi(&reference, &reference, 0.0, VEC_DT);
        assert!(before.q > 1.0);
        assert_eq!(after.q, before.q);
        assert_eq!(vec.current_integral_v().q, before.q);
    }
}
