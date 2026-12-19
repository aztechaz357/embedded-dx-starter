/**
 * @file test_hardware_sim_pmsm.cpp
 * @brief Hardware 層（仮想 PMSM）のコンポーネントテスト（UT-PMSM-01〜08）
 *
 * @par テスト対象
 * sim_pmsm.h の仮想 PMSM（dq 軸の電圧方程式と運動方程式）。HAL の実装は test_hal_sim.cpp で確かめる。
 * 制御器は使わず、テストが三相の電圧を直接与える。
 *
 * @par 共通の前提条件
 * - パラメータは DefaultPmsmConfig()（製品と同じ値。spec/usdm/25_vector_control.yaml）:
 *   R = 0.5 Ω、L = 5 mH、鎖交磁束 0.2 Wb、J = 0.005 kg·m²、B = 0.001 N·m·s/rad、極対数 2
 * - 積分刻みは制御周期と同じ kDt = 100 µs
 * - 期待値は、モータの式を倍精度で計算する
 *
 * @par テスト技法
 * 代表値（よく知られた角度での変換の向き）、モータの式から求めた定常状態との比較、状態の変化（ゲート遮断・負荷）。
 * テストケース ID はテスト設計書と対応する。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>

#include "sim_pmsm.h"

namespace {

/** @brief 積分刻み [s]（制御周期と同じ） */
constexpr float kDt = 1e-4f;
/** @brief 円周率（倍精度） */
constexpr double kPi = 3.14159265358979323846;

/**
 * @brief 製品と同じパラメータ（spec/usdm/25_vector_control.yaml）
 * @return 仮想 PMSM のパラメータ
 */
SimPmsmConfig DefaultPmsmConfig()
{
    SimPmsmConfig cfg{};
    cfg.r_ohm = 0.5f;
    cfg.l_h = 0.005f;
    cfg.flux_wb = 0.2f;
    cfg.inertia_kgm2 = 0.005f;
    cfg.friction_nms = 0.001f;
    cfg.pole_pairs = 2.0f;
    return cfg;
}

/** @brief 仮想 PMSM を用意するフィクスチャ */
class SimPmsmTest : public ::testing::Test {
protected:
    /** @brief 製品と同じパラメータで初期化する */
    void SetUp() override
    {
        const SimPmsmConfig cfg = DefaultPmsmConfig();
        sim_pmsm_init(&m_, &cfg);
    }

    /**
     * @brief 回転子に対する向き（dq 軸）で決めた電圧を、今の機械角で三相に直して与える
     * @param vd d 軸の電圧 [V]
     * @param vq q 軸の電圧 [V]
     */
    void ApplyDqVoltage(double vd, double vq)
    {
        const double theta_e = static_cast<double>(m_.cfg.pole_pairs) * static_cast<double>(m_.angle_rad);
        const double alpha = (vd * std::cos(theta_e)) - (vq * std::sin(theta_e));
        const double beta = (vd * std::sin(theta_e)) + (vq * std::cos(theta_e));
        const double vu = alpha;
        const double vv = (-0.5 * alpha) + (std::sqrt(3.0) / 2.0 * beta);
        const double vw = (-0.5 * alpha) - (std::sqrt(3.0) / 2.0 * beta);
        sim_pmsm_apply_voltages(&m_, static_cast<float>(vu), static_cast<float>(vv), static_cast<float>(vw));
    }

    SimPmsm m_{};          /**< テスト対象の仮想 PMSM */
};

/**
 * @test UT-PMSM-01 初期化すると停止・電流 0 A・機械角 0 rad・ゲート遮断になる
 * @par 目的
 * シミュレーションの開始時に、モータが止まっていて、電流も流れていないことを確認する。
 * @verifies SPEC-VEC-018
 * @par 技法
 * 初期状態の確認
 * @par 手順
 * -# sim_pmsm_init の直後に、三相の電流と機械角を読む
 * @par 期待値
 * - 三相の電流 0 A、機械角 0 rad、発生トルク 0 N·m、ゲート遮断
 */
