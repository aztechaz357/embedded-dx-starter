/**
 * @file test_middleware_vf.cpp
 * @brief Middleware 層（control_vf）のコンポーネントテスト（UT-MW-01〜24）
 *
 * @par テスト対象
 * control_vf.h の加減速ランプ（vf_ramp_step）・V/f 演算（vf_calc_voltage）・
 * 過電流判定（vf_is_overcurrent）・過電流の連続 N 回判定器（oc_filter_*、N = OC_TRIP_COUNT = 3）。他層に依存しない純粋ロジックのため、テストダブルは使わない。
 *
 * @par 共通の前提条件
 * - パラメータ: v_per_hz = 4.0 V/Hz、max_voltage_v = 200 V、accel_rate_hz_s = 50 Hz/s、
 *   oc_threshold_a = 15 A（DefaultConfig()）
 * - 周期 kDt = 0.01 s（1 周期のランプ幅は 0.5 Hz）
 * - 浮動小数の比較は EXPECT_FLOAT_EQ（4 ULP 以内）
 *
 * @par テスト技法
 * 同値分割と境界値分析（docs/design/test-design.md の 4.1 節）。
 * テストケース ID・要求 ID（REQ-xx）はテスト設計書と対応する。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <limits>

#include "control_vf.h"

namespace {

/** @brief テストの制御周期 [s]（1 周期のランプ幅 = 50 Hz/s × 0.01 s = 0.5 Hz） */
constexpr float kDt = 0.01f;

/**
 * @brief 標準パラメータ（製品の main.c と同じ値）を返す
 * @return v_per_hz = 4.0、max_voltage_v = 200.0、accel_rate_hz_s = 50.0、oc_threshold_a = 15.0
 */
VfConfig DefaultConfig()
{
    VfConfig cfg{};
    cfg.v_per_hz = 4.0f;
    cfg.max_voltage_v = 200.0f;
    cfg.accel_rate_hz_s = 50.0f;
    cfg.oc_threshold_a = 15.0f;
    cfg.oc_trip_count = OC_TRIP_COUNT;
    return cfg;
}

/**
 * @brief control_vf のテストフィクスチャ
 *
 * 各テストの前に、標準パラメータで初期化した新しい VfController を用意する（テスト間で状態を共有しない）。
 */
class VfTest : public ::testing::Test {
protected:
    /** @brief cfg_ に標準パラメータを設定し、vf_ を vf_init で初期化する */
    void SetUp() override
    {
        cfg_ = DefaultConfig();
        vf_init(&vf_, &cfg_);
    }
    VfConfig cfg_{};     ///< テストで使うパラメータ
    VfController vf_{};  ///< テスト対象の V/f 制御器
};

// ---- 初期化 ----

/**
 * @test UT-MW-01 初期化直後は周波数・目標とも 0 Hz
 * @par 目的
 * 起動直後に出力周波数が 0 Hz であること（意図しない出力が出ないこと）を確認する。
 * @verifies SPEC-CMD-001
 * @par 技法
 * 初期状態の確認
 * @pre vf_init 直後（SetUp）
 * @par 期待値
 * - vf_get_freq_hz = 0.0
 * - target_hz = 0.0
 */
TEST_F(VfTest, InitStartsAtZero)
{
    EXPECT_FLOAT_EQ(vf_get_freq_hz(&vf_), 0.0f);
    EXPECT_FLOAT_EQ(vf_.target_hz, 0.0f);
}

// ---- ランプ上昇 ----

/**
 * @test UT-MW-02 加速ランプは 1 周期に accel_rate × dt だけ増える
 * @par 目的
 * 加速レート 50 Hz/s が周期 0.01 s あたり 0.5 Hz の増分として正しく反映されることを確認する。
 * @verifies SPEC-VF-005
 * @par 技法
 * 同値分割（目標までの残差 > 1 周期の幅）
 * @pre 周波数 0 Hz、目標 50 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 2 回呼ぶ
 * @par 期待値
 * - 1 回目の戻り値 = 0.5 Hz
 * - 2 回目の戻り値 = 1.0 Hz
 */
TEST_F(VfTest, RampUpIncreasesByAccelRateTimesDt)
{
    vf_set_target(&vf_, 50.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.5f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 1.0f);
}

