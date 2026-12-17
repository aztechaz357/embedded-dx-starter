/**
 * @file test_middleware_vec.cpp
 * @brief ミドルウェア層（control_vec）の単体テスト（UT-VEC-01〜08）
 *
 * @par テスト対象
 * control_vec.h の数学関数（vec_sincos・vec_magnitude）と座標変換（Clarke / Park と逆変換）。
 * 他層に依存しない純粋ロジックのため、テストダブルは使わない。
 *
 * @par 共通の前提条件
 * - 期待値は標準ライブラリの倍精度の関数（std::sin など）で計算する
 * - 座標変換の比較は、許容誤差 kTol = 1e-5（単精度の計算と正弦・余弦の誤差を含めた幅）
 *
 * @par テスト技法
 * 代表値（よく知られた角度）と、往復変換で元に戻るかを確かめる性質のテスト。
 * テストケース ID はテスト設計書と対応する。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "control_vec.h"

namespace {

/** @brief 座標変換の比較に許す誤差 */
constexpr double kTol = 1e-5;
/** @brief 円周率（倍精度） */
constexpr double kPi = 3.14159265358979323846;

/**
 * @brief 振幅 amp・電気角 theta の三相平衡の量を作る
 * @param amp   振幅
 * @param theta U 相の位相 [rad]
 * @return u = amp cos θ、v = amp cos(θ − 2π/3)、w = amp cos(θ + 2π/3)
 */
VecAbc Balanced(double amp, double theta)
{
    VecAbc abc{};
    abc.u = static_cast<float>(amp * std::cos(theta));
    abc.v = static_cast<float>(amp * std::cos(theta - (2.0 * kPi / 3.0)));
    abc.w = static_cast<float>(amp * std::cos(theta + (2.0 * kPi / 3.0)));
    return abc;
}

// ---- 数学関数 ----

/**
 * @test UT-VEC-01 正弦・余弦の誤差は −4π〜4π で 1e-5 以下
 * @par 目的
 * 標準ライブラリを使わずに計算した正弦・余弦が、ベクトル制御で使う角度の範囲（電気角 0〜4π と負の角度）で十分正確なことを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 範囲の全体を細かく刻んだ網羅（折り返しの境界 ±π/2・±π を含む）
 * @par 手順
 * -# −4π〜4π を 0.001 rad 刻みで vec_sincos を呼ぶ
 * @par 期待値
 * - std::sin・std::cos との差がすべて 1e-5 以下
 */
TEST(VecMathTest, SinCosAreAccurateWithinFourPi)
{
    double worst = 0.0;
    for (double x = -4.0 * kPi; x <= 4.0 * kPi; x += 0.001) {
        const float xf = static_cast<float>(x);
        const VecSinCos sc = vec_sincos(xf);
        const double es = std::fabs(static_cast<double>(sc.sin_v) - std::sin(static_cast<double>(xf)));
        const double ec = std::fabs(static_cast<double>(sc.cos_v) - std::cos(static_cast<double>(xf)));
        worst = std::fmax(worst, std::fmax(es, ec));
    }
    EXPECT_LE(worst, 1e-5);
}

/**
 * @test UT-VEC-02 範囲外の角度と NaN では 0 を返し、上限ちょうどは計算する
 * @par 目的
 * 角度を −π〜π に戻す処理が、異常な入力で整数に収まらない商を作ったり NaN を出したりしないことを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 境界値分析（上限 1024 rad ちょうど・上限超え）と無効な入力クラス（NaN・無限大）
 * @par 手順
 * -# vec_sincos を ±1024、±1025、NaN、±∞ で呼ぶ
 * @par 期待値
 * - ±1024 rad: std::sin・std::cos との差が 1e-3 以下（大きな角度は float の丸めで精度が落ちる）
 * - ±1025 rad・NaN・±∞: 正弦・余弦とも 0
 */
TEST(VecMathTest, OutOfRangeAngleReturnsZero)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (const float x : {1024.0f, -1024.0f}) {
        const VecSinCos sc = vec_sincos(x);
        EXPECT_NEAR(sc.sin_v, std::sin(static_cast<double>(x)), 1e-3);
        EXPECT_NEAR(sc.cos_v, std::cos(static_cast<double>(x)), 1e-3);
    }
    for (const float x : {1025.0f, -1025.0f, nan, inf, -inf}) {
        const VecSinCos sc = vec_sincos(x);
        EXPECT_EQ(sc.sin_v, 0.0f);
        EXPECT_EQ(sc.cos_v, 0.0f);
    }
}

