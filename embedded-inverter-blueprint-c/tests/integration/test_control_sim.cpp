/**
 * @file test_control_sim.cpp
 * @brief Application 層から模擬モータまでのコンポーネント統合テスト（IT-CTRL-01〜05）
 *
 * @par テスト対象
 * control_task → app_state / app_vec → control_vf / control_vec・inverter_io → sim_inverter → 模擬モータ の
 * インタフェース。テストダブルは割り込み禁止とカウンタだけで、ほかは製品のコンポーネントをつなぐ。
 * sim_inv の起動・CSV の出力は通らない（それは system/ で確かめる）。
 *
 * @par 統合の順序
 * ボトムアップ。HAL ＋ 模擬モータ（test_hal_sim.cpp）を確かめた上に、Application 層と Middleware 層を重ねる。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>

#include "app_state.h"
#include "app_vec.h"
#include "control_task.h"
#include "inverter_io.h"
#include "sim_inverter.h"
#include "sim_vec_inverter.h"

namespace {

constexpr float kDt = 0.01f;      ///< V/f 制御の制御周期 [s]
constexpr float kVecDt = 1e-4f;   ///< ベクトル制御の制御周期 [s]
constexpr VfConfig kVf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};  ///< 製品と同じ V/f 制御の設定

/** @brief V/f 制御のソフトを模擬モータ（20 Ω、0.5 H）につなぐフィクスチャ */
class VfLoopTest : public ::testing::Test {
protected:
    /** @brief 下の層から順につなぐ */
    void SetUp() override
    {
        sim_inverter_init(&inv_, 20.0f, 0.5f);
        hal_ = sim_inverter_as_hal(&inv_);
        inverter_io_init(&io_, &hal_);
        app_init(&app_, &io_, &kVf);
    }
    /**
     * @brief 制御周期の処理とモータの 1 ステップを n 回くり返す
     * @param n 回数
     */
    void Run(int n)
    {
        for (int k = 0; k < n; ++k) {
            app_tick(&app_, kDt);
            sim_inverter_step(&inv_, kDt);
        }
    }
    SimInverter inv_{};  ///< 模擬インバータ
    HalInverter hal_{};  ///< 模擬インバータの HAL
    InverterIo io_{};    ///< Middleware 層の入出力
    AppContext app_{};   ///< Application 層
};

/**
 * @test IT-CTRL-01 V/f 制御の電圧が模擬モータに届き、流れた電流が Application 層に戻る
 * @par 目的
 * 電圧指令（下り）と電流の計測（上り）が、層の間で値も単位も変わらずに伝わることを確認する。
 * @verifies SPEC-ARCH-001 SPEC-VF-004 SPEC-PROT-001
 * @par 技法
 * インタフェースの両端の値の比較、計算式との一致（定常電流 = V ÷ R）
 * @par 手順
 * -# 50 Hz の運転指令を出し、200 周期（2 s）進める
 * @par 期待値
 * - RUN で 50 Hz・200 V、模擬モータに加わる電圧も 200 V
 * - Application 層の電流は 200 ÷ 20 = 10 A（誤差 0.01 A 以内）
 */
TEST_F(VfLoopTest, VoltageGoesDownAndCurrentComesBack)
{
    app_start(&app_, 50.0f);
    Run(200);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 50.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 200.0f);
    EXPECT_EQ(inv_.motor.voltage_v, app_get_voltage_v(&app_));
    EXPECT_NEAR(app_get_current_a(&app_), 10.0f, 0.01);
}