/**
 * @test UT-MW-03 加速ランプは目標を行き過ぎない
 * @par 目的
 * 目標までの残差が 1 周期の幅より小さいとき、目標ちょうどで止まる（オーバーシュートしない）ことを確認する。
 * @verifies SPEC-VF-007
 * @par 技法
 * 境界値分析（残差 0.3 Hz < 幅 0.5 Hz）
 * @pre 周波数 0 Hz、目標 0.3 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 1 回呼ぶ
 * @par 期待値
 * - 戻り値 = 0.3 Hz（0.5 Hz にならない）
 */
TEST_F(VfTest, RampUpDoesNotOvershootTarget)
{
    vf_set_target(&vf_, 0.3f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.3f);
}

/**
 * @test UT-MW-04 加速を続けると目標周波数に到達して保持する
 * @par 目的
 * 0 → 50 Hz の加速（理論上 100 周期 = 1.0 s）で目標に到達し、その後も目標を保つことを確認する。
 * @verifies SPEC-VF-005 SPEC-VF-007
 * @par 技法
 * 正常系（長時間の繰り返し）
 * @pre 周波数 0 Hz、目標 50 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 120 回呼ぶ（到達に必要な 100 回より多い）
 * @par 期待値
 * - vf_get_freq_hz = 50.0 Hz（浮動小数の誤差が蓄積しても目標でクランプされる）
 */
TEST_F(VfTest, RampUpReachesTargetAfterOneSecond)
{
    vf_set_target(&vf_, 50.0f);
    for (int i = 0; i < 120; ++i) {
        vf_ramp_step(&vf_, kDt);
    }
    EXPECT_FLOAT_EQ(vf_get_freq_hz(&vf_), 50.0f);
}

// ---- ランプ下降 ----

/**
 * @test UT-MW-05 減速ランプは 1 周期に accel_rate × dt だけ減る
 * @par 目的
 * 停止指令後の減速が加速と同じレート（0.5 Hz/周期）で行われることを確認する。
 * @verifies SPEC-VF-006
 * @par 技法
 * 同値分割（目標までの残差 > 1 周期の幅）
 * @pre 周波数 10 Hz（構造体に直接設定）、目標 0 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 1 回呼ぶ
 * @par 期待値
 * - 戻り値 = 9.5 Hz
 */
TEST_F(VfTest, RampDownDecreasesByAccelRateTimesDt)
{
    vf_.freq_hz = 10.0f;
    vf_set_target(&vf_, 0.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 9.5f);
}

/**
 * @test UT-MW-06 減速ランプは目標を下回らない
 * @par 目的
 * 残差が 1 周期の幅より小さいとき、0 Hz ちょうどで止まる（負の周波数にならない）ことを確認する。
 * @verifies SPEC-VF-007
 * @par 技法
 * 境界値分析（残差 0.2 Hz < 幅 0.5 Hz）
 * @pre 周波数 0.2 Hz（構造体に直接設定）、目標 0 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 1 回呼ぶ
 * @par 期待値
 * - 戻り値 = 0.0 Hz（−0.3 Hz にならない）
 */
TEST_F(VfTest, RampDownDoesNotUndershootTarget)
{
    vf_.freq_hz = 0.2f;
    vf_set_target(&vf_, 0.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.0f);
}

/**
 * @test UT-MW-07 目標に到達済みならランプは周波数を変えない
 * @par 目的
 * 定速運転中（周波数 = 目標）にランプ処理が周波数を変化させないことを確認する。
 * @verifies SPEC-VF-008
 * @par 技法
 * 同値分割（残差 = 0）
 * @pre 周波数 30 Hz（構造体に直接設定）、目標 30 Hz
 * @par 手順
 * -# vf_ramp_step(kDt) を 1 回呼ぶ
 * @par 期待値
 * - 戻り値 = 30.0 Hz
 */
TEST_F(VfTest, RampHoldsWhenAtTarget)
{
    vf_.freq_hz = 30.0f;
    vf_set_target(&vf_, 30.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 30.0f);
}

