//! # inv_library — \[Library\] 共通の数学関数と定数
//!
//! Application 層・Middleware 層・HAL 層から使う。どの層にも依存しない純粋な計算だけを置く（`#![no_std]`・外部依存ゼロ）。
//! 正弦・平方根などは `core` の範囲で自前で計算する（`f32::sin` などは `std` 側のため）。
//! C 言語版（`lib_math.c`）と同じ定数・同じ順序で計算し、結果をビット単位で一致させる（SPEC-SIM-004）。
//!
//! Trace: SPEC-ARCH-003（`no_std`）
#![cfg_attr(not(test), no_std)]

/// 円周率 π（C 版の `LIB_PI` = 3.1415927f と同じ値）
pub const PI: f32 = core::f32::consts::PI;
/// 2π（C 版の 6.2831855f と同じ値）
pub const TWO_PI: f32 = core::f32::consts::TAU;
/// π/2（C 版の 1.5707964f と同じ値）
pub const HALF_PI: f32 = core::f32::consts::FRAC_PI_2;
/// 1/√3
pub const INV_SQRT3: f32 = 0.577_350_26;
/// √3/2
pub const SQRT3_HALF: f32 = 0.866_025_4;
/// 1/(2π)（C 版の 0.15915494f と同じ値）
const INV_TWO_PI: f32 = 0.159_154_94;

/// [`sin`] が受け付ける角度の絶対値の上限 \[rad\]（これを超える角度と NaN では0 を返す）
pub const ANGLE_LIMIT_RAD: f32 = 1024.0;

/// 倍精度の絶対値（NaN は NaN のまま）
///
/// Trace: SPEC-PROT-010
pub const fn abs_f64(x: f64) -> f64 {
    if x < 0.0 {
        -x
    } else {
        x
    }
}

