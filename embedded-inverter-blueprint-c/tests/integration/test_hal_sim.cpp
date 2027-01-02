/**
 * @file test_hal_sim.cpp
 * @brief HAL 層の模擬インバータ（sim_inverter・sim_vec_inverter）のコンポーネント統合テスト（IT-HSIM-01〜07）
 *
 * @par テスト対象
 * Hardware 層の模擬モータ・仮想 PMSM を、HalInverter・HalVectorInverter として使えるようにする実装。
 * モータの式そのものは test_hardware_sim_pmsm.cpp と test_sim_scenario.cpp で確かめる。
 *
 * @par テスト技法
 * 計算式との一致、状態の変化（通電 → 遮断）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>

#include "sim_inverter.h"
#include "sim_vec_inverter.h"

namespace {

/**
 * @test IT-HSIM-01 電圧を指令すると RL 回路の電流が流れ、遮断すると減衰する
 * @par 目的
 * HAL の電圧指令・電流計測・遮断が、模擬モータにつながっていることを確認する。
 * @verifies SPEC-ARCH-001, SPEC-SIM-001
 * @par 技法
 * 計算式との一致（i += dt × (V − R i) ÷ L）
 * @par 手順
 * -# R = 20 Ω、L = 0.5 H で、指令前に 1 ステップ（0.01 s）進める
 * -# 100 V を指令して 2 ステップ進める
 * -# 遮断して 1 ステップ進める
 * @par 期待値
 * - 手順 1: 0 A。手順 2: 2 A → 3.2 A。手順 3: 1.92 A（誤差 1e-5 A 以内）
 */
TEST(SimInverterTest, VoltageDrivesCurrentUntilShutdown)
{
    SimInverter inv;
    sim_inverter_init(&inv, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&inv);
    sim_inverter_step(&inv, 0.01f);
    EXPECT_EQ(hal.read_current_a(hal.ctx), 0.0f);

    hal.set_pwm_voltage(hal.ctx, 100.0f, 25.0f);
    sim_inverter_step(&inv, 0.01f);
    EXPECT_NEAR(hal.read_current_a(hal.ctx), 2.0f, 1e-5);
    sim_inverter_step(&inv, 0.01f);
    EXPECT_NEAR(hal.read_current_a(hal.ctx), 3.2f, 1e-5);

    hal.gate_shutdown(hal.ctx);
    sim_inverter_step(&inv, 0.01f);
    EXPECT_NEAR(hal.read_current_a(hal.ctx), 1.92f, 1e-5);
    EXPECT_FALSE(hal.poll_hw_trip(hal.ctx));
}

/**
 * @test IT-HSIM-02 負荷抵抗を変えると、次のステップから電流の変わり方が変わる
 * @par 目的
 * 負荷の急変（標準シナリオの 1.5 s）を、HAL 層の関数で起こせることを確認する。
 * @verifies SPEC-SIM-002
 * @par 技法
 * 計算式との一致
 * @par 手順
 * -# R = 20 Ω、L = 0.5 H、100 V で 1 ステップ進め、抵抗を 5 Ω にして 1 ステップ進める
 * @par 期待値
 * - 2 A → 2 + 0.01 × (100 − 5 × 2) ÷ 0.5 = 3.8 A（誤差 1e-5 A 以内）
 */
TEST(SimInverterTest, LoadChangeTakesEffect)
{
    SimInverter inv;
    sim_inverter_init(&inv, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&inv);
    hal.set_pwm_voltage(hal.ctx, 100.0f, 25.0f);
    sim_inverter_step(&inv, 0.01f);
    sim_inverter_set_load_ohm(&inv, 5.0f);
    sim_inverter_step(&inv, 0.01f);
    EXPECT_NEAR(hal.read_current_a(hal.ctx), 3.8f, 1e-5);
}

/** @brief 仮想 PMSM のパラメータ（製品と同じ値） */
constexpr SimVecInverterConfig kPmsm = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};

