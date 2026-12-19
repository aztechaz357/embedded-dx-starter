/**
 * @file test_middleware_vec.cpp
 * @brief Middleware 層（control_vec）のコンポーネントテスト（UT-VEC-01〜18）
 *
 * @par テスト対象
 * control_vec.h の数学関数（vec_sincos・vec_magnitude）、座標変換（Clarke / Park と逆変換）、
 * 電流制御（vec_current_pi）・速度の算出（vec_update_speed）・速度制御（vec_speed_pi）。
 * 他層に依存しない純粋ロジックのため、テストダブルは使わない。
 *
 * @par 共通の前提条件
 * - 期待値は標準ライブラリの倍精度の関数（std::sin など）で計算する
 * - 座標変換の比較は、許容誤差 kTol = 1e-5（単精度の計算と正弦・余弦の誤差を含めた幅）
 * - 制御のパラメータは DefaultVecConfig()（製品と同じ値。spec/usdm/25_vector_control.yaml）、制御周期 kVecDt = 100 µs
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

// ---- 電流制御・速度制御 ----

/** @brief ベクトル制御の制御周期 [s] */
constexpr float kVecDt = 1e-4f;

/**
 * @brief 標準パラメータ（製品と同じ値）を返す
 * @return 電流 PI 6.0 V/A・600 V/(A·s)、速度 PI 0.8 A/Hz・5 A/(Hz·s)、iq 上限 10 A、電圧上限 200 V、
 *         L = 5 mH、鎖交磁束 0.2 Wb、極対数 2
 */
VecConfig DefaultVecConfig()
{
    VecConfig cfg{};
    cfg.current_kp = 6.0f;
    cfg.current_ki = 600.0f;
    cfg.speed_kp = 0.8f;
    cfg.speed_ki = 5.0f;
    cfg.iq_max_a = 10.0f;
    cfg.max_voltage_v = 200.0f;
    cfg.l_h = 0.005f;
    cfg.flux_wb = 0.2f;
    cfg.pole_pairs = 2.0f;
    return cfg;
}

/**
 * @brief 電流制御・速度制御のテストフィクスチャ
 *
 * 各テストの前に、標準パラメータで初期化した新しい VecController を用意する。
 */
class VecControlTest : public ::testing::Test {
protected:
    /** @brief vec_ を標準パラメータで初期化する */
    void SetUp() override
    {
        const VecConfig cfg = DefaultVecConfig();
        vec_init(&vec_, &cfg);
    }
    VecController vec_{}; ///< テスト対象のベクトル制御器
};

/**
 * @test UT-VEC-09 初期化とリセットで積分項・速度・前の角度が消え、パラメータは残る
 * @par 目的
 * 異常停止の後に、前の運転の積分項が残って急な電圧を出さないことを確認する。
 * @verifies SPEC-VEC-005
 * @par 技法
 * 初期状態の確認と正常系
 * @pre vec_init 直後（SetUp）
 * @par 手順
 * -# 初期状態を確かめる
 * -# 電流制御（電圧を制限する大きさ）・速度の算出・速度制御を呼んでから、vec_reset を呼ぶ
 * @par 期待値
 * - 手順 1・2: 積分項 = 0、速度 = 0、前の角度なし、電圧の制限の記録なし
 * - 手順 2: パラメータ（current_kp = 6.0）は残る
 */