TEST_F(SimPmsmTest, InitStartsAtRest)
{
    float iu = 1.0f;
    float iv = 1.0f;
    float iw = 1.0f;
    sim_pmsm_get_currents(&m_, &iu, &iv, &iw);
    EXPECT_EQ(iu, 0.0f);
    EXPECT_EQ(iv, 0.0f);
    EXPECT_EQ(iw, 0.0f);
    EXPECT_EQ(sim_pmsm_get_angle_rad(&m_), 0.0f);
    EXPECT_EQ(sim_pmsm_torque_nm(&m_), 0.0f);
    EXPECT_FALSE(m_.gate_on);
}

/**
 * @test UT-PMSM-02 三相の電圧を、回転子の角度に合わせて dq 軸の電圧として受け取る
 * @par 目的
 * 電圧の座標変換の向き（電気角 = 極対数 × 機械角、d 軸 = 磁石の N 極の向き）が正しいことを確認する。
 * @verifies SPEC-VEC-018
 * @par 技法
 * 代表値（機械角 π/4 = 電気角 π/2。d 軸が β 軸と重なる）
 * @par 前提
 * 停止中（ω = 0）、電流 0 A、機械角 π/4 rad
 * @par 手順
 * -# U 相 0 V・V 相 5√3 V・W 相 −5√3 V（d 軸 10 V・q 軸 0 V に当たる）を与え、1 ステップ進める
 * @par 期待値
 * - d 軸電流 = 10 V × 100 µs ÷ 5 mH = 0.2 A、q 軸電流 = 0 A（誤差 1e-5 A 以内）
 */
TEST_F(SimPmsmTest, VoltageInputUsesRotorFrame)
{
    m_.angle_rad = static_cast<float>(kPi / 4.0);
    const float v = static_cast<float>(5.0 * std::sqrt(3.0));
    sim_pmsm_apply_voltages(&m_, 0.0f, v, -v);
    EXPECT_TRUE(m_.gate_on);
    sim_pmsm_step(&m_, kDt);
    EXPECT_NEAR(m_.id_a, 0.2, 1e-5);
    EXPECT_NEAR(m_.iq_a, 0.0, 1e-5);
}

/**
 * @test UT-PMSM-03 dq 軸の電流を、回転子の角度に合わせて三相の電流として返す
 * @par 目的
 * 電流の座標変換の向きが、電圧の変換（UT-PMSM-02）と同じ向きであることを確認する。
 * @verifies SPEC-VEC-018
 * @par 技法
 * 代表値（機械角 π/4 = 電気角 π/2）
 * @par 前提
 * d 軸電流 0 A、q 軸電流 2 A、機械角 π/4 rad
 * @par 手順
 * -# 三相の電流と機械角を読む
 * @par 期待値
 * - U 相 −2 A、V 相 1 A、W 相 1 A（誤差 1e-5 A 以内。q 軸は d 軸より電気角で π/2 進む）
 * - 機械角 π/4 rad
 */
TEST_F(SimPmsmTest, PhaseCurrentsFollowRotorAngle)
{
    m_.iq_a = 2.0f;
    m_.angle_rad = static_cast<float>(kPi / 4.0);
    float iu = 0.0f;
    float iv = 0.0f;
    float iw = 0.0f;
    sim_pmsm_get_currents(&m_, &iu, &iv, &iw);
    EXPECT_NEAR(iu, -2.0, 1e-5);
    EXPECT_NEAR(iv, 1.0, 1e-5);
    EXPECT_NEAR(iw, 1.0, 1e-5);
    EXPECT_FLOAT_EQ(sim_pmsm_get_angle_rad(&m_), static_cast<float>(kPi / 4.0));
}