/**
 * @test UT-MW-08 リセットで周波数・目標が 0 に戻り、パラメータは保持される
 * @par 目的
 * 過電流トリップ時・異常リセット時に呼ばれる vf_reset が、運転状態だけを消して設定値を壊さないことを確認する。
 * @verifies SPEC-PROT-005
 * @par 技法
 * 正常系
 * @pre 目標 50 Hz で 1 周期運転済み（周波数 0.5 Hz）
 * @par 手順
 * -# vf_reset を呼ぶ
 * @par 期待値
 * - vf_get_freq_hz = 0.0、target_hz = 0.0
 * - cfg.v_per_hz = 4.0（パラメータは保持）
 */
TEST_F(VfTest, ResetClearsFrequencyAndTarget)
{
    vf_set_target(&vf_, 50.0f);
    vf_ramp_step(&vf_, kDt);
    vf_reset(&vf_);
    EXPECT_FLOAT_EQ(vf_get_freq_hz(&vf_), 0.0f);
    EXPECT_FLOAT_EQ(vf_.target_hz, 0.0f);
    EXPECT_FLOAT_EQ(vf_.cfg.v_per_hz, 4.0f);  // パラメータは保持
}

// ---- V/f 一定制御・電圧クリップ ----

/**
 * @test UT-MW-09 比例領域では電圧 = V/f 比 × 周波数
 * @par 目的
 * V/f 一定制御の基本式（V = 4.0 × f）を確認する。
 * @verifies SPEC-VF-001
 * @par 技法
 * 同値分割（比例領域の代表値）
 * @par 手順
 * -# vf_calc_voltage(cfg, 25 Hz) を呼ぶ
 * @par 期待値
 * - 戻り値 = 100.0 V
 */
TEST_F(VfTest, VoltageIsProportionalToFrequency)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 25.0f), 100.0f);
}

/**
 * @test UT-MW-10 電圧は上限 max_voltage_v でクリップされる
 * @par 目的
 * 出力電圧が上限 200 V を超えないこと（境界ちょうどと上限超えの両方）を確認する。
 * @verifies SPEC-VF-002
 * @par 技法
 * 境界値分析（50 Hz → ちょうど 200 V）・同値分割（80 Hz → 上限超え）
 * @par 手順
 * -# vf_calc_voltage(cfg, 50 Hz) を呼ぶ
 * -# vf_calc_voltage(cfg, 80 Hz) を呼ぶ
 * @par 期待値
 * - どちらも 200.0 V（80 Hz でも 320 V にならない）
 */
TEST_F(VfTest, VoltageIsClippedAtMax)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 50.0f), 200.0f);
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 80.0f), 200.0f);
}

/**
 * @test UT-MW-11 負の周波数では電圧は 0 V にクリップされる
 * @par 目的
 * 異常な入力（負の周波数）でも負の電圧指令を出さないことを確認する（防御的設計）。
 * @verifies SPEC-VF-003
 * @par 技法
 * 同値分割（無効な入力クラス）
 * @par 手順
 * -# vf_calc_voltage(cfg, −10 Hz) を呼ぶ
 * @par 期待値
 * - 戻り値 = 0.0 V（−40 V にならない）
 */
TEST_F(VfTest, VoltageIsClippedAtZeroForNegativeFrequency)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, -10.0f), 0.0f);
}

// ---- 過電流判定（正負の絶対値） ----

/**
 * @test UT-MW-12 正方向の過電流を検出する
 * @par 目的
 * しきい値 15 A をわずかに超える正の電流で過電流と判定することを確認する。
 * @verifies SPEC-PROT-002
 * @par 技法
 * 境界値分析（しきい値 + 0.1 A）
 * @par 手順
 * -# vf_is_overcurrent(cfg, 15.1 A) を呼ぶ
 * @par 期待値
 * - true
 */
TEST_F(VfTest, OvercurrentPositive)
{
    EXPECT_TRUE(vf_is_overcurrent(&cfg_, 15.1f));
}

/**
 * @test UT-MW-13 負方向の過電流も検出する
 * @par 目的
 * 電流は交流のため符号付きで計測される。絶対値で判定し、負の過電流も見逃さないことを確認する。
 * @verifies SPEC-PROT-002
 * @par 技法
 * 境界値分析（−しきい値 − 0.1 A）
 * @par 手順
 * -# vf_is_overcurrent(cfg, −15.1 A) を呼ぶ
 * @par 期待値
 * - true
 */