/**
 * @test IT-CTRL-02 負荷の急変で流れた過電流で止まり、模擬モータのゲートも遮断される
 * @par 目的
 * 過電流の判定から遮断までが層をまたいで働き、原因を除いてリセットすれば閉ループに戻ることを確認する。
 * @verifies SPEC-PROT-003 SPEC-PROT-008 SPEC-PROT-011
 * @par 技法
 * 状態遷移（RUN → FAULT → STOP → RUN）
 * @par 手順
 * -# 50 Hz で 200 周期運転し、負荷抵抗を 5 Ω にして 100 周期進める
 * -# 負荷抵抗を 20 Ω に戻し、リセットと 30 Hz の運転指令を出して 200 周期進める
 * @par 期待値
 * - 手順 1: FAULT で、模擬モータのゲートは無効。電流は減衰して 0.1 A 未満
 * - 手順 2: RUN で、電流は 4 × 30 ÷ 20 = 6 A（誤差 0.01 A 以内）
 */
TEST_F(VfLoopTest, OvercurrentOpensTheMotorGateAndCanRecover)
{
    app_start(&app_, 50.0f);
    Run(200);
    sim_inverter_set_load_ohm(&inv_, 5.0f);
    Run(100);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_FALSE(inv_.motor.gate_on);
    EXPECT_LT(std::fabs(hal_.read_current_a(hal_.ctx)), 0.1f);

    sim_inverter_set_load_ohm(&inv_, 20.0f);
    app_reset_fault(&app_);
    app_start(&app_, 30.0f);
    Run(200);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_NEAR(app_get_current_a(&app_), 6.0f, 0.01);
}

/** @brief ベクトル制御のソフトを仮想 PMSM につなぐフィクスチャ */
class VectorLoopTest : public ::testing::Test {
protected:
    /** @brief 下の層から順につなぐ（設定は sim_inv と同じ） */
    void SetUp() override
    {
        const SimVecInverterConfig motor = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};
        const VecConfig vec = {6.0f, 600.0f, 0.8f, 5.0f, 10.0f, 200.0f, 0.005f, 0.2f, 2.0f};
        sim_vec_inverter_init(&inv_, &motor);
        hal_ = sim_vec_inverter_as_hal(&inv_);
        vec_inverter_io_init(&io_, &hal_);
        vec_app_init(&app_, &io_, &kVf, &vec);
    }
    /**
     * @brief 制御周期の処理とモータの 1 ステップを seconds 秒分くり返す
     * @param seconds 時間 [s]
     */
    void Run(double seconds)
    {
        const long n = std::lround(seconds / 1e-4);
        for (long k = 0; k < n; ++k) {
            vec_app_tick(&app_, kVecDt);
            sim_vec_inverter_step(&inv_, kVecDt);
        }
    }
    SimVecInverter inv_{};     ///< 仮想 PMSM の模擬インバータ
    HalVectorInverter hal_{};  ///< 模擬インバータの HAL
    VecInverterIo io_{};       ///< Middleware 層の入出力
    VecAppContext app_{};      ///< Application 層
};

/**
 * @test IT-CTRL-03 ベクトル制御の閉ループで、速度と電流がモータの式の値に落ち着く
 * @par 目的
 * 三相の電流・機械角（上り）と三相の電圧（下り）を、相や軸を取り違えずにつないでいることを確認する。
 * 取り違えると回らないか、d 軸電流が残る。
 * @verifies SPEC-VEC-009 SPEC-VEC-010 SPEC-VEC-013 SPEC-VEC-021
 * @par 技法
 * 計算式との一致（定常の q 軸電流 = (負荷 + B × 機械角速度) ÷ (1.5 × 極対数 × 鎖交磁束)）
 * @par 手順
 * -# 負荷 1 N·m で 30 Hz の運転指令を出し、2 s 進める
 * @par 期待値
 * - RUN で、計測した速度と仮想 PMSM の速度がどちらも 30 Hz（誤差 0.05 Hz 以内）
 * - q 軸電流は (1 + 0.001 × 30π) ÷ 0.6 A、d 軸電流は 0 A（誤差 0.01 A 以内）
 */
