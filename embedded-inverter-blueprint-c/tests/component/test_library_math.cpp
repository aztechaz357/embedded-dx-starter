/**
 * @file test_library_math.cpp
 * @brief 共通ライブラリ（lib_math）のコンポーネントテスト（UT-LIB-01〜05）
 *
 * @par テスト対象
 * lib_math.h の絶対値・角度の戻し・正弦・平方根。どの層からも使えるよう、どの層にも依存しない。
 *
 * @par テスト構成
 * layer_library だけをリンクする（ほかの層が見えないことも保証する）。期待値は標準ライブラリの倍精度で計算する。
 *
 * @par テスト技法
 * 計算式との一致、境界値分析（角度の上限・折り返し）、特別な値（NaN・無限大・0・負の値）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "lib_math.h"

namespace {

/** @brief 円周率（倍精度） */
constexpr double kPi = 3.14159265358979323846;
/** @brief NaN */
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
/** @brief 無限大 */
constexpr float kInf = std::numeric_limits<float>::infinity();

/**
 * @test UT-LIB-01 絶対値は符号だけを外し、NaN は NaN のまま返す
 * @par 目的
 * 過電流の判定が NaN を異常とみなせるよう、絶対値が NaN を隠さないことを確認する。
 * @verifies SPEC-VEC-004, SPEC-PROT-010
 * @par 技法
 * 同値分割（正・負・0・無限大・NaN）
 * @par 手順
 * -# 2.5、−2.5、0、−∞、NaN の絶対値を求める
 * @par 期待値
 * - 2.5、2.5、0、∞、NaN
 */
TEST(LibMath, AbsKeepsMagnitudeAndNaN)
{
    EXPECT_EQ(lib_absf(2.5f), 2.5f);
    EXPECT_EQ(lib_absf(-2.5f), 2.5f);
    EXPECT_EQ(lib_absf(0.0f), 0.0f);
    EXPECT_EQ(lib_absf(-kInf), kInf);
    EXPECT_TRUE(std::isnan(lib_absf(kNaN)));
}

/**
 * @test UT-LIB-02 角度は、同じ向きを表す −π〜π の値に戻る
 * @par 目的
 * 何回転分の角度を渡しても、向きが変わらずに −π〜π に収まることを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 計算式との一致（−20〜20 rad を 0.01 rad 刻み）
 * @par 手順
 * -# 各角度を戻し、元の角度と正弦・余弦を比べる
 * @par 期待値
 * - 絶対値が π 以下で、正弦・余弦が元の角度と一致する（誤差 1e-5 以内）
 */
TEST(LibMath, WrapPiKeepsDirection)
{
    for (int i = -2000; i <= 2000; ++i) {
        const float x = static_cast<float>(i) * 0.01f;
        const float r = lib_wrap_pi(x);
        EXPECT_LE(std::fabs(r), LIB_PI) << x;
        EXPECT_NEAR(std::sin(static_cast<double>(r)), std::sin(static_cast<double>(x)), 1e-5) << x;
        EXPECT_NEAR(std::cos(static_cast<double>(r)), std::cos(static_cast<double>(x)), 1e-5) << x;
    }
}

/**
 * @test UT-LIB-03 正弦は −4π〜4π で誤差 1e-5 以下になる
 * @par 目的
 * math.h を使わない正弦が、座標変換に足りる精度を持つことを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 計算式との一致（4π を 1000 等分）
 * @par 手順
 * -# −4π〜4π の正弦を求め、倍精度の標準関数と比べる
 * @par 期待値
 * - 誤差 1e-5 以下
 */
TEST(LibMath, SinMatchesReference)
{
    for (int i = -1000; i <= 1000; ++i) {
        const float x = static_cast<float>(static_cast<double>(i) * 4.0 * kPi / 1000.0);
        EXPECT_NEAR(lib_sinf(x), std::sin(static_cast<double>(x)), 1e-5) << x;
    }
}

/**
 * @test UT-LIB-04 正弦は、上限を超える角度と NaN では 0 を返す
 * @par 目的
 * 範囲外の角度で、整数への変換が桁あふれ（未定義動作）を起こさないことを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 境界値分析（LIB_ANGLE_LIMIT_RAD とその次の値）・特別な値
 * @par 手順
 * -# ±上限、上限の次の値、∞、NaN の正弦を求める
 * @par 期待値
 * - ±上限では標準関数と一致する（誤差 2e-4 以内）。ほかは 0
 */
TEST(LibMath, SinRejectsOutOfRange)
{
    const float limit = LIB_ANGLE_LIMIT_RAD;
    EXPECT_NEAR(lib_sinf(limit), std::sin(static_cast<double>(limit)), 2e-4);
    EXPECT_NEAR(lib_sinf(-limit), std::sin(-static_cast<double>(limit)), 2e-4);
    EXPECT_EQ(lib_sinf(std::nextafter(limit, kInf)), 0.0f);
    EXPECT_EQ(lib_sinf(-std::nextafter(limit, kInf)), 0.0f);
    EXPECT_EQ(lib_sinf(kInf), 0.0f);
    EXPECT_EQ(lib_sinf(kNaN), 0.0f);
}

/**
 * @test UT-LIB-05 平方根は float の通常の数の全範囲で正しく、0 以下と NaN では 0 を返す
 * @par 目的
 * 電圧・電流の大きさの計算が、極端な値でも壊れないことを確認する。
 * @verifies SPEC-VEC-004
 * @par 技法
 * 計算式との一致（通常の数のべき乗の全範囲 × 3 つの仮数）・特別な値
 * @par 手順
 * -# 2^−126〜2^127 の 1 倍・1.3 倍・1.9 倍の平方根を求める
 * -# 0、負の値、NaN、∞ の平方根を求める
 * @par 期待値
 * - 手順 1: 相対誤差 1e-6 以下
 * - 手順 2: 0、0、0、∞
 */
TEST(LibMath, SqrtCoversFullRange)
{
    for (int e = -126; e <= 127; ++e) {
        for (const float mantissa : {1.0f, 1.3f, 1.9f}) {
            const float x = std::ldexp(mantissa, e);
            const double expected = std::sqrt(static_cast<double>(x));
            EXPECT_NEAR(lib_sqrtf(x), expected, expected * 1e-6) << x;
        }
    }
    EXPECT_EQ(lib_sqrtf(0.0f), 0.0f);
    EXPECT_EQ(lib_sqrtf(-1.0f), 0.0f);
    EXPECT_EQ(lib_sqrtf(kNaN), 0.0f);
    EXPECT_EQ(lib_sqrtf(kInf), kInf);
}

}  // namespace