TEST_F(VfTest, OvercurrentNegative)
{
    EXPECT_TRUE(vf_is_overcurrent(&cfg_, -15.1f));
}

/**
 * @test UT-MW-14 しきい値以内（しきい値ちょうどを含む）は過電流ではない
 * @par 目的
 * 判定が「>」（しきい値ちょうどは正常）であること、正常範囲で誤トリップしないことを確認する。
 * @verifies SPEC-PROT-002
 * @par 技法
 * 境界値分析（±14.9 A：境界の内側、±15.0 A：境界ちょうど）
 * @par 手順
 * -# vf_is_overcurrent を 14.9、−14.9、15.0、−15.0 A で呼ぶ
 * @par 期待値
 * - すべて false
 */
TEST_F(VfTest, NoOvercurrentWithinThreshold)
{
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, 14.9f));
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, -14.9f));
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, 15.0f));  // しきい値ちょうどは正常
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, -15.0f));
}

/**
 * @test UT-MW-15 電流が NaN のときは過電流と判定する
 * @par 目的
 * 電流が分からないときに、正常とみなして運転を続けないこと（安全側に倒すこと）を確認する。
 * @verifies SPEC-PROT-010
 * @par 技法
 * 同値分割（無効な入力クラス）
 * @par 手順
 * -# vf_is_overcurrent(cfg, NaN) を呼ぶ
 * @par 期待値
 * - true
 */
TEST_F(VfTest, NanCurrentIsOvercurrent)
{
    EXPECT_TRUE(vf_is_overcurrent(&cfg_, std::numeric_limits<float>::quiet_NaN()));
}

// ---- 過電流の連続 N 回判定器（N = OC_TRIP_COUNT = 3） ----

/**
 * @brief 判定器に同じ判定を n 回入れ、最後の戻り値を返す
 * @param filter      判定器
 * @param overcurrent 入れる判定
 * @param n           回数（1 以上）
 * @return 最後の oc_filter_update の戻り値
 */
bool UpdateTimes(OcFilter *filter, bool overcurrent, unsigned int n)
{
    bool tripped = false;
    for (unsigned int i = 0U; i < n; ++i) {
        tripped = oc_filter_update(filter, OC_TRIP_COUNT, overcurrent);
    }
    return tripped;
}

/**
 * @test UT-MW-16 過電流が N − 1 回連続してもトリップしない
 * @par 目的
 * 1〜2 周期だけの計測ノイズで FAULT にならないことを確認する。
 * @verifies SPEC-PROT-011
 * @par 技法
 * 境界値分析（連続 N − 1 = 2 回：境界の内側）
 * @pre oc_filter_reset 直後（連続の数 0）
 * @par 手順
 * -# oc_filter_update(過電流) を 2 回呼ぶ
 * @par 期待値
 * - どちらの戻り値も false
 * - 連続の数 = 2
 */
TEST(OcFilterTest, DoesNotTripBeforeNConsecutive)
{
    OcFilter filter{};
    oc_filter_reset(&filter);
    EXPECT_FALSE(oc_filter_update(&filter, OC_TRIP_COUNT, true));
    EXPECT_FALSE(oc_filter_update(&filter, OC_TRIP_COUNT, true));
    EXPECT_EQ(oc_filter_get_count(&filter), 2U);
}

/**
 * @test UT-MW-17 過電流が N 回連続したらトリップし、続けて入れてもトリップを保つ
 * @par 目的
 * N（= 3）回目の連続でトリップすることと、連続の数が N で飽和して桁あふれしないことを確認する。
 * @verifies SPEC-PROT-011
 * @par 技法
 * 境界値分析（連続 N = 3 回：境界ちょうど、N + 1 = 4 回：境界の外側）
 * @pre oc_filter_reset 直後（連続の数 0）
 * @par 手順
 * -# oc_filter_update(過電流) を 3 回呼ぶ
 * -# さらに 1 回呼ぶ
 * @par 期待値
 * - 手順 1: 3 回目の戻り値 = true、連続の数 = 3
 * - 手順 2: 戻り値 = true、連続の数 = 3 のまま（飽和）
 */