TEST_F(VecControlTest, InitAndResetClearState)
{
    EXPECT_EQ(vec_.id_integral_v, 0.0f);
    EXPECT_EQ(vec_.iq_integral_v, 0.0f);
    EXPECT_EQ(vec_.speed_integral_a, 0.0f);
    EXPECT_EQ(vec_.speed_hz, 0.0f);
    EXPECT_FALSE(vec_.has_prev_angle);
    EXPECT_FALSE(vec_.voltage_limited);

    const VecDq small{1.0f, 2.0f};
    const VecDq big{0.0f, 100.0f};
    const VecDq meas{0.0f, 0.0f};
    (void)vec_current_pi(&vec_, &small, &meas, 0.0f, kVecDt);
    (void)vec_current_pi(&vec_, &big, &meas, 0.0f, kVecDt);
    (void)vec_update_speed(&vec_, 1.0f, kVecDt);
    (void)vec_update_speed(&vec_, 1.1f, kVecDt);
    (void)vec_speed_pi(&vec_, 10.0f, 0.0f, kVecDt);
    ASSERT_TRUE(vec_.voltage_limited);
    vec_reset(&vec_);

    EXPECT_EQ(vec_.id_integral_v, 0.0f);
    EXPECT_EQ(vec_.iq_integral_v, 0.0f);
    EXPECT_EQ(vec_.speed_integral_a, 0.0f);
    EXPECT_EQ(vec_.speed_hz, 0.0f);
    EXPECT_FALSE(vec_.has_prev_angle);
    EXPECT_FALSE(vec_.voltage_limited);
    EXPECT_FLOAT_EQ(vec_.cfg.current_kp, 6.0f);
}

/**
 * @test UT-VEC-10 電流制御は 比例 ＋ 積分 で電圧を出し、出した後に積分項を足す
 * @par 目的
 * PI の式と、積分項を足す順序（今の周期の電圧には前の周期までの積分項を使う）を確認する。
 * @verifies SPEC-VEC-005
 * @par 技法
 * 代表値（停止中 ω = 0 で、q 軸の誤差 2 A、d 軸の誤差 −1 A）
 * @par 手順
 * -# 目標 (0, 2) A、計測 (1, 0) A で vec_current_pi を 2 回呼ぶ
 * @par 期待値
 * - 1 回目: vd = 6.0 × (−1) = −6.0 V、vq = 6.0 × 2 = 12.0 V
 * - 積分項は 1 回ごとに d 軸 −0.06 V、q 軸 0.12 V（= 600 × 誤差 × 100 µs）ずつ増える
 * - 2 回目: vd = −6.06 V、vq = 12.12 V
 */
TEST_F(VecControlTest, CurrentPiAddsProportionalAndIntegral)
{
    const VecDq ref{0.0f, 2.0f};
    const VecDq meas{1.0f, 0.0f};

    const VecDq v1 = vec_current_pi(&vec_, &ref, &meas, 0.0f, kVecDt);
    EXPECT_NEAR(v1.d, -6.0, 1e-5);
    EXPECT_NEAR(v1.q, 12.0, 1e-5);
    EXPECT_NEAR(vec_.id_integral_v, -0.06, 1e-6);
    EXPECT_NEAR(vec_.iq_integral_v, 0.12, 1e-6);
    EXPECT_FALSE(vec_.voltage_limited);

    const VecDq v2 = vec_current_pi(&vec_, &ref, &meas, 0.0f, kVecDt);
    EXPECT_NEAR(v2.d, -6.06, 1e-5);
    EXPECT_NEAR(v2.q, 12.12, 1e-5);
}

/**
 * @test UT-VEC-11 非干渉化で、回転による d 軸・q 軸の電圧の干渉と誘起電圧を打ち消す
 * @par 目的
 * 誤差が 0 でも、回転中は L・鎖交磁束による電圧を前もって出すこと（符号の向き）を確認する。
 * @verifies SPEC-VEC-006
 * @par 技法
 * 代表値（電気角速度 ω = 100π rad/s（50 Hz）、電流 (1, 2) A、誤差 0）
 * @par 手順
 * -# 目標 = 計測 = (1, 2) A、ω = 100π で vec_current_pi を呼ぶ
 * @par 期待値
 * - vd = −ω × L × iq = −π V
 * - vq = ω × (L × id ＋ 鎖交磁束) = 100π × 0.205 ≒ 64.40 V
 * - 誤差が 0 なので、積分項は 0 のまま
 */
