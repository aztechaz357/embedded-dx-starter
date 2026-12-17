//! ベクトル制御の座標変換（Clarke / Park と逆変換）と、その計算に使う数学関数
//!
//! - 変換は振幅を保つ形とする（三相の振幅と、αβ 軸・dq 軸のベクトルの大きさが等しい）。
//! - 角度 θ は電気角 \[rad\] で、U 相の巻線の向きから回転の向きに測る。
//! - 正弦・余弦・平方根は `core` の範囲で自前で計算する（`f32::sin` などは `std` 側のため。SPEC-ARCH-003）。
//! - C 版（`control_vec.c`）と同じ単精度・同じ定数・同じ順序で計算し、シミュレーションの CSV を一致させる
//!   （SPEC-SIM-004）。式を変えるときは両方を同時に変え、`just parity` で確かめる。

/// 円周率 π（C 版の `VEC_PI` = 3.1415927f と同じ値）
pub const PI: f32 = core::f32::consts::PI;
/// 2π（C 版の 6.2831855f と同じ値）
const TWO_PI: f32 = core::f32::consts::TAU;
/// π/2（C 版の 1.5707964f と同じ値）
const HALF_PI: f32 = core::f32::consts::FRAC_PI_2;
/// 1/√3
const INV_SQRT3: f32 = 0.577_350_26;
/// √3/2
const SQRT3_HALF: f32 = 0.866_025_4;
/// 1/(2π)（C 版の 0.15915494f と同じ値）
const INV_TWO_PI: f32 = 0.159_154_94;

/// [`SinCos::new`] が受け付ける角度の絶対値の上限 \[rad\]（これを超える角度と NaN では正弦・余弦とも 0 にする）
pub const ANGLE_LIMIT_RAD: f32 = 1024.0;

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
        let cos = if absf(theta) <= ANGLE_LIMIT_RAD {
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

/// 絶対値（`no_std` 対応の自前実装）
const fn absf(x: f32) -> f32 {
    if x < 0.0 {
        -x
    } else {
        x
    }
}

/// −π/2〜π/2 の角度の正弦を、11 次までのテイラー多項式で計算する
///
/// 誤差は (π/2)^13 / 13! ≒ 6e-8 以下（f32 の丸めを除く）。
fn sin_poly(r: f32) -> f32 {
    let r2 = r * r;
    let mut p: f32 = -2.505_210_8e-8; // −1/11!
    p = (p * r2) + 2.755_731_9e-6; // 1/9!
    p = (p * r2) - 1.984_127e-4; // −1/7!
    p = (p * r2) + 8.333_334e-3; // 1/5!
    p = (p * r2) - 1.666_666_7e-1; // −1/3!
    p = (p * r2) + 1.0;
    p * r
}

/// 角度を −π〜π に戻す
///
/// 2π で割った商を 0 に向けて整数に切り捨て、その回数だけ 2π を引いてから（−2π〜2π になる）、
/// 外れた側に 2π を 1 回足すか引く。`x` は |x| ≤ [`ANGLE_LIMIT_RAD`] であること（C 版で商を int に収めるため）。
fn wrap_pi(x: f32) -> f32 {
    let turns = x * INV_TWO_PI;
    let n = turns as i32;
    let mut r = x - ((n as f32) * TWO_PI);
    if r > PI {
        r -= TWO_PI;
    } else if r < -PI {
        r += TWO_PI;
    }
    r
}

/// 正弦（−π〜π に戻し、−π/2〜π/2 に折り返してから多項式で計算する）
///
/// |x| が [`ANGLE_LIMIT_RAD`] を超えるときと NaN のときは 0 を返す。
fn sin(x: f32) -> f32 {
    // 範囲外と NaN は 0（比較が偽になる NaN もここで除く）
    if absf(x) <= ANGLE_LIMIT_RAD {
        let mut r = wrap_pi(x);
        // sin(π − r) = sin r で −π/2〜π/2 に折り返す
        if r > HALF_PI {
            r = PI - r;
        } else if r < -HALF_PI {
            r = -PI - r;
        }
        sin_poly(r)
    } else {
        0.0
    }
}

/// 平方根
///
/// 2 の偶数乗をかけて値 m を 1〜4 に移し（√x = s × √m。2 のべき乗をかけるので誤差は出ない）、
/// √m 以上の値 (m + 1) / 2 から始めてニュートン法を 5 回行う（繰り返しの回数は一定）。
/// `x` が 0 以下のときと NaN のときは 0、無限大のときは無限大を返す。
fn sqrt(x: f32) -> f32 {
    if x > f32::MAX {
        x // 無限大
    } else if x > 0.0 {
        sqrt_positive(x)
    } else {
        0.0
    }
}

/// 正の有限な値の平方根（[`sqrt`] の本体）
fn sqrt_positive(x: f32) -> f32 {
    let mut m = x;
    let mut s: f32 = 1.0;
    // 大きな値を 4 未満に移す（2^64 ・ 2^32 ・…・ 2^2 で割る）
    for (big, inv_big, root) in BIG_STEPS {
        if m >= big {
            m *= inv_big;
            s *= root;
        }
    }
    // 小さな値を 1 以上に移す（2^64 ・ 2^32 ・…・ 2^2 をかけ、最後にもう一度 4 をかける）
    for (small, inv_small, inv_root) in SMALL_STEPS {
        if m < small {
            m *= inv_small;
            s *= inv_root;
        }
    }
    let mut g = 0.5 * (m + 1.0);
    for _ in 0..5 {
        g = 0.5 * (g + (m / g));
    }
    s * g
}

/// 平方根の前に値を移す段（しきい値、かける値、√x にかける値）。C 版の `vec_sqrtf` の 6 つの `if` と同じ順
const BIG_STEPS: [(f32, f32, f32); 6] = [
    (1.844_674_4e19, 5.421_011e-20, 4_294_967_296.0),
    (4_294_967_296.0, 2.328_306_4e-10, 65_536.0),
    (65_536.0, 1.525_878_9e-5, 256.0),
    (256.0, 0.003_906_25, 16.0),
    (16.0, 0.062_5, 4.0),
    (4.0, 0.25, 2.0),
];

/// 小さな値を移す段（しきい値、かける値、√x にかける値）。C 版の `vec_sqrtf` の 7 つの `if` と同じ順
const SMALL_STEPS: [(f32, f32, f32); 7] = [
    (5.421_011e-20, 1.844_674_4e19, 2.328_306_4e-10),
    (2.328_306_4e-10, 4_294_967_296.0, 1.525_878_9e-5),
    (1.525_878_9e-5, 65_536.0, 0.003_906_25),
    (0.003_906_25, 256.0, 0.062_5),
    (0.062_5, 16.0, 0.25),
    (0.25, 4.0, 0.5),
    (1.0, 4.0, 0.5),
];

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

#[cfg(test)]
mod tests {
    //! ベクトル制御の座標変換と数学関数の単体テスト（UT-VEC-01〜08。C 版の `test_middleware_vec.cpp` と同じケース）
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
            let scale = f64::from(absf(input.u).max(absf(input.v)).max(absf(input.w)));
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
}