TEST(OcFilterTest, TripsOnNConsecutiveAndSaturates)
{
    OcFilter filter{};
    oc_filter_reset(&filter);
    EXPECT_TRUE(UpdateTimes(&filter, true, OC_TRIP_COUNT));
    EXPECT_EQ(oc_filter_get_count(&filter), OC_TRIP_COUNT);
    EXPECT_TRUE(oc_filter_update(&filter, OC_TRIP_COUNT, true));
    EXPECT_EQ(oc_filter_get_count(&filter), OC_TRIP_COUNT);
}

/**
 * @test UT-MW-18 途中で正常値に戻ると連続の数が 0 に戻る
 * @par 目的
 * 過電流が途切れたら数え直すこと（飛び飛びの過電流ではトリップしないこと）を確認する。
 * @verifies SPEC-PROT-011 SPEC-PROT-012
 * @par 技法
 * 状態遷移テスト（連続の数 2 → 0 → 1 → 2 → 3）
 * @pre oc_filter_reset 直後（連続の数 0）
 * @par 手順
 * -# 過電流を 2 回、正常を 1 回入れる
 * -# 過電流を 2 回入れる
 * -# 過電流を 1 回入れる
 * @par 期待値
 * - 手順 1: 戻り値 = false、連続の数 = 0
 * - 手順 2: 戻り値 = false、連続の数 = 2（過電流は計 4 回でも、連続していない）
 * - 手順 3: 戻り値 = true
 */
TEST(OcFilterTest, NormalSampleResetsCount)
{
    OcFilter filter{};
    oc_filter_reset(&filter);
    (void)UpdateTimes(&filter, true, OC_TRIP_COUNT - 1U);
    EXPECT_FALSE(oc_filter_update(&filter, OC_TRIP_COUNT, false));
    EXPECT_EQ(oc_filter_get_count(&filter), 0U);

    EXPECT_FALSE(UpdateTimes(&filter, true, OC_TRIP_COUNT - 1U));
    EXPECT_EQ(oc_filter_get_count(&filter), 2U);
    EXPECT_TRUE(oc_filter_update(&filter, OC_TRIP_COUNT, true));
}

/**
 * @test UT-MW-19 リセットで連続の数が 0 に戻り、数え直す
 * @par 目的
 * FAULT への遷移・初期化で呼ぶ oc_filter_reset が、トリップの状態を残さないことを確認する。
 * @verifies SPEC-PROT-012
 * @par 技法
 * 正常系
 * @pre 過電流を 3 回入れてトリップした状態
 * @par 手順
 * -# oc_filter_reset を呼ぶ
 * -# 過電流を 1 回入れる
 * @par 期待値
 * - 手順 1: 連続の数 = 0
 * - 手順 2: 戻り値 = false、連続の数 = 1
 */
TEST(OcFilterTest, ResetClearsCount)
{
    OcFilter filter{};
    oc_filter_reset(&filter);
    ASSERT_TRUE(UpdateTimes(&filter, true, OC_TRIP_COUNT));

    oc_filter_reset(&filter);
    EXPECT_EQ(oc_filter_get_count(&filter), 0U);
    EXPECT_FALSE(oc_filter_update(&filter, OC_TRIP_COUNT, true));
    EXPECT_EQ(oc_filter_get_count(&filter), 1U);
}

/**
 * @test UT-MW-20 トリップに要る連続の回数を指定でき、0 なら必ずトリップする
 * @par 目的
 * 判定の間隔に合わせて回数を変えられることと、設定を忘れて 0 になっても保護が働くことを確認する。
 * @verifies SPEC-PROT-011
 * @par 技法
 * 境界値分析（N = 5 に対する 4・5 回、N = 0）
 * @pre oc_filter_reset 直後（連続の数 0）
 * @par 手順
 * -# N = 5 で、過電流を 4 回入れる
 * -# もう 1 回入れる
 * -# リセットし、N = 0 で、過電流でない判定を 1 回入れる
 * @par 期待値
 * - 手順 1: 戻り値はすべて false
 * - 手順 2: 戻り値 = true、連続の数 = 5
 * - 手順 3: 戻り値 = true
 */