/**
 * @test IT-HSIM-03 三相の電圧を指令すると三相の電流が流れ、遮断すると 0 A になる
 * @par 目的
 * HAL の三相の電圧指令・電流計測・遮断が、相を取り違えずに仮想 PMSM につながっていることを確認する。
 * @verifies SPEC-ARCH-001, SPEC-VEC-018, SPEC-VEC-019
 * @par 技法
 * 代表値（機械角 0 では d 軸が U 相と重なる）
 * @par 手順
 * -# 初期状態の電流と機械角を読む
 * -# (U, V, W) = (10, −5, −5) V を指令して 1 ステップ（100 µs）進める
 * -# 遮断して 1 ステップ進める
 * @par 期待値
 * - 手順 1: 0 A・0 rad。手順 2: (0.2, −0.1, −0.1) A（誤差 1e-5 A 以内）。手順 3: 0 A。遮断の記録は常に false
 */
TEST(SimVecInverterTest, PhaseVoltagesDrivePhaseCurrents)
{
    SimVecInverter inv;
    sim_vec_inverter_init(&inv, &kPmsm);
    const HalVectorInverter hal = sim_vec_inverter_as_hal(&inv);
    float iu = 1.0f;
    float iv = 1.0f;
    float iw = 1.0f;
    hal.read_phase_currents(hal.ctx, &iu, &iv, &iw);
    EXPECT_EQ(iu, 0.0f);
    EXPECT_EQ(iv, 0.0f);
    EXPECT_EQ(iw, 0.0f);
    EXPECT_EQ(hal.read_rotor_angle_rad(hal.ctx), 0.0f);

    hal.set_phase_voltages(hal.ctx, 10.0f, -5.0f, -5.0f);
    sim_vec_inverter_step(&inv, 1e-4f);
    hal.read_phase_currents(hal.ctx, &iu, &iv, &iw);
    EXPECT_NEAR(iu, 0.2f, 1e-5);
    EXPECT_NEAR(iv, -0.1f, 1e-5);
    EXPECT_NEAR(iw, -0.1f, 1e-5);

    hal.gate_shutdown(hal.ctx);
    sim_vec_inverter_step(&inv, 1e-4f);
    hal.read_phase_currents(hal.ctx, &iu, &iv, &iw);
    EXPECT_EQ(iu, 0.0f);
    EXPECT_EQ(iv, 0.0f);
    EXPECT_EQ(iw, 0.0f);
    EXPECT_FALSE(hal.poll_hw_trip(hal.ctx));
}

/**
 * @test IT-HSIM-04 q 軸に電圧を掛けると回り出し、負荷トルクを掛けると遅くなる
 * @par 目的
 * 機械角の計測と負荷トルクの変更が、仮想 PMSM につながっていることを確認する。
 * @verifies SPEC-ARCH-001, SPEC-VEC-018, SPEC-VEC-020
 * @par 技法
 * 同じ電圧で、負荷なしと負荷ありを比べる
 * @par 手順
 * -# q 軸の向き（V 相 5 V・W 相 −5 V）を 20 ms 掛ける。負荷 0 N·m と 0.3 N·m の 2 台で行う
 * @par 期待値
 * - どちらも機械角 > 0 で、負荷ありのほうが小さい
 */
TEST(SimVecInverterTest, AngleAdvancesAndLoadSlows)
{
    float angle[2] = {0.0f, 0.0f};
    const float load[2] = {0.0f, 0.3f};
    for (int n = 0; n < 2; ++n) {
        SimVecInverter inv;
        sim_vec_inverter_init(&inv, &kPmsm);
        const HalVectorInverter hal = sim_vec_inverter_as_hal(&inv);
        sim_vec_inverter_set_load_torque(&inv, load[n]);
        hal.set_phase_voltages(hal.ctx, 0.0f, 5.0f, -5.0f);
        for (int k = 0; k < 200; ++k) {
            sim_vec_inverter_step(&inv, 1e-4f);
        }
        angle[n] = hal.read_rotor_angle_rad(hal.ctx);
    }
    EXPECT_GT(angle[1], 0.0f);
    EXPECT_GT(angle[0], angle[1]);
}