TEST_F(VectorLoopTest, SpeedAndCurrentSettleToTheMotorEquation)
{
    const double pi = 3.14159265358979323846;
    sim_vec_inverter_set_load_torque(&inv_, 1.0f);
    vec_app_start(&app_, 30.0f);
    Run(2.0);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    EXPECT_NEAR(vec_app_get_speed_hz(&app_), 30.0f, 0.05);
    EXPECT_NEAR(inv_.pmsm.speed_rad_s * 2.0 / (2.0 * pi), 30.0, 0.05);
    const VecDq i = vec_app_get_current_dq(&app_);
    EXPECT_NEAR(i.q, (1.0 + (0.001 * 30.0 * pi)) / 0.6, 0.01);
    EXPECT_NEAR(i.d, 0.0, 0.01);
}

/**
 * @test IT-CTRL-04 停止指令で減速し、STOP になると仮想 PMSM のゲートが遮断される
 * @par 目的
 * 停止のときの遮断が、Application 層から仮想 PMSM まで届くことを確認する。
 * @verifies SPEC-VEC-014 SPEC-VEC-019
 * @par 技法
 * 状態遷移（RUN → STOP）
 * @par 手順
 * -# 20 Hz で 1 s 運転し、停止指令を出して 0.5 s 進める
 * @par 期待値
 * - STOP で、仮想 PMSM のゲートは無効、三相の電流はどれも 0 A
 */
TEST_F(VectorLoopTest, StopOpensTheMotorGate)
{
    vec_app_start(&app_, 20.0f);
    Run(1.0);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    vec_app_stop(&app_);
    Run(0.5);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FALSE(inv_.pmsm.gate_on);
    float iu = 1.0f;
    float iv = 1.0f;
    float iw = 1.0f;
    hal_.read_phase_currents(hal_.ctx, &iu, &iv, &iw);
    EXPECT_EQ(iu, 0.0f);
    EXPECT_EQ(iv, 0.0f);
    EXPECT_EQ(iw, 0.0f);
}

unsigned int g_count;  ///< 模擬のカウンタ

/**
 * @test IT-CTRL-05 制御周期の割り込みから、模擬モータまで一続きに動く
 * @par 目的
 * ファームウェアと同じ入口（control_task）からの運転・停止が、模擬モータまで届くことを確認する。
 * @verifies SPEC-TASK-001 SPEC-ARCH-001
 * @par 技法
 * 状態遷移（STOP → RUN → STOP）。割り込みはテストが control_task_on_timer を呼んで起こす
 * @par 手順
 * -# 25 Hz の運転指令を出し、割り込みを 200 回起こす
 * -# 停止指令を出し、割り込みを 100 回起こす
 * @par 期待値
 * - 手順 1: 状態の写しは RUN・25 Hz・100 V で、電流は 100 ÷ 20 = 5 A（誤差 0.01 A 以内）
 * - 手順 2: STOP で、模擬モータのゲートは無効
 */
TEST(ControlTaskLoopTest, TimerInterruptDrivesTheMotor)
{
    SimInverter inv;
    sim_inverter_init(&inv, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&inv);
    InverterIo io;
    inverter_io_init(&io, &hal);
    g_count = 0U;
    const ControlPort port = {[]() { return 0U; }, [](unsigned int) {}, []() { return g_count; }};
    ControlTask task;
    control_task_init(&task, &port, &io, &kVf, kDt, 1000U);
    const auto run = [&](int n) {
        for (int k = 0; k < n; ++k) {
            g_count += 1000U;
            control_task_on_timer(&task);
            sim_inverter_step(&inv, kDt);
        }
    };

    control_task_start(&task, 25.0f);
    run(200);
    const ControlStatus s = control_task_get_status(&task);
    EXPECT_EQ(s.state, INV_STATE_RUN);
    EXPECT_FLOAT_EQ(s.freq_hz, 25.0f);
    EXPECT_FLOAT_EQ(s.voltage_v, 100.0f);
    EXPECT_NEAR(s.current_a, 5.0f, 0.01);

    control_task_stop(&task);
    run(100);
    EXPECT_EQ(control_task_get_status(&task).state, INV_STATE_STOP);
    EXPECT_FALSE(inv.motor.gate_on);
}

}  // namespace
