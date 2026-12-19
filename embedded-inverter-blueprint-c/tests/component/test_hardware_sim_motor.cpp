/**
 * @file test_hardware_sim_motor.cpp
 * @brief Hardware 層（RL 一次遅れの模擬モータ）のコンポーネントテスト（UT-DRV-01〜04）
 *
 * @par テスト対象
 * sim_motor だけ（Rust 版の inv_hardware_sim のテストと同じケース）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>

#include "sim_motor.h"

namespace {

/**
 * @test UT-DRV-01 一定電圧を加え続けると電流は V/R に収束する
 * @par 目的
 * 前進オイラー積分が、定常電流 V/R を正しく再現することを確認する。
 * @verifies SPEC-SIM-001
 * @par 技法
 * 計算式との一致
 * @pre R = 20 Ω、L = 0.5 H、200 V を印加（ゲート ON）
 * @par 手順
 * -# 1 ms のステップを 1000 回進める（1 s = 時定数 25 ms の 40 倍）
 * @par 期待値
 * - 電流が 10.0 A に一致（誤差 1e-4 A 以内）
 */
TEST(SimMotorTest, CurrentConvergesToVOverR)
{
    SimMotor m;
    sim_motor_init(&m, 20.0f, 0.5f);
    sim_motor_apply_voltage(&m, 200.0f, 50.0f);
    for (int k = 0; k < 1000; ++k) {
        sim_motor_step(&m, 0.001f);
    }
    EXPECT_NEAR(sim_motor_get_current_a(&m), 10.0f, 1e-4);
}

/**
 * @test UT-DRV-02 ゲート遮断後は印加電圧 0 V で電流が減衰する
 * @par 目的
 * sim_motor_open_gate が電圧の印加を止めることを確認する（FAULT 後の電流減衰の前提）。
 * @verifies SPEC-SIM-001
 * @par 技法
 * 計算式との一致（i += dt × (V − R i) ÷ L）
 * @pre R = 5 Ω、L = 0.5 H、100 V で 1 ステップ（10 ms）通電
 * @par 手順
 * -# ゲートを遮断し、1 ステップ進める
 * @par 期待値
 * - ゲートは無効で、電流は 2 A から 1.8 A に下がる（誤差 1e-5 A 以内）
 */
TEST(SimMotorTest, OpenGateRemovesVoltage)
{
    SimMotor m;
    sim_motor_init(&m, 5.0f, 0.5f);
    sim_motor_apply_voltage(&m, 100.0f, 25.0f);
    sim_motor_step(&m, 0.01f);
    ASSERT_NEAR(sim_motor_get_current_a(&m), 2.0f, 1e-5);
    sim_motor_open_gate(&m);
    EXPECT_FALSE(m.gate_on);
    sim_motor_step(&m, 0.01f);
    EXPECT_NEAR(sim_motor_get_current_a(&m), 1.8f, 1e-5);
}

/**
 * @test UT-DRV-03 負荷抵抗を変更できる
 * @par 目的
 * シナリオの負荷急変に使う sim_motor_set_resistance が、抵抗値だけを書き換えることを確認する。
 * @verifies SPEC-SIM-002
 * @par 技法
 * 正常系
 * @pre R = 20 Ω、100 V で 1 ステップ通電
 * @par 手順
 * -# 抵抗を 5 Ω にする
 * @par 期待値
 * - 抵抗は 5 Ω、電流は変わらない
 */
TEST(SimMotorTest, SetResistanceChangesLoad)
{
    SimMotor m;
    sim_motor_init(&m, 20.0f, 0.5f);
    sim_motor_apply_voltage(&m, 100.0f, 25.0f);
    sim_motor_step(&m, 0.01f);
    const float before = sim_motor_get_current_a(&m);
    sim_motor_set_resistance(&m, 5.0f);
    EXPECT_EQ(m.r_ohm, 5.0f);
    EXPECT_EQ(sim_motor_get_current_a(&m), before);
}

/**
 * @test UT-DRV-04 使える抵抗とインダクタンスの端では、電流が振動も発散もしない
 * @par 目的
 * 受け付ける範囲の計算が正しく、範囲の端でも意味のある電流になることを確認する。
 * @verifies SPEC-PARAM-004 SPEC-PARAM-005
 * @par 技法
 * 境界値分析（R × dt ÷ L = 1）と、範囲の外（2.2）との比較
 * @pre L = 0.5 H、刻み 10 ms
 * @par 手順
 * -# 最大の抵抗と、50 Ω のときの最小のインダクタンスを求める
 * -# 50 Ω で 200 V を 100 ステップ掛ける
 * -# 110 Ω にして 100 ステップ進める
 * -# インダクタンスを 2 H に変える
 * @par 期待値
 * - 手順 1: 50 Ω と 0.5 H（誤差 1e-4 以内）
 * - 手順 2: どのステップでも 4 A（V ÷ R）を超えず、最後は 4 A（誤差 1e-3 A 以内）
 * - 手順 3: 1000 A を超える（発散する）
 * - 手順 4: 電流は変わらない
 */
TEST(SimMotorTest, LimitsKeepIntegrationStable)
{
    SimMotor m;
    sim_motor_init(&m, 50.0f, 0.5f);
    EXPECT_NEAR(sim_motor_max_resistance(&m, 0.01f), 50.0f, 1e-4);
    EXPECT_NEAR(sim_motor_min_inductance(&m, 0.01f), 0.5f, 1e-4);

    sim_motor_apply_voltage(&m, 200.0f, 50.0f);
    for (int i = 0; i < 100; ++i) {
        sim_motor_step(&m, 0.01f);
        EXPECT_LE(sim_motor_get_current_a(&m), 4.001f);
    }
    EXPECT_NEAR(sim_motor_get_current_a(&m), 4.0f, 1e-3);

    sim_motor_set_resistance(&m, 110.0f);
    for (int i = 0; i < 100; ++i) {
        sim_motor_step(&m, 0.01f);
    }
    EXPECT_GT(std::fabs(sim_motor_get_current_a(&m)), 1000.0f);

    const float before = sim_motor_get_current_a(&m);
    sim_motor_set_inductance(&m, 2.0f);
    EXPECT_EQ(m.l_h, 2.0f);
    EXPECT_EQ(sim_motor_get_current_a(&m), before);
}

}  // namespace