/**
 * @test IT-HSIM-05 模擬モータの定数と、使える範囲を読み書きできる
 * @par 目的
 * main が Hardware 層を直接使わずに、モータの定数を変えて範囲を確かめられることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-004 SPEC-PARAM-005
 * @par 技法
 * 計算式との一致（最大の抵抗 = L ÷ dt、最小のインダクタンス = R × dt）
 * @par 手順
 * -# R = 20 Ω、L = 0.5 H で作り、刻み 10 ms での範囲を読む
 * -# L を 1 H、R を 80 Ω に変え、もう一度読む
 * @par 期待値
 * - 手順 1: 今の値は 20 Ω・0.5 H、範囲は 50 Ω まで・0.2 H から（誤差 1e-4 以内）
 * - 手順 2: 今の値は 80 Ω・1 H、範囲は 100 Ω まで・0.8 H から
 */
TEST(SimInverterTest, MotorConstantsAndLimits)
{
    SimInverter inv;
    sim_inverter_init(&inv, 20.0f, 0.5f);
    EXPECT_EQ(sim_inverter_get_load_ohm(&inv), 20.0f);
    EXPECT_EQ(sim_inverter_get_inductance_h(&inv), 0.5f);
    EXPECT_NEAR(sim_inverter_get_max_load_ohm(&inv, 0.01f), 50.0f, 1e-4);
    EXPECT_NEAR(sim_inverter_get_min_inductance_h(&inv, 0.01f), 0.2f, 1e-4);

    sim_inverter_set_inductance_h(&inv, 1.0f);
    sim_inverter_set_load_ohm(&inv, 80.0f);
    EXPECT_EQ(sim_inverter_get_load_ohm(&inv), 80.0f);
    EXPECT_EQ(sim_inverter_get_inductance_h(&inv), 1.0f);
    EXPECT_NEAR(sim_inverter_get_max_load_ohm(&inv, 0.01f), 100.0f, 1e-4);
    EXPECT_NEAR(sim_inverter_get_min_inductance_h(&inv, 0.01f), 0.8f, 1e-4);
}

/**
 * @test IT-HSIM-06 仮想 PMSM の定数・負荷トルク・ゲートの状態を読み書きできる
 * @par 目的
 * main が Hardware 層を直接使わずに、モータの条件を変え、今の値を波形に出せることを確認する。
 * @verifies SPEC-PARAM-009 SPEC-PARAM-010
 * @par 技法
 * 書いた値と読んだ値の一致、状態の変化（ゲート遮断 → 有効 → 遮断）
 * @par 手順
 * -# 標準の定数で作って読む
 * -# 負荷トルクを 2 N·m、鎖交磁束を 0.4 Wb に変えて読む
 * -# HAL から電圧を出し、続けて遮断する
 * @par 期待値
 * - 手順 1: 標準の定数、0 N·m、ゲート遮断
 * - 手順 2: 2 N·m、0.4 Wb。ほかの定数は変わらない
 * - 手順 3: ゲートは有効、遮断の順
 */
TEST(SimVecInverterTest, MotorConstantsLoadAndGate)
{
    SimVecInverter inv;
    sim_vec_inverter_init(&inv, &kPmsm);
    const HalVectorInverter hal = sim_vec_inverter_as_hal(&inv);
    SimVecInverterConfig cfg = sim_vec_inverter_get_config(&inv);
    EXPECT_EQ(cfg.flux_wb, kPmsm.flux_wb);
    EXPECT_EQ(sim_vec_inverter_get_load_torque(&inv), 0.0f);
    EXPECT_FALSE(sim_vec_inverter_is_gate_on(&inv));

    sim_vec_inverter_set_load_torque(&inv, 2.0f);
    cfg.flux_wb = 0.4f;
    sim_vec_inverter_set_config(&inv, &cfg);
    EXPECT_EQ(sim_vec_inverter_get_load_torque(&inv), 2.0f);
    EXPECT_EQ(sim_vec_inverter_get_config(&inv).flux_wb, 0.4f);
    EXPECT_EQ(sim_vec_inverter_get_config(&inv).r_ohm, kPmsm.r_ohm);

    hal.set_phase_voltages(hal.ctx, 1.0f, -0.5f, -0.5f);
    EXPECT_TRUE(sim_vec_inverter_is_gate_on(&inv));
    hal.gate_shutdown(hal.ctx);
    EXPECT_FALSE(sim_vec_inverter_is_gate_on(&inv));
}

