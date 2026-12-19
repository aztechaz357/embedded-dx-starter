/**
 * @file test_app_stm32.cpp
 * @brief Application 層と実機の HAL のコンポーネント統合テスト（IT-STM-01〜03）
 *
 * @par テスト対象
 * app_state → inverter_io → stm32_inverter のインタフェース。レジスタはメモリ上の構造体で置き換える。
 * 実機の HAL だけの振る舞いは component/test_stm32_inverter.cpp で確かめる。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>

#include "app_state.h"
#include "inverter_io.h"
#include "stm32_fake_board.hpp"

namespace
{

/** @brief 模擬の基板に Application 層をつなぐフィクスチャ */
using Stm32AppTest = Stm32Test;

/**
 * @test IT-STM-01 Application 層と組み合わせて、運転・過電流トリップ・遮断ができる
 * @par 目的
 * Application 層を変えずに実機の HAL を差し込め、過電流のときに PWM の出力段が止まることを確認する。
 * @verifies SPEC-HW-001 SPEC-HW-008
 * @par 技法
 * コンポーネント統合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 手順
 * -# app_start(50 Hz) の後、app_tick を 10 回行う
 * -# 電流を U = 16 A（しきい値 15 A）にして app_tick を OC_TRIP_COUNT（3）回行う
 * @par 期待値
 * - 手順 1: RUN になり、ゲートが有効
 * - 手順 2: FAULT になり、ゲートが遮断
 */
TEST_F(Stm32AppTest, WorksWithAppLayer)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
    SetCurrent(16.0f, -8.0f);
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_FALSE(GateOn());
}

/**
 * @test IT-STM-02 Application 層と組み合わせて、ハードウェアの遮断から FAULT・復帰までできる
 * @par 目的
 * 電流の計測値が正常でも、ハードウェアの遮断を次の制御周期で FAULT にし、リセットすれば運転できることを確認する。
 * @verifies SPEC-HW-016 SPEC-PROT-009
 * @par 技法
 * コンポーネント統合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 手順
 * -# 50 Hz の運転中（電流 0 A）に、ハードウェアの遮断を起こして app_tick を 1 回行う
 * -# 異常リセットと運転指令を出して app_tick を 1 回行う
 * @par 期待値
 * - 手順 1: FAULT になり、ゲートが遮断
 * - 手順 2: RUN になり、ゲートが有効
 */
TEST_F(Stm32AppTest, HardwareBreakCausesFaultAndCanRecover)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    ASSERT_TRUE(GateOn());
    HardwareBreak();
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_FALSE(GateOn());

    app_reset_fault(&app);
    app_start(&app, 50.0f);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
}

/**
 * @test IT-STM-03 運転中に AD 変換が止まったら、Application 層が FAULT で止まる
 * @par 目的
 * 変換が止まったときに最後の電流値を使い続けず、過電流保護で停止し、直れば運転できることを確認する。
 * @verifies SPEC-HW-014
 * @par 技法
 * 故障の注入・コンポーネント統合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 前提条件
 * ISR の JEOS は、変換が終わると 1 になり、1 を書くと消える。メモリでは消えないので、止まったことはテストが 0 にして表す
 * @par 手順
 * -# 50 Hz の運転中に、JEOS と ADRDY を 1 にして app_tick を 1 回行う
 * -# JEOS を 0 にして（電流の値は 0 A のまま）、app_tick を OC_TRIP_COUNT（3）回行う
 * -# JEOS を 1 に戻し、異常リセットと運転指令を出して app_tick を 1 回行う
 * @par 期待値
 * - 手順 1: RUN のまま。ISR には JEOS だけを書く（ほかのフラグを消さない）
 * - 手順 2: 電流が無限大で FAULT になり、ゲートが遮断
 * - 手順 3: RUN になり、ゲートが有効
 */
TEST_F(Stm32AppTest, StoppedAdcCausesFaultAndCanRecover)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    g_adc.ISR = ADC_ISR_JEOS | ADC_ISR_ADRDY;
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_EQ(g_adc.ISR, ADC_ISR_JEOS);

    g_adc.ISR = 0U;
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_TRUE(std::isinf(app_get_current_a(&app)));
    EXPECT_FALSE(GateOn());

    g_adc.ISR = ADC_ISR_JEOS;
    app_reset_fault(&app);
    app_start(&app, 50.0f);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
}

} // namespace