TEST_F(VecControlTest, DecouplingCancelsCrossTerms)
{
    const VecDq i{1.0f, 2.0f};
    const float omega = static_cast<float>(100.0 * kPi);

    const VecDq v = vec_current_pi(&vec_, &i, &i, omega, kVecDt);
    EXPECT_NEAR(v.d, -kPi, 1e-4);
    EXPECT_NEAR(v.q, 100.0 * kPi * 0.205, 1e-3);
    EXPECT_EQ(vec_.id_integral_v, 0.0f);
    EXPECT_EQ(vec_.iq_integral_v, 0.0f);
}

/**
 * @test UT-VEC-12 電流のステップ応答は、行き過ぎずに目標に収束する
 * @par 目的
 * 製品のゲインで電流制御を閉じたとき、目標の変化に速く・安定に追従し、定常の誤差が残らないことを確認する。
 * @verifies SPEC-VEC-005
 * @par 技法
 * 閉ループのシミュレーション。モータの代わりに、停止中の dq 軸の回路（R = 0.5 Ω、L = 5 mH）を
 * 前進オイラー法で 100 µs ごとに積分する
 * @par 手順
 * -# 目標 (0, 5) A で 200 周期（20 ms）動かす
 * @par 期待値
 * - q 軸電流は 5 ms で 5 A の 99% 以上に達し、5.05 A を超えない
 * - 20 ms で q 軸電流と 5 A の差は 0.001 A 以下、d 軸電流は 0.001 A 以下
 */
TEST_F(VecControlTest, CurrentStepResponseConverges)
{
    const float r = 0.5f;
    const float l = 0.005f;
    const VecDq ref{0.0f, 5.0f};
    VecDq i{0.0f, 0.0f};
    float peak = 0.0f;

    for (int k = 1; k <= 200; ++k) {
        const VecDq v = vec_current_pi(&vec_, &ref, &i, 0.0f, kVecDt);
        i.d += kVecDt * (v.d - (r * i.d)) / l;
        i.q += kVecDt * (v.q - (r * i.q)) / l;
        peak = std::fmax(peak, i.q);
        if (k == 50) {
            EXPECT_GE(i.q, 4.95f);
        }
    }
    EXPECT_LE(peak, 5.05f);
    EXPECT_NEAR(i.q, 5.0, 1e-3);
    EXPECT_NEAR(i.d, 0.0, 1e-3);
}

/**
 * @test UT-VEC-13 電圧ベクトルの大きさは上限の円に収まり、向きは変わらない
 * @par 目的
 * 誤差が大きいときも、インバータが出せない電圧を指令しないこと、制限で電圧の向き（電流を流す向き）が変わらないことを確認する。
 * @verifies SPEC-VEC-007
 * @par 技法
 * 境界値分析（上限ちょうど付近）と網羅（誤差の向きを 10° ずつ 36 通り × 大きさ 4 通り）
 * @par 手順
 * -# 誤差の大きさ 10・33.3・33.4・100 A、向き 0〜350° で、それぞれ新しい制御器の vec_current_pi を呼ぶ（ω = 0）
 * @par 期待値
 * - 電圧の大きさは 200 V × (1 ＋ 1e-6) 以下
 * - 比例だけの電圧（6.0 × 誤差）が 200 V を超える組（33.4・100 A）は、大きさがちょうど 200 V（誤差 1e-3 V 以内）で、
 *   向きが比例だけの電圧と同じ（外積が大きさの 1e-5 倍以内）。voltage_limited = true
 * - 超えない組（10・33.3 A）は制限しない（voltage_limited = false）
 */