/// 絶対値（NaN は NaN のまま）
///
/// Trace: SPEC-VEC-004, SPEC-PROT-010
pub const fn abs(x: f32) -> f32 {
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
///
/// Trace: SPEC-VEC-004
pub fn wrap_pi(x: f32) -> f32 {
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
///
/// Trace: SPEC-VEC-004
pub fn sin(x: f32) -> f32 {
    // 範囲外と NaN は 0（比較が偽になる NaN もここで除く）
    if abs(x) <= ANGLE_LIMIT_RAD {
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
/// 相対誤差は、1.18e-38 以上で 1e-6 以下（それより小さい非正規化数では精度が落ちる）。
/// `x` が 0 以下のときと NaN のときは 0、無限大のときは無限大を返す。
///
/// Trace: SPEC-VEC-004
pub fn sqrt(x: f32) -> f32 {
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

/// 平方根の前に値を移す段（しきい値、かける値、√x にかける値）。C 版の `lib_sqrtf` の 6 つの `if` と同じ順
const BIG_STEPS: [(f32, f32, f32); 6] = [
    (1.844_674_4e19, 5.421_011e-20, 4_294_967_296.0),
    (4_294_967_296.0, 2.328_306_4e-10, 65_536.0),
    (65_536.0, 1.525_878_9e-5, 256.0),
    (256.0, 0.003_906_25, 16.0),
    (16.0, 0.062_5, 4.0),
    (4.0, 0.25, 2.0),
];

/// 小さな値を移す段（しきい値、かける値、√x にかける値）。C 版の `lib_sqrtf` の 7 つの `if` と同じ順
const SMALL_STEPS: [(f32, f32, f32); 7] = [
    (5.421_011e-20, 1.844_674_4e19, 2.328_306_4e-10),
    (2.328_306_4e-10, 4_294_967_296.0, 1.525_878_9e-5),
    (1.525_878_9e-5, 65_536.0, 0.003_906_25),
    (0.003_906_25, 256.0, 0.062_5),
    (0.062_5, 16.0, 0.25),
    (0.25, 4.0, 0.5),
    (1.0, 4.0, 0.5),
];

#[cfg(test)]
mod tests {
    //! 共通ライブラリのコンポーネントテスト（UT-LIB-01〜05。C 版の `test_library_math.cpp` と同じケース）
    //!
    //! 期待値は標準ライブラリの倍精度で計算する。

    use super::*;

    /// `actual` と `expected` の差が `tol` 以下であることを確かめる
    fn assert_near(actual: f64, expected: f64, tol: f64, x: f32) {
        assert!(
            (actual - expected).abs() <= tol,
            "x = {x}: expected {expected}, got {actual} (tol {tol})"
        );
    }

    /// UT-LIB-01 絶対値は符号だけを外し、NaN は NaN のまま返す
    ///
    /// - **目的**: 過電流の判定が NaN を異常とみなせるよう、絶対値が NaN を隠さないことを確認する。
    /// - **技法**: 同値分割（正・負・0・無限大・NaN）
    /// - **手順**:
    ///   1. 2.5、−2.5、0、−∞、NaN の絶対値を、単精度と倍精度で求める
    /// - **期待値**:
    ///   - 2.5、2.5、0、∞、NaN
    /// - **Verifies**: SPEC-VEC-004, SPEC-PROT-010
    #[test]
    #[allow(clippy::float_cmp)]
    fn abs_keeps_magnitude_and_nan() {
        assert_eq!(abs(2.5), 2.5);
        assert_eq!(abs(-2.5), 2.5);
        assert_eq!(abs(0.0), 0.0);
        assert_eq!(abs(f32::NEG_INFINITY), f32::INFINITY);
        assert!(abs(f32::NAN).is_nan());
        assert_eq!(abs_f64(2.5), 2.5);
        assert_eq!(abs_f64(-2.5), 2.5);
        assert_eq!(abs_f64(0.0), 0.0);
        assert_eq!(abs_f64(f64::NEG_INFINITY), f64::INFINITY);
        assert!(abs_f64(f64::NAN).is_nan());
    }

    /// UT-LIB-02 角度は、同じ向きを表す −π〜π の値に戻る
    ///
    /// - **目的**: 何回転分の角度を渡しても、向きが変わらずに −π〜π に収まることを確認する。
    /// - **技法**: 計算式との一致（−20〜20 rad を 0.01 rad 刻み）
    /// - **手順**:
    ///   1. 各角度を戻し、元の角度と正弦・余弦を比べる
    /// - **期待値**:
    ///   - 絶対値が π 以下で、正弦・余弦が元の角度と一致する（誤差 1e-5 以内）
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    fn wrap_pi_keeps_direction() {
        for i in -2000_i16..=2000 {
            let x = f32::from(i) * 0.01;
            let r = wrap_pi(x);
            assert!(r.abs() <= PI, "x = {x}");
            assert_near(f64::from(r).sin(), f64::from(x).sin(), 1e-5, x);
            assert_near(f64::from(r).cos(), f64::from(x).cos(), 1e-5, x);
        }
    }

    /// UT-LIB-03 正弦は −4π〜4π で誤差 1e-5 以下になる
    ///
    /// - **目的**: `std` を使わない正弦が、座標変換に足りる精度を持つことを確認する。
    /// - **技法**: 計算式との一致（4π を 1000 等分）
    /// - **手順**:
    ///   1. −4π〜4π の正弦を求め、倍精度の標準関数と比べる
    /// - **期待値**:
    ///   - 誤差 1e-5 以下
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    fn sin_matches_reference() {
        for i in -1000_i16..=1000 {
            let x = f32::from(i) * (4.0 * PI / 1000.0);
            assert_near(f64::from(sin(x)), f64::from(x).sin(), 1e-5, x);
        }
    }

    /// UT-LIB-04 正弦は、上限を超える角度と NaN では 0 を返す
    ///
    /// - **目的**: 範囲外の角度で、整数への変換がおかしな値を作らないことを確認する。
    /// - **技法**: 境界値分析（[`ANGLE_LIMIT_RAD`] とその次の値）・特別な値
    /// - **手順**:
    ///   1. ±上限、上限の次の値、∞、NaN の正弦を求める
    /// - **期待値**:
    ///   - ±上限では標準関数と一致する（誤差 2e-4 以内）。ほかは 0
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    #[allow(clippy::float_cmp)]
    fn sin_rejects_out_of_range() {
        for x in [ANGLE_LIMIT_RAD, -ANGLE_LIMIT_RAD] {
            assert_near(f64::from(sin(x)), f64::from(x).sin(), 2e-4, x);
        }
        let next = f32::from_bits(ANGLE_LIMIT_RAD.to_bits() + 1);
        for x in [next, -next, f32::INFINITY, f32::NAN] {
            assert_eq!(sin(x), 0.0, "x = {x}");
        }
    }

    /// UT-LIB-05 平方根は f32 の通常の数の全範囲で正しく、0 以下と NaN では 0 を返す
    ///
    /// - **目的**: 電圧・電流の大きさの計算が、極端な値でも壊れないことを確認する。
    /// - **技法**: 計算式との一致（通常の数のべき乗の全範囲 × 3 つの仮数）・特別な値
    /// - **手順**:
    ///   1. 2^−126〜2^127 の 1 倍・1.3 倍・1.9 倍の平方根を求める
    ///   2. 0、負の値、NaN、∞ の平方根を求める
    /// - **期待値**:
    ///   - 手順 1: 相対誤差 1e-6 以下
    ///   - 手順 2: 0、0、0、∞
    /// - **Verifies**: SPEC-VEC-004
    #[test]
    #[allow(clippy::float_cmp)]
    fn sqrt_covers_full_range() {
        for e in -126..=127 {
            for mantissa in [1.0_f32, 1.3, 1.9] {
                let x = mantissa * 2.0_f32.powi(e);
                let expected = f64::from(x).sqrt();
                assert_near(f64::from(sqrt(x)), expected, expected * 1e-6, x);
            }
        }
        assert_eq!(sqrt(0.0), 0.0);
        assert_eq!(sqrt(-1.0), 0.0);
        assert_eq!(sqrt(f32::NAN), 0.0);
        assert_eq!(sqrt(f32::INFINITY), f32::INFINITY);
    }
}
