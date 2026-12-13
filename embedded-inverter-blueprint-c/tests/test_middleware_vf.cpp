// Middleware 層（control_vf）の単体テスト
#include <gtest/gtest.h>

#include "control_vf.h"

namespace {

constexpr float kDt = 0.01f;

VfConfig DefaultConfig()
{
    VfConfig cfg{};
    cfg.v_per_hz = 4.0f;
    cfg.max_voltage_v = 200.0f;
    cfg.accel_rate_hz_s = 50.0f;
    cfg.oc_threshold_a = 15.0f;
    return cfg;
}

class VfTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        cfg_ = DefaultConfig();
        vf_init(&vf_, &cfg_);
    }
    VfConfig cfg_{};
    VfController vf_{};
};

// ---- 初期化 ----
TEST_F(VfTest, InitStartsAtZero)
{
    EXPECT_FLOAT_EQ(vf_get_freq_hz(&vf_), 0.0f);
    EXPECT_FLOAT_EQ(vf_.target_hz, 0.0f);
}

// ---- ランプ上昇 ----
TEST_F(VfTest, RampUpIncreasesByAccelRateTimesDt)
{
    vf_set_target(&vf_, 50.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.5f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 1.0f);
}

TEST_F(VfTest, RampUpDoesNotOvershootTarget)
{
    vf_set_target(&vf_, 0.3f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.3f);
}

TEST_F(VfTest, RampUpReachesTargetAfterOneSecond)
{
    vf_set_target(&vf_, 50.0f);
    for (int i = 0; i < 120; ++i) {
        vf_ramp_step(&vf_, kDt);
    }
    EXPECT_FLOAT_EQ(vf_get_freq_hz(&vf_), 50.0f);
}

// ---- ランプ下降 ----
TEST_F(VfTest, RampDownDecreasesByAccelRateTimesDt)
{
    vf_.freq_hz = 10.0f;
    vf_set_target(&vf_, 0.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 9.5f);
}

TEST_F(VfTest, RampDownDoesNotUndershootTarget)
{
    vf_.freq_hz = 0.2f;
    vf_set_target(&vf_, 0.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 0.0f);
}

TEST_F(VfTest, RampHoldsWhenAtTarget)
{
    vf_.freq_hz = 30.0f;
    vf_set_target(&vf_, 30.0f);
    EXPECT_FLOAT_EQ(vf_ramp_step(&vf_, kDt), 30.0f);
}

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
TEST_F(VfTest, VoltageIsProportionalToFrequency)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 25.0f), 100.0f);
}

TEST_F(VfTest, VoltageIsClippedAtMax)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 50.0f), 200.0f);
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, 80.0f), 200.0f);
}

TEST_F(VfTest, VoltageIsClippedAtZeroForNegativeFrequency)
{
    EXPECT_FLOAT_EQ(vf_calc_voltage(&cfg_, -10.0f), 0.0f);
}

// ---- 過電流判定（正負の絶対値） ----
TEST_F(VfTest, OvercurrentPositive)
{
    EXPECT_TRUE(vf_is_overcurrent(&cfg_, 15.1f));
}

TEST_F(VfTest, OvercurrentNegative)
{
    EXPECT_TRUE(vf_is_overcurrent(&cfg_, -15.1f));
}

TEST_F(VfTest, NoOvercurrentWithinThreshold)
{
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, 14.9f));
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, -14.9f));
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, 15.0f));  // しきい値ちょうどは正常
    EXPECT_FALSE(vf_is_overcurrent(&cfg_, -15.0f));
}

}  // namespace