TEST_F(VecControlTest, VoltageStaysInsideCircle)
{
    const VecConfig cfg = DefaultVecConfig();
    for (const float amp : {10.0f, 33.3f, 33.4f, 100.0f}) {
        for (int deg = 0; deg < 360; deg += 10) {
            const double rad = deg * kPi / 180.0;
            const VecDq ref{static_cast<float>(amp * std::cos(rad)),
                            static_cast<float>(amp * std::sin(rad))};
            const VecDq meas{0.0f, 0.0f};
            VecController vec{};
            vec_init(&vec, &cfg);

            const VecDq v = vec_current_pi(&vec, &ref, &meas, 0.0f, kVecDt);
            const double mag = std::hypot(v.d, v.q);
            EXPECT_LE(mag, 200.0 * (1.0 + 1e-6)) << amp << " " << deg;
            const bool over = (6.0 * amp) > 200.0;
            EXPECT_EQ(vec.voltage_limited, over) << amp << " " << deg;
            if (over) {
                EXPECT_NEAR(mag, 200.0, 1e-3);
                const double cross =
                    (static_cast<double>(v.d) * ref.q) - (static_cast<double>(v.q) * ref.d);
                EXPECT_LE(std::fabs(cross), 1e-5 * mag * amp) << amp << " " << deg;
            }
        }
    }
}

/**
 * @test UT-VEC-14 電圧を制限している間は積分項を増やさず、制限が外れると積分を再開する
 * @par 目的
 * 制限中に積分項がたまり続け（ワインドアップ）、目標を下げた後も大きな電圧が残って行き過ぎるのを防ぐことを確認する。
 * @verifies SPEC-VEC-008
 * @par 技法
 * 状態の変化（制限あり → なし）
 * @par 手順
 * -# 目標 (0, 2) A で 1 回呼び、積分項を作る
 * -# 目標 (0, 100) A で 1000 回呼ぶ（比例だけで 600 V。ずっと制限される）
 * -# 目標 (0, 2) A に戻して 1 回呼ぶ
 * @par 期待値
 * - 手順 2: 積分項は手順 1 の値（q 軸 0.12 V）のまま。voltage_limited = true
 * - 手順 3: 電圧は手順 1 と同じ 12.0 ＋ 0.12 V で、積分項が再び増える。voltage_limited = false
 */
TEST_F(VecControlTest, IntegralHoldsWhileLimited)
{
    const VecDq small{0.0f, 2.0f};
    const VecDq big{0.0f, 100.0f};
    const VecDq meas{0.0f, 0.0f};

    (void)vec_current_pi(&vec_, &small, &meas, 0.0f, kVecDt);
    const float iq_int = vec_.iq_integral_v;
    for (int k = 0; k < 1000; ++k) {
        (void)vec_current_pi(&vec_, &big, &meas, 0.0f, kVecDt);
    }
    EXPECT_TRUE(vec_.voltage_limited);
    EXPECT_EQ(vec_.iq_integral_v, iq_int);
    EXPECT_EQ(vec_.id_integral_v, 0.0f);

    const VecDq v = vec_current_pi(&vec_, &small, &meas, 0.0f, kVecDt);
    EXPECT_FALSE(vec_.voltage_limited);
    EXPECT_NEAR(v.q, 12.0 + 0.12, 1e-5);
    EXPECT_GT(vec_.iq_integral_v, iq_int);
}

/**
 * @test UT-VEC-15 回転子の角度の変化から速度を求め、2π をまたいでも正しい
 * @par 目的
 * 角度が 2π から 0 に戻る瞬間に、速度が大きく跳ねないこと（符号と大きさ）と、角度が分からないときに
 * 大きな速度を出さないことを確認する。
 * @verifies SPEC-VEC-011
 * @par 技法
 * 代表値と境界値分析（2π をまたぐ・逆転・最初の呼び出し）、無効な入力クラス（NaN）
 * @par 手順
 * -# 機械角 6.265 rad で呼ぶ（最初の呼び出し）
 * -# 機械角を 0.01 rad ずつ増やして 2 回呼ぶ（2 回目は 2π をまたいで 0.0018 rad 付近）
 * -# 機械角を 0.005 rad 減らして呼ぶ（逆転）
 * -# 機械角 NaN で呼び、続けて 0.003 rad で呼ぶ
 * @par 期待値
 * - 手順 1: 0 Hz（前の角度がない）
 * - 手順 2: どちらも 極対数 2 × 0.01 rad ÷ (2π × 100 µs) ≒ 31.83 Hz（誤差 0.05 Hz 以内）
 * - 手順 3: ≒ −15.92 Hz（誤差 0.05 Hz 以内）。speed_hz にも記録される
 * - 手順 4: どちらも 0 Hz（前の角度が NaN）
 */