TEST(OcFilterTest, TripCountIsConfigurableAndZeroAlwaysTrips)
{
    OcFilter filter{};
    oc_filter_reset(&filter);
    for (int k = 0; k < 4; ++k) {
        EXPECT_FALSE(oc_filter_update(&filter, 5U, true));
    }
    EXPECT_TRUE(oc_filter_update(&filter, 5U, true));
    EXPECT_EQ(oc_filter_get_count(&filter), 5U);

    oc_filter_reset(&filter);
    EXPECT_TRUE(oc_filter_update(&filter, 0U, false));
}

// ---- 設定値の変更（vf_set_param・param_check） ----

/**
 * @brief 設定値の変更のテストで使う制御器を作る（標準パラメータ）
 * @return 初期化した制御器
 */
VfController MakeParamController()
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    VfController vf{};
    vf_init(&vf, &cfg);
    return vf;
}

/**
 * @test UT-MW-21 設定値は範囲の端まで変えられ、その外と NaN は断る
 * @par 目的
 * 誤った値を受け付けず、断ったときは前の値を保つことを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-002
 * @par 技法
 * 境界値分析（範囲の両端とその外）と同値分割（NaN・無限大）
 * @pre 標準パラメータ（V/f 比 4、電圧上限 200 V、加減速 50 Hz/s、しきい値 15 A、3 回）、STOP
 * @par 手順
 * -# 5 つの設定値それぞれに、範囲の最小と最大を指定する
 * -# 最小より小さい値、最大より大きい値、NaN、無限大を指定する
 * @par 期待値
 * - 手順 1: すべて PARAM_OK で、読み出した値が指定した値と同じ
 * - 手順 2: すべて PARAM_OUT_OF_RANGE で、値は手順 1 の最後（最大）のまま
 */
TEST(VfParamTest, AcceptsRangeEndsAndRejectsOutside)
{
    struct Case {
        VfParam id;
        float min, max, below, above;
    };
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    VfController vf = MakeParamController();
    for (const Case &c : {Case{VF_PARAM_V_PER_HZ, 0.5f, 8.0f, 0.49f, 8.01f},
                          Case{VF_PARAM_ACCEL_RATE, 1.0f, 200.0f, 0.99f, 200.1f},
                          Case{VF_PARAM_MAX_VOLTAGE, 10.0f, 200.0f, 9.9f, 200.1f},
                          Case{VF_PARAM_OC_THRESHOLD, 1.0f, 15.0f, 0.9f, 15.01f},
                          Case{VF_PARAM_OC_TRIP_COUNT, 1.0f, 3.0f, 0.0f, 4.0f}}) {
        for (const float ok : {c.min, c.max}) {
            EXPECT_EQ(vf_set_param(&vf, c.id, ok, true), PARAM_OK) << c.id;
            EXPECT_FLOAT_EQ(vf_get_param(&vf, c.id), ok) << c.id;
        }
        for (const float bad : {c.below, c.above, nan, inf, -inf}) {
            EXPECT_EQ(vf_set_param(&vf, c.id, bad, true), PARAM_OUT_OF_RANGE) << c.id << " " << bad;
            EXPECT_FLOAT_EQ(vf_get_param(&vf, c.id), c.max) << c.id;
        }
    }
}

/**
 * @test UT-MW-22 保護と上限の値は STOP のときだけ変えられる
 * @par 目的
 * 運転中の操作で、過電流の判定の条件が変わらないことを確認する。
 * @verifies SPEC-PARAM-003
 * @par 技法
 * デシジョンテーブル（設定値の種類 × STOP かどうか）
 * @pre 標準パラメータ
 * @par 手順
 * -# STOP でないとして、電圧上限 100 V・しきい値 10 A・判定回数 2 回を指定する
 * -# STOP でないとして、V/f 比 5 と加減速 100 Hz/s を指定する
 * @par 期待値
 * - 手順 1: すべて PARAM_NOT_STOPPED で、値は変わらない
 * - 手順 2: どちらも PARAM_OK
 */