/**
 * @test UT-PMSM-04 機械角は速度で進み、0〜2π に収まる
 * @par 目的
 * 位置センサの代わりに返す機械角が、正転・逆転のどちらでも 0〜2π の範囲で連続して進むことを確認する。
 * @verifies SPEC-VEC-018
 * @par 技法
 * 境界値分析（2π をまたぐ・0 をまたぐ）
 * @par 前提
 * ゲート遮断（電流 0 A）、負荷 0 N·m
 * @par 手順
 * -# 機械角 6.275 rad・速度 100 rad/s で 1 ステップ進める
 * -# 機械角 0.005 rad・速度 −100 rad/s で 1 ステップ進める
 * @par 期待値
 * - 手順 1: 機械角 = 6.275 + 0.01 − 2π ≒ 0.0018 rad。速度は摩擦の分だけ小さくなる（100 − 100 µs × 0.1 ÷ 0.005 = 99.998 rad/s）
 * - 手順 2: 機械角 = 0.005 − 0.01 + 2π ≒ 6.2782 rad
 */
TEST_F(SimPmsmTest, AngleWrapsAndTracksSpeed)
{
    m_.angle_rad = 6.275f;
    m_.speed_rad_s = 100.0f;
    sim_pmsm_step(&m_, kDt);
    EXPECT_NEAR(m_.angle_rad, 6.285 - (2.0 * kPi), 1e-5);
    EXPECT_NEAR(m_.speed_rad_s, 99.998, 1e-4);

    m_.angle_rad = 0.005f;
    m_.speed_rad_s = -100.0f;
    sim_pmsm_step(&m_, kDt);
    EXPECT_NEAR(m_.angle_rad, -0.005 + (2.0 * kPi), 1e-5);
}

/**
 * @test UT-PMSM-05 定常状態の電流・トルク・速度が、モータの式から計算した値と一致する
 * @par 目的
 * 仮想 PMSM の電圧方程式・トルク・運動方程式の組み合わせが正しく、制御器の確認の土台にできることを確認する。
 * @verifies SPEC-VEC-021
 * @par 技法
 * モータの式から求めた定常状態との比較。目標の速度を電気角 50 Hz（機械角速度 ω = 50π rad/s）、負荷 1 N·m とし、
 * 定常で d 軸電流 0 A になる dq 軸の電圧を式から求めて与え続ける
 * - q 軸電流 iq = (負荷 + B ω) ÷ (1.5 × 極対数 × 鎖交磁束) ≒ 1.9285 A
 * - d 軸の電圧 = −ω_e L iq、q 軸の電圧 = R iq + ω_e × 鎖交磁束（ω_e = 極対数 × ω）
 * @par 前提
 * 停止中から始める
 * @par 手順
 * -# 負荷を 1 N·m にし、毎ステップ、今の機械角で上の dq 軸の電圧を三相に直して与え、2 s 進める
 * @par 期待値
 * - 速度 = 50π rad/s（誤差 0.1% 以内）
 * - q 軸電流 = 1.9285 A（誤差 2e-3 A 以内）、d 軸電流 = 0 A（誤差 5e-3 A 以内）
 * - 発生トルク = 負荷 ＋ 摩擦 = 1 + B ω（誤差 1e-3 N·m 以内）
 * - 三相の電流から求めた振幅 √(2/3 × (iu² + iv² + iw²)) = q 軸電流（誤差 2e-3 A 以内）
 *
 * 単精度の速度（約 157 rad/s）は、1 ステップの増分が 1.5e-5 rad/s（最小の刻みの半分）より小さいと変わらなくなる。
 * このため速度は理論値の 0.01% 手前で止まり、q 軸の電圧方程式を通して d 軸電流に約 0.002 A の差が残る。
 */