TEST_F(VecControlTest, SpeedFromAngleHandlesWrap)
{
    const float two_pi = static_cast<float>(2.0 * kPi);
    const double expected = 2.0 * 0.01 / (2.0 * kPi * 1e-4);

    EXPECT_EQ(vec_update_speed(&vec_, 6.265f, kVecDt), 0.0f);
    EXPECT_NEAR(vec_update_speed(&vec_, 6.275f, kVecDt), expected, 0.05);
    const float wrapped = 6.285f - two_pi;
    EXPECT_NEAR(vec_update_speed(&vec_, wrapped, kVecDt), expected, 0.05);
    EXPECT_NEAR(vec_update_speed(&vec_, wrapped - 0.005f, kVecDt), -expected / 2.0, 0.05);
    EXPECT_NEAR(vec_.speed_hz, -expected / 2.0, 0.05);

    EXPECT_EQ(vec_update_speed(&vec_, std::numeric_limits<float>::quiet_NaN(), kVecDt), 0.0f);
    EXPECT_EQ(vec_update_speed(&vec_, 0.003f, kVecDt), 0.0f);
}

/**
 * @test UT-VEC-16 速度制御は q 軸電流の目標を上限で制限し、制限中は積分しない
 * @par 目的
 * 速度の誤差が大きい加速中に、過電流しきい値より小さい上限 10 A を超える電流を求めないこと、
 * 制限中に積分項がたまらないことを確認する。
 * @verifies SPEC-VEC-013
 * @par 技法
 * 同値分割（制限なし / 正の上限 / 負の上限）
 * @par 手順
 * -# 目標 15 Hz・計測 10 Hz（誤差 5 Hz）で 1 回呼ぶ
 * -# 誤差 +100 Hz で呼ぶ
 * -# 誤差 −100 Hz で呼ぶ
 * @par 期待値
 * - 手順 1: 0.8 × 5 = 4 A、積分項 = 5 × 5 × 100 µs = 0.0025 A
 * - 手順 2: 10 A、手順 3: −10 A。どちらも積分項は 0.0025 A のまま
 */
TEST_F(VecControlTest, SpeedPiLimitsCurrent)
{
    EXPECT_NEAR(vec_speed_pi(&vec_, 15.0f, 10.0f, kVecDt), 4.0, 1e-6);
    EXPECT_NEAR(vec_.speed_integral_a, 0.0025, 1e-8);
    EXPECT_EQ(vec_speed_pi(&vec_, 100.0f, 0.0f, kVecDt), 10.0f);
    EXPECT_EQ(vec_speed_pi(&vec_, -100.0f, 0.0f, kVecDt), -10.0f);
    EXPECT_NEAR(vec_.speed_integral_a, 0.0025, 1e-8);
}

/**
 * @test UT-VEC-17 ゲインはいつでも、上限の値は STOP のときだけ、始めの値より小さい側にだけ変えられる
 * @par 目的
 * 調整の途中の操作で、電流と電圧の上限が要求仕様の値を超えないことを確認する。
 * @verifies SPEC-PARAM-008
 * @par 技法
 * 境界値分析（範囲の端とそのすぐ外）、デシジョンテーブル（設定値 × STOP か）、異常系（NaN・知らない番号）
 * @par 手順
 * -# 6 つの設定値ごとに、STOP で、最小・最大・最小のすぐ下・最大のすぐ上・NaN を指定する
 * -# STOP でないときに、範囲の中の値を指定する
 * -# 知らない番号を指定する
 * @par 期待値
 * - 手順 1: 端の値は受け付け、読み出すと同じ値になる。外の値と NaN は断り、前の値のまま
 * - 手順 2: 4 つのゲインは受け付け、q 軸電流の上限と電圧の上限は断る
 * - 手順 3: 断る。読み出すと 0
 */