/**
 * @test UT-VEC-03 ベクトルの大きさを相対誤差 1e-6 以下で求め、NaN では 0、範囲を超えると無限大を返す
 * @par 目的
 * 電圧・電流ベクトルの大きさが、小さな値から float の最大値付近まで正しく求まることを確認する
 * （平方根の前に値を 1〜4 に移す、すべての分岐を通る値を選ぶ）。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 同値分割（2 乗の和が 1 以上 / 1 未満 / 0.25 未満）と境界値分析（float の最大値付近・最小の正規化数付近・0）、
 * 無効な入力クラス（NaN・範囲超え）
 * @par 手順
 * -# vec_magnitude を (3, 4)、(0, 200)、(0.4472, 0)、(1e-3, 0)、(1.1e-19, 0)、(1.8e19, 0)、(1.2e19, 1.2e19) で呼ぶ
 * -# vec_magnitude を (0, 0)、(NaN, 1)、(1e20, 0) で呼ぶ
 * @par 期待値
 * - 手順 1: std::hypot との相対誤差が 1e-6 以下（(3, 4) → 5、(0, 200) → 200 はちょうど）
 * - 手順 2: 0、0、無限大
 */
TEST(VecMathTest, MagnitudeIsAccurate)
{
    const VecDq inputs[] = {
        {3.0f, 4.0f},     {0.0f, 200.0f},   {0.4472f, 0.0f},      {1e-3f, 0.0f},
        {1.1e-19f, 0.0f}, {1.8e19f, 0.0f},  {1.2e19f, 1.2e19f},
    };
    for (const VecDq &v : inputs) {
        const double expected = std::hypot(static_cast<double>(v.d), static_cast<double>(v.q));
        EXPECT_LE(std::fabs(static_cast<double>(vec_magnitude(&v)) - expected) / expected, 1e-6)
            << v.d << " " << v.q;
    }
    const VecDq v345{3.0f, 4.0f};
    const VecDq v200{0.0f, 200.0f};
    EXPECT_EQ(vec_magnitude(&v345), 5.0f);
    EXPECT_EQ(vec_magnitude(&v200), 200.0f);

    const VecDq zero{0.0f, 0.0f};
    const VecDq nan{std::numeric_limits<float>::quiet_NaN(), 1.0f};
    const VecDq huge{1e20f, 0.0f};
    EXPECT_EQ(vec_magnitude(&zero), 0.0f);
    EXPECT_EQ(vec_magnitude(&nan), 0.0f);
    EXPECT_EQ(vec_magnitude(&huge), std::numeric_limits<float>::infinity());
}

// ---- 座標変換 ----

/**
 * @test UT-VEC-04 Clarke 変換は三相平衡の量を振幅を保って αβ 軸に移す
 * @par 目的
 * U 相の向きが α 軸、位相が 90° 進んだ向きが β 軸になること（式と符号の向き）を確認する。
 * @verifies SPEC-VEC-001
 * @par 技法
 * 代表値（位相 0°・90°・振幅 10）
 * @par 手順
 * -# 位相 0°（u = 1、v = w = −0.5）を vec_clarke で変換する
 * -# 振幅 10・位相 90° の三相平衡の量を vec_clarke で変換する
 * @par 期待値
 * - 0°: α = 1、β = 0
 * - 90°: α = 0、β = 10（振幅を保つ）
 */
TEST(VecTransformTest, ClarkeKeepsAmplitude)
{
    const VecAbc a0{1.0f, -0.5f, -0.5f};
    const VecAlphaBeta ab0 = vec_clarke(&a0);
    EXPECT_NEAR(ab0.alpha, 1.0, kTol);
    EXPECT_NEAR(ab0.beta, 0.0, kTol);

    const VecAbc a90 = Balanced(10.0, kPi / 2.0);
    const VecAlphaBeta ab90 = vec_clarke(&a90);
    EXPECT_NEAR(ab90.alpha, 0.0, 10.0 * kTol);
    EXPECT_NEAR(ab90.beta, 10.0, 10.0 * kTol);
}

/**
 * @test UT-VEC-05 Clarke 変換の逆は αβ 軸の量を三相に戻す
 * @par 目的
 * 逆変換の式と符号の向き（V 相が β の正の向き）を確認する。
 * @verifies SPEC-VEC-003
 * @par 技法
 * 代表値（α 軸・β 軸の単位ベクトル）
 * @par 手順
 * -# (α, β) = (1, 0) と (0, 1) を vec_inv_clarke で変換する
 * @par 期待値
 * - (1, 0): u = 1、v = w = −0.5
 * - (0, 1): u = 0、v = √3/2、w = −√3/2
 */
TEST(VecTransformTest, InverseClarkeRestoresPhases)
{
    const VecAlphaBeta a{1.0f, 0.0f};
    const VecAbc abc_a = vec_inv_clarke(&a);
    EXPECT_NEAR(abc_a.u, 1.0, kTol);
    EXPECT_NEAR(abc_a.v, -0.5, kTol);
    EXPECT_NEAR(abc_a.w, -0.5, kTol);

    const VecAlphaBeta b{0.0f, 1.0f};
    const VecAbc abc_b = vec_inv_clarke(&b);
    EXPECT_NEAR(abc_b.u, 0.0, kTol);
    EXPECT_NEAR(abc_b.v, std::sqrt(3.0) / 2.0, kTol);
    EXPECT_NEAR(abc_b.w, -std::sqrt(3.0) / 2.0, kTol);
}