/**
 * @test IT-HSIM-07 仮想 PMSM の物理量をまとめて読める
 * @par 目的
 * 波形で観測する三相の電流と電圧・機械角・速度・トルクが、仮想 PMSM の今の値であることを確認する。
 * @verifies SPEC-PARAM-009
 * @par 技法
 * 計算式との一致、HAL から読んだ値との一致、状態の変化（通電 → 遮断）
 * @par 手順
 * -# 始めの値を読む
 * -# U・V・W 相に 0・5√3・−5√3 V（電気角 0 では q 軸に 10 V）を指令し、100 µs を 2 回進めて読む
 * -# 遮断して、1 回進めて読む
 * @par 期待値
 * - 手順 1: すべて 0
 * - 手順 2: 電圧は指令した値。電流と角度は HAL から読んだ値と同じ。
 *   速度は、1 回目に流れた 0.2 A（10 V × 100 µs ÷ 5 mH）によるトルク 0.12 N·m が 100 µs 働いた 0.0024 rad/s（誤差 1e-5 以内）、
 *   トルクは 1.5 × 極対数 2 × 0.2 Wb × q 軸電流（三相の電流から求めた大きさ。誤差 1e-4 N·m 以内）
 * - 手順 3: 電流・電圧・トルクは 0、速度は 0 より大きい
 */
TEST(SimVecInverterTest, MeasuresPhysicalQuantities)
{
    SimVecInverter inv;
    sim_vec_inverter_init(&inv, &kPmsm);
    const HalVectorInverter hal = sim_vec_inverter_as_hal(&inv);
    SimVecMeasure m = sim_vec_inverter_measure(&inv);
    for (const float v : {m.iu_a, m.iv_a, m.iw_a, m.vu_v, m.vv_v, m.vw_v, m.angle_rad, m.speed_rad_s, m.torque_nm}) {
        EXPECT_EQ(v, 0.0f);
    }

    const float v5 = 5.0f * std::sqrt(3.0f);
    hal.set_phase_voltages(hal.ctx, 0.0f, v5, -v5);
    sim_vec_inverter_step(&inv, 1e-4f);
    sim_vec_inverter_step(&inv, 1e-4f);
    m = sim_vec_inverter_measure(&inv);
    float iu;
    float iv;
    float iw;
    hal.read_phase_currents(hal.ctx, &iu, &iv, &iw);
    EXPECT_EQ(m.iu_a, iu);
    EXPECT_EQ(m.iv_a, iv);
    EXPECT_EQ(m.iw_a, iw);
    EXPECT_EQ(m.vu_v, 0.0f);
    EXPECT_EQ(m.vv_v, v5);
    EXPECT_EQ(m.vw_v, -v5);
    EXPECT_EQ(m.angle_rad, hal.read_rotor_angle_rad(hal.ctx));
    EXPECT_NEAR(m.speed_rad_s, 0.6f * 0.2f * 1e-4f / 0.005f, 1e-5);
    EXPECT_NEAR(m.torque_nm, 0.6 * std::sqrt(2.0 / 3.0 * (iu * iu + iv * iv + iw * iw)), 1e-4);

    hal.gate_shutdown(hal.ctx);
    sim_vec_inverter_step(&inv, 1e-4f);
    m = sim_vec_inverter_measure(&inv);
    for (const float v : {m.iu_a, m.iv_a, m.iw_a, m.vu_v, m.vv_v, m.vw_v, m.torque_nm}) {
        EXPECT_EQ(v, 0.0f);
    }
    EXPECT_GT(m.speed_rad_s, 0.0f);
}

}  // namespace