TEST_F(SimPmsmTest, SteadyStateMatchesTheory)
{
    const double p = 2.0;
    const double r = 0.5;
    const double l = 0.005;
    const double flux = 0.2;
    const double b = 0.001;
    const double load = 1.0;
    const double omega_m = 50.0 * kPi;
    const double omega_e = p * omega_m;
    const double iq = (load + (b * omega_m)) / (1.5 * p * flux);
    const double vd = -omega_e * l * iq;
    const double vq = (r * iq) + (omega_e * flux);

    sim_pmsm_set_load_torque(&m_, static_cast<float>(load));
    for (int k = 0; k < 20000; ++k) {
        ApplyDqVoltage(vd, vq);
        sim_pmsm_step(&m_, kDt);
    }

    EXPECT_NEAR(m_.speed_rad_s, omega_m, omega_m * 1e-3);
    EXPECT_NEAR(m_.id_a, 0.0, 5e-3);
    EXPECT_NEAR(m_.iq_a, iq, 2e-3);
    EXPECT_NEAR(sim_pmsm_torque_nm(&m_), load + (b * omega_m), 1e-3);
    float iu = 0.0f;
    float iv = 0.0f;
    float iw = 0.0f;
    sim_pmsm_get_currents(&m_, &iu, &iv, &iw);
    const double amp = std::sqrt(2.0 / 3.0 * ((iu * iu) + (iv * iv) + (iw * iw)));
    EXPECT_NEAR(amp, iq, 2e-3);
}

/**
 * @test UT-PMSM-06 ゲートを遮断すると電流は 0 A になり、摩擦と負荷で減速して止まる
 * @par 目的
 * 異常停止の後に、モータがトルクを出さずに惰性で止まることと、負荷で逆向きに回り出さないことを確認する。
 * @verifies SPEC-VEC-019, SPEC-VEC-020
 * @par 技法
 * 状態の変化（通電中 → ゲート遮断）
 * @par 前提
 * 速度 100 rad/s、d 軸電流 1 A、q 軸電流 2 A、負荷 1 N·m、ゲート有効
 * @par 手順
 * -# sim_pmsm_open_gate を呼び、1 ステップ進める
 * -# 続けて 1 s 進める
 * @par 期待値
 * - 手順 1: d 軸・q 軸電流 0 A、三相の電流 0 A、発生トルク 0 N·m、ゲート遮断
 * - 手順 1: 速度 = 100 − 100 µs × (B × 100 + 1) ÷ J = 99.978 rad/s（誤差 1e-4 以内）
 * - 手順 2: 途中の速度は −0.022 rad/s（負荷が 1 ステップだけ逆向きに効いた分）を下回らず、最後は 0.022 rad/s 以下
 */
TEST_F(SimPmsmTest, GateOffZeroCurrentAndCoasts)
{
    sim_pmsm_set_load_torque(&m_, 1.0f);
    sim_pmsm_apply_voltages(&m_, 10.0f, 0.0f, -10.0f);
    m_.speed_rad_s = 100.0f;
    m_.id_a = 1.0f;
    m_.iq_a = 2.0f;

    sim_pmsm_open_gate(&m_);
    sim_pmsm_step(&m_, kDt);
    EXPECT_FALSE(m_.gate_on);
    EXPECT_EQ(m_.id_a, 0.0f);
    EXPECT_EQ(m_.iq_a, 0.0f);
    EXPECT_EQ(sim_pmsm_torque_nm(&m_), 0.0f);
    float iu = 1.0f;
    float iv = 1.0f;
    float iw = 1.0f;
    sim_pmsm_get_currents(&m_, &iu, &iv, &iw);
    EXPECT_EQ(iu, 0.0f);
    EXPECT_EQ(iv, 0.0f);
    EXPECT_EQ(iw, 0.0f);
    EXPECT_NEAR(m_.speed_rad_s, 99.978, 1e-4);

    float lowest = m_.speed_rad_s;
    for (int k = 0; k < 10000; ++k) {
        sim_pmsm_step(&m_, kDt);
        lowest = std::fmin(lowest, m_.speed_rad_s);
    }
    EXPECT_GE(lowest, -0.0221f);
    EXPECT_LE(std::fabs(m_.speed_rad_s), 0.0221f);
}