/**
 * @test UT-VEC-06 回転子と同じ向きのベクトルは、どの角度でも d 軸だけの量になる
 * @par 目的
 * Park 変換の式と符号の向きを、代表的な角度で確認する（回転子から見ると、同期して回る量は直流になる）。
 * @verifies SPEC-VEC-002
 * @par 技法
 * 代表値（θ = 0、π/6、π/2、π、−π/2、7π/4）
 * @par 手順
 * -# 振幅 5・位相 θ の三相平衡の量を Clarke 変換し、角度 θ で vec_park に渡す
 * -# 同じ量を角度 θ − π/2 で vec_park に渡す（回転子が 90° 遅れている）
 * @par 期待値
 * - 角度 θ: d = 5、q = 0
 * - 角度 θ − π/2: d = 0、q = 5（電流が回転子より 90° 進むと q 軸になる）
 */
TEST(VecTransformTest, ParkMakesSynchronousVectorDc)
{
    for (const double theta : {0.0, kPi / 6.0, kPi / 2.0, kPi, -kPi / 2.0, 7.0 * kPi / 4.0}) {
        const VecAbc abc = Balanced(5.0, theta);
        const VecAlphaBeta ab = vec_clarke(&abc);

        const VecSinCos sc = vec_sincos(static_cast<float>(theta));
        const VecDq dq = vec_park(&ab, &sc);
        EXPECT_NEAR(dq.d, 5.0, 5.0 * kTol) << theta;
        EXPECT_NEAR(dq.q, 0.0, 5.0 * kTol) << theta;

        const VecSinCos lag = vec_sincos(static_cast<float>(theta - (kPi / 2.0)));
        const VecDq dq_lag = vec_park(&ab, &lag);
        EXPECT_NEAR(dq_lag.d, 0.0, 5.0 * kTol) << theta;
        EXPECT_NEAR(dq_lag.q, 5.0, 5.0 * kTol) << theta;
    }
}

/**
 * @test UT-VEC-07 Park 変換の逆は dq 軸の量を αβ 軸に戻す
 * @par 目的
 * 逆変換の式と符号の向きを、代表的な角度で確認する。
 * @verifies SPEC-VEC-003
 * @par 技法
 * 代表値（θ = 0、π/2）
 * @par 手順
 * -# (d, q) = (0, 2) を角度 0 と π/2 で vec_inv_park に渡す
 * @par 期待値
 * - 角度 0: α = 0、β = 2
 * - 角度 π/2: α = −2、β = 0
 */
TEST(VecTransformTest, InverseParkRotatesBack)
{
    const VecDq dq{0.0f, 2.0f};
    const VecSinCos sc0 = vec_sincos(0.0f);
    const VecAlphaBeta ab0 = vec_inv_park(&dq, &sc0);
    EXPECT_NEAR(ab0.alpha, 0.0, kTol);
    EXPECT_NEAR(ab0.beta, 2.0, kTol);

    const VecSinCos sc90 = vec_sincos(static_cast<float>(kPi / 2.0));
    const VecAlphaBeta ab90 = vec_inv_park(&dq, &sc90);
    EXPECT_NEAR(ab90.alpha, -2.0, 2.0 * kTol);
    EXPECT_NEAR(ab90.beta, 0.0, 2.0 * kTol);
}

/**
 * @test UT-VEC-08 三相 → αβ → dq → αβ → 三相 の往復変換で元の値に戻る
 * @par 目的
 * 変換と逆変換が互いに逆になっていること（式の組み合わせの誤り）を、角度と値を変えて確認する。
 * @verifies SPEC-VEC-001 SPEC-VEC-002 SPEC-VEC-003
 * @par 技法
 * 性質のテスト（往復で元に戻る）。角度は −2π〜4π を 0.37 rad 刻み、値は和が 0 の三相の組を 3 通り
 * @par 手順
 * -# vec_clarke → vec_park → vec_inv_park → vec_inv_clarke の順に変換する
 * @par 期待値
 * - 各相の値が元の値と 1e-5 × 値の大きさ 以内で一致する
 */
TEST(VecTransformTest, RoundTripRestoresOriginal)
{
    const VecAbc inputs[] = {
        {1.0f, -0.5f, -0.5f},
        {12.5f, -20.0f, 7.5f},
        {-0.3f, 0.1f, 0.2f},
    };
    for (const VecAbc &in : inputs) {
        const double scale = std::fmax(std::fabs(in.u), std::fmax(std::fabs(in.v), std::fabs(in.w)));
        for (double theta = -2.0 * kPi; theta <= 4.0 * kPi; theta += 0.37) {
            const VecSinCos sc = vec_sincos(static_cast<float>(theta));
            const VecAlphaBeta ab = vec_clarke(&in);
            const VecDq dq = vec_park(&ab, &sc);
            const VecAlphaBeta ab2 = vec_inv_park(&dq, &sc);
            const VecAbc out = vec_inv_clarke(&ab2);
            EXPECT_NEAR(out.u, in.u, scale * kTol) << theta;
            EXPECT_NEAR(out.v, in.v, scale * kTol) << theta;
            EXPECT_NEAR(out.w, in.w, scale * kTol) << theta;
        }
    }
}

}  // namespace