TEST_F(VecControlTest, ParamRangeAndCondition)
{
    const struct {
        VecParam id;
        float min;
        float max;
        bool stop_only;
    } cases[] = {
        {VEC_PARAM_CURRENT_KP, 0.5f, 20.0f, false},  {VEC_PARAM_CURRENT_KI, 0.0f, 3000.0f, false},
        {VEC_PARAM_SPEED_KP, 0.0f, 5.0f, false},     {VEC_PARAM_SPEED_KI, 0.0f, 50.0f, false},
        {VEC_PARAM_IQ_MAX, 0.5f, 10.0f, true},       {VEC_PARAM_MAX_VOLTAGE, 10.0f, 200.0f, true},
    };
    for (const auto &c : cases) {
        EXPECT_EQ(vec_set_param(&vec_, c.id, c.min, true), PARAM_OK) << c.id;
        EXPECT_EQ(vec_get_param(&vec_, c.id), c.min) << c.id;
        EXPECT_EQ(vec_set_param(&vec_, c.id, c.max, true), PARAM_OK) << c.id;
        for (const float bad : {c.min - 0.01f, c.max + 0.01f, std::nanf("")}) {
            EXPECT_EQ(vec_set_param(&vec_, c.id, bad, true), PARAM_OUT_OF_RANGE) << c.id;
        }
        EXPECT_EQ(vec_get_param(&vec_, c.id), c.max) << c.id;
        EXPECT_EQ(vec_set_param(&vec_, c.id, c.min, false),
                  c.stop_only ? PARAM_NOT_STOPPED : PARAM_OK)
            << c.id;
    }
    const auto unknown = static_cast<VecParam>(6);
    EXPECT_NE(vec_set_param(&vec_, unknown, 0.0f, true), PARAM_OK);
    EXPECT_NE(vec_set_param(&vec_, unknown, 1.0f, true), PARAM_OK);
    EXPECT_EQ(vec_get_param(&vec_, unknown), 0.0f);
}

/**
 * @test UT-VEC-18 積分ゲインを変えた瞬間に、出力が飛ばない
 * @par 目的
 * 運転中にゲインを変えても、積分項がたまった分だけ電圧が急に変わることがないと確認する。
 * @verifies SPEC-PARAM-008
 * @par 技法
 * 状態の変化の前後の比較
 * @par 手順
 * -# 電流の誤差 1 A で 100 周期進め、積分項をためる
 * -# 誤差 0 A で計算し、current_ki を 600 から 3000 に変えて、もう一度計算する
 * @par 期待値
 * - 2 つの q 軸の電圧は同じ（どちらも、たまった積分項だけ）
 */
TEST_F(VecControlTest, ChangingIntegralGainDoesNotJump)
{
    const VecDq ref{0.0f, 1.0f};
    const VecDq zero{0.0f, 0.0f};
    for (int i = 0; i < 100; ++i) {
        (void)vec_current_pi(&vec_, &ref, &zero, 0.0f, kVecDt);
    }
    const VecDq before = vec_current_pi(&vec_, &ref, &ref, 0.0f, kVecDt);
    ASSERT_EQ(vec_set_param(&vec_, VEC_PARAM_CURRENT_KI, 3000.0f, false), PARAM_OK);
    const VecDq after = vec_current_pi(&vec_, &ref, &ref, 0.0f, kVecDt);
    EXPECT_GT(before.q, 1.0f);
    EXPECT_FLOAT_EQ(after.q, before.q);
}

}  // namespace