/**
 * @test UT-PMSM-07 負荷トルクは正の向きに回っている間だけ働く
 * @par 目的
 * 指令 torque で変えた負荷が回転を妨げる向きに働き、止まっているモータを逆向きに回さないことを確認する。
 * @verifies SPEC-VEC-020
 * @par 技法
 * 同値分割（停止中 / 正転中）
 * @par 前提
 * ゲート遮断（電流 0 A）
 * @par 手順
 * -# 停止中に負荷を 1 N·m にして、1000 ステップ進める
 * -# 速度 10 rad/s で負荷 0 N·m と 2 N·m のときに 1 ステップずつ進め、速度の減り方を比べる
 * @par 期待値
 * - 手順 1: 速度 0 rad/s、機械角 0 rad のまま
 * - 手順 2: 負荷 2 N·m のほうが 100 µs × 2 ÷ J = 0.04 rad/s だけ多く減る（誤差 1e-5 以内）
 */
TEST_F(SimPmsmTest, LoadActsOnlyWhileForward)
{
    sim_pmsm_set_load_torque(&m_, 1.0f);
    for (int k = 0; k < 1000; ++k) {
        sim_pmsm_step(&m_, kDt);
    }
    EXPECT_EQ(m_.speed_rad_s, 0.0f);
    EXPECT_EQ(m_.angle_rad, 0.0f);

    sim_pmsm_set_load_torque(&m_, 0.0f);
    m_.speed_rad_s = 10.0f;
    sim_pmsm_step(&m_, kDt);
    const float no_load = m_.speed_rad_s;

    sim_pmsm_set_load_torque(&m_, 2.0f);
    m_.speed_rad_s = 10.0f;
    sim_pmsm_step(&m_, kDt);
    EXPECT_NEAR(no_load - m_.speed_rad_s, 0.04, 1e-5);
}

/**
 * @test UT-PMSM-08 定数を変えても、その瞬間の電流・速度・角度と、極対数は変わらない
 * @par 目的
 * 動作中にモータの定数を変えたときに、実際にはない電流や角度の飛びが波形に出ないことを確認する。
 * @verifies SPEC-PARAM-010
 * @par 技法
 * 状態の変化の前後の比較
 * @par 手順
 * -# q 軸に 5 V を 100 周期かけて回す
 * -# 巻線抵抗を 2 Ω、極対数を 3 にした定数を渡す
 * @par 期待値
 * - 三相の電流と機械角は、変える前と同じ。巻線抵抗は 2 Ω、極対数は 2 のまま
 */
TEST_F(SimPmsmTest, ConfigChangeKeepsStateAndPolePairs)
{
    for (int i = 0; i < 100; ++i) {
        ApplyDqVoltage(0.0, 5.0);
        sim_pmsm_step(&m_, kDt);
    }
    float before[3];
    float after[3];
    sim_pmsm_get_currents(&m_, &before[0], &before[1], &before[2]);
    const float angle = sim_pmsm_get_angle_rad(&m_);
    ASSERT_NE(angle, 0.0f);

    SimPmsmConfig cfg = DefaultPmsmConfig();
    cfg.r_ohm = 2.0f;
    cfg.pole_pairs = 3.0f;
    sim_pmsm_set_config(&m_, &cfg);

    sim_pmsm_get_currents(&m_, &after[0], &after[1], &after[2]);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(after[i], before[i]);
    }
    EXPECT_EQ(sim_pmsm_get_angle_rad(&m_), angle);
    EXPECT_EQ(m_.cfg.r_ohm, 2.0f);
    EXPECT_EQ(m_.cfg.pole_pairs, 2.0f);
}

}  // namespace