TEST(VfParamTest, ProtectionValuesNeedStop)
{
    VfController vf = MakeParamController();
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_MAX_VOLTAGE, 100.0f, false), PARAM_NOT_STOPPED);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_THRESHOLD, 10.0f, false), PARAM_NOT_STOPPED);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_TRIP_COUNT, 2.0f, false), PARAM_NOT_STOPPED);
    EXPECT_FLOAT_EQ(vf.cfg.max_voltage_v, 200.0f);
    EXPECT_FLOAT_EQ(vf.cfg.oc_threshold_a, 15.0f);
    EXPECT_EQ(vf.cfg.oc_trip_count, 3U);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_V_PER_HZ, 5.0f, false), PARAM_OK);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_ACCEL_RATE, 100.0f, false), PARAM_OK);
}

/**
 * @test UT-MW-23 保護の値は、下げた後でも起動したときの値までしか戻せない
 * @par 目的
 * 変更を繰り返しても、起動したときより緩い保護にならないことを確認する。
 * @verifies SPEC-PARAM-003
 * @par 技法
 * 境界値分析
 * @pre 判定回数 5 回で初期化した制御器（リアルタイム OS を使う版の設定）
 * @par 手順
 * -# 判定回数を 2 回に下げ、5 回に戻す
 * -# 6 回を指定する
 * -# しきい値を 5 A に下げ、15 A に戻し、15.5 A を指定する
 * @par 期待値
 * - 手順 1: どちらも PARAM_OK
 * - 手順 2: PARAM_OUT_OF_RANGE で、5 回のまま
 * - 手順 3: 15.5 A だけ PARAM_OUT_OF_RANGE で、15 A のまま
 */
TEST(VfParamTest, ProtectionNeverExceedsInitialValue)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, 5U};
    VfController vf{};
    vf_init(&vf, &cfg);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_TRIP_COUNT, 2.0f, true), PARAM_OK);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_TRIP_COUNT, 5.0f, true), PARAM_OK);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_TRIP_COUNT, 6.0f, true), PARAM_OUT_OF_RANGE);
    EXPECT_EQ(vf.cfg.oc_trip_count, 5U);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_THRESHOLD, 5.0f, true), PARAM_OK);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_THRESHOLD, 15.0f, true), PARAM_OK);
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_THRESHOLD, 15.5f, true), PARAM_OUT_OF_RANGE);
    EXPECT_FLOAT_EQ(vf.cfg.oc_threshold_a, 15.0f);
}

/**
 * @test UT-MW-24 整数でない判定回数と、知らない番号の設定値は断る
 * @par 目的
 * 小数が切り捨てられて意図しない回数になることと、知らない番号で別の設定値が変わることを防ぐ。
 * @verifies SPEC-PARAM-002
 * @par 技法
 * 同値分割（整数でない値・知らない番号）
 * @pre 標準パラメータ、STOP
 * @par 手順
 * -# 判定回数に 2.5 を指定する
 * -# 知らない番号（99）を読み、0・1・4 を指定する
 * @par 期待値
 * - 手順 1: PARAM_NOT_INTEGER で、3 回のまま
 * - 手順 2: 読み出しは 0、指定はすべて PARAM_OUT_OF_RANGE で、5 つの設定値は変わらない
 */
TEST(VfParamTest, RejectsFractionAndUnknownId)
{
    VfController vf = MakeParamController();
    EXPECT_EQ(vf_set_param(&vf, VF_PARAM_OC_TRIP_COUNT, 2.5f, true), PARAM_NOT_INTEGER);
    EXPECT_EQ(vf.cfg.oc_trip_count, 3U);

    const auto unknown = static_cast<VfParam>(99);
    EXPECT_FLOAT_EQ(vf_get_param(&vf, unknown), 0.0f);
    for (const float v : {0.0f, 1.0f, 4.0f}) {
        EXPECT_EQ(vf_set_param(&vf, unknown, v, true), PARAM_OUT_OF_RANGE);
    }
    EXPECT_FLOAT_EQ(vf.cfg.v_per_hz, 4.0f);
    EXPECT_FLOAT_EQ(vf.cfg.accel_rate_hz_s, 50.0f);
    EXPECT_FLOAT_EQ(vf.cfg.max_voltage_v, 200.0f);
    EXPECT_FLOAT_EQ(vf.cfg.oc_threshold_a, 15.0f);
    EXPECT_EQ(vf.cfg.oc_trip_count, 3U);
}

}  // namespace
