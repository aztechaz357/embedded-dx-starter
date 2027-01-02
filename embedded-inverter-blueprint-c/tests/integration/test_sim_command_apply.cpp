/**
 * @file test_sim_command_apply.cpp
 * @brief 指令と制御ソフト・模擬モータのコンポーネント統合テスト（IT-SCMD-01〜03）
 *
 * @par テスト対象
 * sim_command・sim_command_vec から、Application 層を通って HAL 層の模擬インバータまでのインタフェース。
 * 指令の文字列の解析は component/test_sim_command.cpp で確かめる。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include "inverter_io.h"
#include "sim_command.h"
#include "sim_command_vec.h"

namespace {

/**
 * @test IT-SCMD-01 指令を制御ソフトとシミュレーションに反映する
 * @par 目的
 * 指令が Application 層の運転・停止・異常リセットと、模擬モータの負荷抵抗に届くことを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * 状態遷移（STOP → RUN → FAULT → STOP）
 * @par 前提
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（sim_inv と同じ構成）
 * @par 手順
 * -# run 50 を反映して 1 周期進める
 * -# load 1 を反映し、過電流になるまで周期を進める
 * -# reset を反映する
 * -# run 30、続けて stop を反映する
 * -# quit を反映する
 * @par 期待値
 * - 手順 1: RUN
 * - 手順 2: 模擬モータの抵抗は 1 Ω、状態は FAULT
 * - 手順 3: STOP
 * - 手順 4: 運転指令が取り消されている（run_cmd が false）
 * - 手順 5: 状態は変わらない（終了は呼び出し側で行う）
 */
TEST(SimCommandApplyTest, AppliesCommandsToAppAndMotor)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    SimInverter motor;
    sim_inverter_init(&motor, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&motor);
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);

    SimCommand c{SIM_CMD_RUN, 50.0};
    sim_command_apply(&c, &app, &motor);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);

    c = {SIM_CMD_LOAD, 1.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FLOAT_EQ(motor.motor.r_ohm, 1.0f);
    for (int k = 0; k < 300 && app_get_state(&app) != INV_STATE_FAULT; ++k) {
        sim_inverter_step(&motor, 0.01f);
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);

    c = {SIM_CMD_RESET, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_EQ(app_get_state(&app), INV_STATE_STOP);

    c = {SIM_CMD_RUN, 30.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_TRUE(app_get_run_cmd(&app));
    c = {SIM_CMD_STOP, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FALSE(app_get_run_cmd(&app));

    c = {SIM_CMD_QUIT, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_EQ(app_get_state(&app), INV_STATE_STOP);
}

/**
 * @test IT-SCMD-02 ベクトル制御では指令を app_vec と仮想 PMSM に反映し、load は無視する
 * @par 目的
 * 制御方式ごとに、指令が正しい相手に届くことと、そのモータにない量を変える指令を無視することを確認する。
 * @verifies SPEC-SIM-007, SPEC-VEC-023
 * @par 技法
 * 状態遷移（STOP → RUN → FAULT → STOP）と同値分割（使える指令 / 無視する指令）
 * @par 前提
 * 本物の Application 層（app_vec）に仮想 PMSM を DI でつなぐ（sim_inv --control vector と同じ構成）。
 * 比べるために、V/f 制御の Application 層と模擬モータ（20 Ω）も用意する
 * @par 手順
 * -# run 20、torque 1.5 をベクトル制御に反映して 1 周期進める
 * -# load 1 をベクトル制御に、torque 3 を V/f 制御に反映する
 * -# ハードウェア遮断の代わりに過電流を起こす電流を仮想 PMSM に入れて OC_TRIP_COUNT（3）周期進め、reset を反映する
 * -# run 30、続けて stop、quit を反映する
 * @par 期待値
 * - 手順 1: RUN、仮想 PMSM の負荷トルク 1.5 N·m
 * - 手順 2: 仮想 PMSM の負荷トルクは 1.5 N·m のまま、模擬モータの抵抗は 20 Ω のまま
 * - 手順 3: FAULT の後、STOP
 * - 手順 4: 運転指令が取り消され（run_cmd が false）、状態は STOP のまま
 */
TEST(SimCommandApplyTest, AppliesCommandsToVectorAppAndPmsm)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    const VecConfig vcfg = {6.0f, 600.0f, 0.8f, 5.0f, 10.0f, 200.0f, 0.005f, 0.2f, 2.0f};
    const SimVecInverterConfig pcfg = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};
    SimVecInverter pmsm;
    sim_vec_inverter_init(&pmsm, &pcfg);
    const HalVectorInverter vhal = sim_vec_inverter_as_hal(&pmsm);
    VecAppContext vapp;
    VecInverterIo vio;
    vec_inverter_io_init(&vio, &vhal);
    vec_app_init(&vapp, &vio, &cfg, &vcfg);
    SimInverter motor;
    sim_inverter_init(&motor, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&motor);
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);

    SimCommand c{SIM_CMD_RUN, 20.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    c = {SIM_CMD_TORQUE, 1.5};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    vec_app_tick(&vapp, 1e-4f);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(pmsm.pmsm.load_nm, 1.5f);

    c = {SIM_CMD_LOAD, 1.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_FLOAT_EQ(pmsm.pmsm.load_nm, 1.5f);
    c = {SIM_CMD_TORQUE, 3.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FLOAT_EQ(motor.motor.r_ohm, 20.0f);

    pmsm.pmsm.iq_a = 20.0f;
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        vec_app_tick(&vapp, 1e-4f);
    }
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_FAULT);
    c = {SIM_CMD_RESET, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_STOP);

    c = {SIM_CMD_RUN, 30.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_TRUE(vec_app_get_run_cmd(&vapp));
    c = {SIM_CMD_STOP, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_FALSE(vec_app_get_run_cmd(&vapp));
    c = {SIM_CMD_QUIT, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_STOP);
}

/**
 * @test IT-SCMD-03 計算が発散する負荷抵抗は反映しない
 * @par 目的
 * load の指令で、模擬モータの電流が実際にない大きさになることを防ぐ。
 * @verifies SPEC-PARAM-005
 * @par 技法
 * 境界値分析（R × 10 ms ÷ L = 1 になる 50 Ω と、その外の 50.1 Ω）
 * @par 前提
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）をつなぐ
 * @par 手順
 * -# load 1000、load 50.1 を反映する
 * -# load 50 を反映する
 * @par 期待値
 * - 手順 1: どちらも戻り値 = false で、抵抗は 20 Ω のまま
 * - 手順 2: 戻り値 = true で、抵抗は 50 Ω
 */
TEST(SimCommandApplyTest, RejectsLoadThatDiverges)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    SimInverter motor;
    sim_inverter_init(&motor, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&motor);
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);

    for (const double bad : {1000.0, 50.1}) {
        const SimCommand c{SIM_CMD_LOAD, bad, ""};
        EXPECT_FALSE(sim_command_apply(&c, &app, &motor)) << bad;
        EXPECT_FLOAT_EQ(sim_inverter_get_load_ohm(&motor), 20.0f);
    }
    const SimCommand c{SIM_CMD_LOAD, 50.0, ""};
    EXPECT_TRUE(sim_command_apply(&c, &app, &motor));
    EXPECT_FLOAT_EQ(sim_inverter_get_load_ohm(&motor), 50.0f);
}

}  // namespace
