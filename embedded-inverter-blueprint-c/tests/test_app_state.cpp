// App 層（app_state）の単体テスト：Fake HAL を注入して振る舞いを検証する
#include <gtest/gtest.h>

#include "app_state.h"

namespace {

constexpr float kDt = 0.01f;

// ---- Fake HAL ----
struct FakeHal {
    float current_a = 0.0f;  // read_current_a() が返す値
    float last_voltage_v = -1.0f;
    float last_freq_hz = -1.0f;
    int pwm_calls = 0;
    int shutdown_calls = 0;
};

void FakeSetPwm(void *ctx, float voltage_v, float freq_hz)
{
    auto *f = static_cast<FakeHal *>(ctx);
    f->last_voltage_v = voltage_v;
    f->last_freq_hz = freq_hz;
    ++f->pwm_calls;
}

float FakeReadCurrent(void *ctx)
{
    return static_cast<FakeHal *>(ctx)->current_a;
}

void FakeGateShutdown(void *ctx)
{
    ++static_cast<FakeHal *>(ctx)->shutdown_calls;
}

class AppStateTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        hal_.set_pwm_voltage = FakeSetPwm;
        hal_.read_current_a = FakeReadCurrent;
        hal_.gate_shutdown = FakeGateShutdown;
        hal_.ctx = &fake_;

        cfg_.v_per_hz = 4.0f;
        cfg_.max_voltage_v = 200.0f;
        cfg_.accel_rate_hz_s = 50.0f;
        cfg_.oc_threshold_a = 15.0f;
        app_init(&app_, &hal_, &cfg_);
    }

    void Tick(int n)
    {
        for (int i = 0; i < n; ++i) {
            app_tick(&app_, kDt);
        }
    }

    FakeHal fake_{};
    HalInverter hal_{};
    VfConfig cfg_{};
    AppContext app_{};
};

// ---- 初期状態 ----
TEST_F(AppStateTest, InitialStateIsStop)
{
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
}

TEST_F(AppStateTest, StopWithoutCommandDoesNothing)
{
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(fake_.pwm_calls, 0);
}

// ---- 通常運転 ----
TEST_F(AppStateTest, StartTransitionsToRunAndOutputsVf)
{
    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.5f);
    EXPECT_FLOAT_EQ(fake_.last_voltage_v, 2.0f);
    EXPECT_FLOAT_EQ(fake_.last_freq_hz, 0.5f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 2.0f);
}

TEST_F(AppStateTest, RunReachesTargetWithClippedVoltage)
{
    app_start(&app_, 50.0f);
    Tick(120);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 50.0f);
    EXPECT_FLOAT_EQ(fake_.last_voltage_v, 200.0f);
    EXPECT_EQ(fake_.shutdown_calls, 0);
}

TEST_F(AppStateTest, CurrentIsSampledEveryTick)
{
    fake_.current_a = 3.5f;
    Tick(1);
    EXPECT_FLOAT_EQ(app_get_current_a(&app_), 3.5f);
}

// ---- 停止遷移 ----
TEST_F(AppStateTest, StopCommandDeceleratesThenStopsWithGateShutdown)
{
    app_start(&app_, 10.0f);
    Tick(20);  // 10 Hz 到達
    ASSERT_FLOAT_EQ(app_get_freq_hz(&app_), 10.0f);

    app_stop(&app_);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);  // 減速中は RUN
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 9.5f);
    EXPECT_EQ(fake_.shutdown_calls, 0);

    Tick(19);  // 0 Hz 到達
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

TEST_F(AppStateTest, CanRestartAfterStop)
{
    app_start(&app_, 1.0f);
    Tick(2);
    app_stop(&app_);
    Tick(2);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_STOP);

    app_start(&app_, 1.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
}

// ---- 過電流トリップ ----
TEST_F(AppStateTest, OvercurrentTripsImmediatelyWithGateShutdown)
{
    app_start(&app_, 50.0f);
    Tick(10);
    const int pwm_before = fake_.pwm_calls;

    fake_.current_a = 20.0f;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, pwm_before);  // 同一周期で PWM を出さない
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
}

TEST_F(AppStateTest, NegativeOvercurrentAlsoTrips)
{
    app_start(&app_, 50.0f);
    Tick(5);
    fake_.current_a = -20.0f;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

TEST_F(AppStateTest, OvercurrentInStopAlsoTrips)
{
    fake_.current_a = 16.0f;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

TEST_F(AppStateTest, FaultHoldsOutputOffAndIgnoresStart)
{
    fake_.current_a = 20.0f;
    Tick(1);
    fake_.current_a = 0.0f;

    app_start(&app_, 50.0f);
    Tick(10);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, 0);
    EXPECT_EQ(fake_.shutdown_calls, 1);  // 再遮断は不要（重複呼び出ししない）
}

// ---- FAULT リセット ----
TEST_F(AppStateTest, ResetFaultReturnsToStop)
{
    fake_.current_a = 20.0f;
    Tick(1);
    fake_.current_a = 0.0f;

    app_reset_fault(&app_);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);

    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.5f);
}

TEST_F(AppStateTest, ResetFaultIsIgnoredWhenNotFaulted)
{
    app_start(&app_, 50.0f);
    Tick(10);
    app_reset_fault(&app_);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 5.0f);
}

// ---- 状態名 ----
TEST(AppStateNameTest, ReturnsReadableNames)
{
    EXPECT_STREQ(app_state_name(INV_STATE_STOP), "STOP");
    EXPECT_STREQ(app_state_name(INV_STATE_RUN), "RUN");
    EXPECT_STREQ(app_state_name(INV_STATE_FAULT), "FAULT");
    EXPECT_STREQ(app_state_name(static_cast<InvState>(99)), "UNKNOWN");
}

}  // namespace
