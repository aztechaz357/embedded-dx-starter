/**
 * @file test_app_vec.cpp
 * @brief Application 層（app_vec）のコンポーネントテスト（UT-AVEC-01〜10）
 *
 * @par テスト対象
 * app_vec.h のベクトル制御のインバータ（状態遷移・保護・制御周期処理 vec_app_tick）。
 *
 * @par テスト構成
 * HAL の実装（sim_vec_inverter）はリンクせず、HAL に Fake（FakeVecHal）を注入する。
 * FakeVecHal は三相の電圧指令と呼び出し回数を記録し、三相の電流と機械角をテストから自由に設定できる。
 *
 * @par 共通の前提条件
 * - ランプと保護: accel_rate_hz_s = 50 Hz/s、oc_threshold_a = 15 A（V/f 制御と同じ）
 * - 電流制御・速度制御: 製品と同じ値（spec/usdm/25_vector_control.yaml）。極対数 2
 * - 周期 kDt = 100 µs（1 周期のランプ幅は 0.005 Hz）
 * - 各テストの開始時は STOP、電流 0 A、機械角 0 rad、HAL の呼び出し回数 0
 *
 * @par テスト技法
 * 状態遷移テスト（V/f 制御と同じ遷移）、代表値（電流の座標変換・電圧指令の向き）、境界値分析（過電流しきい値）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "app_vec.h"
#include "hal_inverter.h"
#include "inverter_io.h"

namespace {

/** @brief テストの制御周期 [s]（1 周期のランプ幅 = 0.005 Hz） */
constexpr float kDt = 1e-4f;
/** @brief 円周率（倍精度） */
constexpr double kPi = 3.14159265358979323846;

/** @brief ベクトル制御用 HAL のテストダブル（Fake） */
struct FakeVecHal {
    float iu = 0.0f;         ///< read_phase_currents() が返す U 相の電流 [A]（入力）
    float iv = 0.0f;         ///< 同 V 相 [A]（入力）
    float iw = 0.0f;         ///< 同 W 相 [A]（入力）
    float angle_rad = 0.0f;  ///< read_rotor_angle_rad() が返す機械角 [rad]（入力）
    bool hw_trip = false;    ///< poll_hw_trip() が返す値（入力。読むと消える）
    float vu = 0.0f;         ///< 最後の U 相の電圧指令 [V]
    float vv = 0.0f;         ///< 最後の V 相の電圧指令 [V]
    float vw = 0.0f;         ///< 最後の W 相の電圧指令 [V]
    int pwm_calls = 0;       ///< set_phase_voltages の呼び出し回数
    int shutdown_calls = 0;  ///< gate_shutdown の呼び出し回数
};

/**
 * @brief HalVectorInverter::set_phase_voltages の Fake 実装（引数と回数を記録する）
 * @param ctx FakeVecHal へのポインタ
 * @param vu  U 相の電圧指令 [V]
 * @param vv  V 相の電圧指令 [V]
 * @param vw  W 相の電圧指令 [V]
 */
void FakeSetVoltages(void *ctx, float vu, float vv, float vw)
{
    auto *f = static_cast<FakeVecHal *>(ctx);
    f->vu = vu;
    f->vv = vv;
    f->vw = vw;
    ++f->pwm_calls;
}

/**
 * @brief HalVectorInverter::read_phase_currents の Fake 実装
 * @param ctx      FakeVecHal へのポインタ
 * @param[out] iu  U 相の電流 [A]
 * @param[out] iv  V 相の電流 [A]
 * @param[out] iw  W 相の電流 [A]
 */
void FakeReadCurrents(void *ctx, float *iu, float *iv, float *iw)
{
    const auto *f = static_cast<const FakeVecHal *>(ctx);
    *iu = f->iu;
    *iv = f->iv;
    *iw = f->iw;
}

/**
 * @brief HalVectorInverter::read_rotor_angle_rad の Fake 実装
 * @param ctx FakeVecHal へのポインタ
 * @return 設定された機械角 [rad]
 */
float FakeReadAngle(void *ctx)
{
    return static_cast<FakeVecHal *>(ctx)->angle_rad;
}

/**
 * @brief HalVectorInverter::gate_shutdown の Fake 実装（回数を記録する）
 * @param ctx FakeVecHal へのポインタ
 */
void FakeShutdown(void *ctx)
{
    ++static_cast<FakeVecHal *>(ctx)->shutdown_calls;
}

/**
 * @brief HalVectorInverter::poll_hw_trip の Fake 実装（読むと記録を消す）
 * @param ctx FakeVecHal へのポインタ
 * @return 設定されたハードウェア遮断の記録
 */
bool FakePollHwTrip(void *ctx)
{
    auto *f = static_cast<FakeVecHal *>(ctx);
    const bool tripped = f->hw_trip;
    f->hw_trip = false;
    return tripped;
}

/** @brief Fake HAL を注入したベクトル制御のアプリを用意するフィクスチャ */
class VecAppTest : public ::testing::Test {
protected:
    /** @brief パラメータを設定し、Fake HAL を注入して初期化する */
    void SetUp() override
    {
        hal_.set_phase_voltages = FakeSetVoltages;
        hal_.read_phase_currents = FakeReadCurrents;
        hal_.read_rotor_angle_rad = FakeReadAngle;
        hal_.gate_shutdown = FakeShutdown;
        hal_.poll_hw_trip = FakePollHwTrip;
        hal_.ctx = &fake_;
        VfConfig ramp{};
        ramp.v_per_hz = 4.0f;
        ramp.max_voltage_v = 200.0f;
        ramp.accel_rate_hz_s = 50.0f;
        ramp.oc_threshold_a = 15.0f;
        ramp.oc_trip_count = OC_TRIP_COUNT;
        VecConfig vec{};
        vec.current_kp = 6.0f;
        vec.current_ki = 600.0f;
        vec.speed_kp = 0.8f;
        vec.speed_ki = 5.0f;
        vec.iq_max_a = 10.0f;
        vec.max_voltage_v = 200.0f;
        vec.l_h = 0.005f;
        vec.flux_wb = 0.2f;
        vec.pole_pairs = 2.0f;
        vec_inverter_io_init(&io_, &hal_);
        vec_app_init(&app_, &io_, &ramp, &vec);
    }

    /**
     * @brief Fake の三相の電流を、電気角 theta_e での dq 軸の電流 (id, iq) にする
     * @param id      d 軸電流 [A]
     * @param iq      q 軸電流 [A]
     * @param theta_e 電気角 [rad]
     */
    void SetDqCurrent(double id, double iq, double theta_e)
    {
        const double alpha = (id * std::cos(theta_e)) - (iq * std::sin(theta_e));
        const double beta = (id * std::sin(theta_e)) + (iq * std::cos(theta_e));
        fake_.iu = static_cast<float>(alpha);
        fake_.iv = static_cast<float>((-0.5 * alpha) + (std::sqrt(3.0) / 2.0 * beta));
        fake_.iw = static_cast<float>((-0.5 * alpha) - (std::sqrt(3.0) / 2.0 * beta));
    }

    /**
     * @brief n 周期進める
     * @param n 周期の数
     */
    void Tick(int n)
    {
        for (int i = 0; i < n; ++i) {
            vec_app_tick(&app_, kDt);
        }
    }

    FakeVecHal fake_{};       /**< Fake HAL の状態 */
    HalVectorInverter hal_{}; /**< 注入する HAL */
    VecInverterIo io_{};       ///< hal_ を使う Middleware 層の入出力
    VecAppContext app_{};     /**< テスト対象 */
};

/**
 * @test UT-AVEC-01 初期化すると STOP で、運転指令がなければ電圧を出さない
 * @par 目的
 * 起動直後にゲートを有効にしないことを確認する（V/f 制御の UT-APP-01 と同じ）。
 * @verifies SPEC-CMD-001
 * @par 技法
 * 状態遷移（初期状態と、指令なしの周期）
 * @par 手順
 * -# vec_app_init の直後の状態を見る
 * -# 指令なしで 10 周期進める
 * @par 期待値
 * - STOP、速度の目標 0 Hz、速度 0 Hz、電圧 0 V、電流 0 A
 * - set_phase_voltages・gate_shutdown は呼ばれない
 */
TEST_F(VecAppTest, InitStartsStopped)
{
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    Tick(10);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(vec_app_get_freq_hz(&app_), 0.0f);
    EXPECT_EQ(vec_app_get_speed_hz(&app_), 0.0f);
    EXPECT_EQ(vec_app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(vec_app_get_current_a(&app_), 0.0f);
    EXPECT_EQ(fake_.pwm_calls, 0);
    EXPECT_EQ(fake_.shutdown_calls, 0);
}

/**
 * @test UT-AVEC-02 運転指令で RUN になり、q 軸に電圧を出す（d 軸電流の目標は 0 A）
 * @par 目的
 * 速度制御 → 電流制御 → 三相の電圧指令 がつながり、電圧が回転子の q 軸の向きに出ることを確認する。
 * @verifies SPEC-CMD-002, SPEC-VEC-009, SPEC-VEC-010, SPEC-VEC-012
 * @par 技法
 * 代表値（停止中・機械角 0 rad = 電気角 0 で、q 軸が β 軸と重なる）
 * @par 手順
 * -# 運転指令 10 Hz を与え、1 周期進める
 * @par 期待値
 * - RUN、速度の目標 = 50 Hz/s × 100 µs = 0.005 Hz
 * - q 軸電流の目標 = 0.8 × 0.005 = 0.004 A、電圧 = 6.0 × 0.004 = 0.024 V（q 軸だけ）
 * - 三相の電圧: U 相 0 V、V 相 = √3/2 × 0.024 V、W 相 = −√3/2 × 0.024 V（誤差 1e-7 V 以内）
 * - set_phase_voltages の呼び出し 1 回
 */
TEST_F(VecAppTest, RunOutputsQAxisVoltage)
{
    vec_app_start(&app_, 10.0f);
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(vec_app_get_freq_hz(&app_), 0.005f);
    EXPECT_NEAR(vec_app_get_voltage_v(&app_), 0.024, 1e-7);
    EXPECT_NEAR(fake_.vu, 0.0, 1e-7);
    EXPECT_NEAR(fake_.vv, std::sqrt(3.0) / 2.0 * 0.024, 1e-7);
    EXPECT_NEAR(fake_.vw, -std::sqrt(3.0) / 2.0 * 0.024, 1e-7);
    EXPECT_EQ(fake_.pwm_calls, 1);
}

/**
 * @test UT-AVEC-03 三相の電流と機械角から、dq 軸の電流と速度を毎周期求める（STOP 中も）
 * @par 目的
 * 電流の座標変換に使う電気角（極対数 × 機械角）と、止まっている間も計測を続けることを確認する。
 * @verifies SPEC-VEC-010, SPEC-VEC-011, SPEC-VEC-017
 * @par 技法
 * 代表値（機械角 0.3 rad = 電気角 0.6 rad で、d 軸 1 A・q 軸 2 A）
 * @par 前提
 * STOP（運転指令なし）
 * @par 手順
 * -# 機械角 0.3 rad で 1 周期進める
 * -# 三相の電流を d 軸 1 A・q 軸 2 A に当たる値にし、機械角を 0.301 rad にして 1 周期進める
 * @par 期待値
 * - 手順 2: dq 軸の電流 = (1, 2) A、電流の大きさ = √5 A（誤差 1e-5 A 以内）
 * - 手順 2: 速度 = 2 × 0.001 rad ÷ (2π × 100 µs) ≒ 3.183 Hz（誤差 0.01 Hz 以内）
 * - STOP のまま、set_phase_voltages は呼ばれない
 */
TEST_F(VecAppTest, MeasuresDqCurrentAndSpeedWhileStopped)
{
    fake_.angle_rad = 0.3f;
    Tick(1);
    fake_.angle_rad = 0.301f;
    SetDqCurrent(1.0, 2.0, 2.0 * static_cast<double>(fake_.angle_rad));
    Tick(1);
    const VecDq i = vec_app_get_current_dq(&app_);
    EXPECT_NEAR(i.d, 1.0, 1e-5);
    EXPECT_NEAR(i.q, 2.0, 1e-5);
    EXPECT_NEAR(vec_app_get_current_a(&app_), std::sqrt(5.0), 1e-5);
    EXPECT_NEAR(vec_app_get_speed_hz(&app_), 2.0 * 0.001 / (2.0 * kPi * 1e-4), 0.01);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(fake_.pwm_calls, 0);
}

/**
 * @test UT-AVEC-04 三相のどれか 1 つでも過電流の周期が N 回続いたら FAULT にしてゲートを遮断する
 * @par 目的
 * 三相の電流のうち絶対値が最大のものでしきい値と比べること、しきい値ちょうどは正常とみなすこと、
 * NaN を過電流とみなすこと、V/f 制御と同じく過電流が N（= OC_TRIP_COUNT = 3）周期続いてからトリップすることを確認する。
 * @verifies SPEC-VEC-016, SPEC-PROT-001, SPEC-PROT-003, SPEC-PROT-010, SPEC-PROT-011
 * @par 技法
 * 境界値分析（15 A ちょうど・超え、連続 N − 1 回 / N 回）と同値分割（相ごと・NaN）
 * @par 前提
 * 運転指令 10 Hz で 10 周期運転（RUN）
 * @par 手順
 * -# W 相だけ −15 A（ちょうど）、ほかは 7.5 A にして 1 周期進める
 * -# W 相を −15.01 A にして N − 1 = 2 周期進める
 * -# さらに 1 周期進める
 * -# リセットし、V 相だけ NaN にして N = 3 周期進める（STOP 中）
 * -# リセットし、U 相だけ 16 A にして N = 3 周期進める（STOP 中）
 * @par 期待値
 * - 手順 1: RUN のまま
 * - 手順 2: RUN のまま、毎周期電圧を出す
 * - 手順 3: FAULT、速度の目標 0 Hz、電圧 0 V、gate_shutdown の呼び出し 1 回、この周期は電圧を出さない
 * - 手順 4: FAULT、gate_shutdown の呼び出し 2 回
 * - 手順 5: FAULT、gate_shutdown の呼び出し 3 回
 */
TEST_F(VecAppTest, OvercurrentOnAnyPhaseTrips)
{
    vec_app_start(&app_, 10.0f);
    Tick(10);
    const int pwm_before = fake_.pwm_calls;
    fake_.iu = 7.5f;
    fake_.iv = 7.5f;
    fake_.iw = -15.0f;
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);

    fake_.iw = -15.01f;
    Tick(static_cast<int>(OC_TRIP_COUNT) - 1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    EXPECT_EQ(fake_.pwm_calls, pwm_before + static_cast<int>(OC_TRIP_COUNT));

    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(vec_app_get_freq_hz(&app_), 0.0f);
    EXPECT_EQ(vec_app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, pwm_before + static_cast<int>(OC_TRIP_COUNT));

    fake_.iu = 0.0f;
    fake_.iv = std::numeric_limits<float>::quiet_NaN();
    fake_.iw = 0.0f;
    vec_app_reset_fault(&app_);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    Tick(static_cast<int>(OC_TRIP_COUNT));
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 2);

    fake_.iu = 16.0f;
    fake_.iv = 0.0f;
    vec_app_reset_fault(&app_);
    Tick(static_cast<int>(OC_TRIP_COUNT));
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 3);
}

/**
 * @test UT-AVEC-05 ハードウェア遮断の記録で FAULT にする
 * @par 目的
 * ベクトル制御でも、ハードウェアがゲートを遮断したことを V/f 制御と同じく扱うことを確認する。
 * @verifies SPEC-PROT-009
 * @par 技法
 * 状態遷移（RUN → FAULT）
 * @par 前提
 * 運転指令 10 Hz で 10 周期運転（RUN）
 * @par 手順
 * -# poll_hw_trip が true を返すようにして 1 周期進める
 * @par 期待値
 * - FAULT、gate_shutdown の呼び出し 1 回
 */
TEST_F(VecAppTest, HwTripCausesFault)
{
    vec_app_start(&app_, 10.0f);
    Tick(10);
    fake_.hw_trip = true;
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-AVEC-06 停止指令で速度の目標を下げ、0 Hz に達したら STOP にしてゲートを遮断する
 * @par 目的
 * 停止のしかたが V/f 制御と同じ（同じランプで下げ、0 Hz の周期は電圧を出さない）ことを確認する。
 * @verifies SPEC-CMD-005, SPEC-CMD-006, SPEC-VEC-014
 * @par 技法
 * 状態遷移（RUN → STOP）
 * @par 前提
 * 運転指令 1 Hz で 300 周期運転（速度の目標が 1 Hz に達する）
 * @par 手順
 * -# 停止指令を与え、STOP になるまで 1 周期ずつ進める
 * @par 期待値
 * - 200 周期（= 1 Hz ÷ 0.005 Hz）か、単精度の丸めで 1 周期遅れて 201 周期で STOP になる。それまでは RUN で、gate_shutdown は呼ばれない
 * - STOP になった周期: 速度の目標 0 Hz、電圧 0 V、gate_shutdown の呼び出し 1 回、この周期は電圧を出さない
 */
TEST_F(VecAppTest, StopRampsDownThenGateOff)
{
    vec_app_start(&app_, 1.0f);
    Tick(300);
    EXPECT_EQ(vec_app_get_freq_hz(&app_), 1.0f);
    vec_app_stop(&app_);
    int ticks = 0;
    int pwm_before = 0;
    while ((vec_app_get_state(&app_) == INV_STATE_RUN) && (ticks < 300)) {
        EXPECT_EQ(fake_.shutdown_calls, 0);
        pwm_before = fake_.pwm_calls;
        Tick(1);
        ++ticks;
    }
    EXPECT_GE(ticks, 200);
    EXPECT_LE(ticks, 201);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(vec_app_get_freq_hz(&app_), 0.0f);
    EXPECT_EQ(vec_app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, pwm_before);
}

/**
 * @test UT-AVEC-07 FAULT 中は運転指令を無視し、リセット後の運転は積分項を消してから始める
 * @par 目的
 * FAULT からの復帰が V/f 制御と同じ手順であることと、前の運転の積分項が次の運転の電圧に残らないことを確認する。
 * @verifies SPEC-PROT-006, SPEC-PROT-008, SPEC-VEC-005
 * @par 技法
 * 状態遷移（FAULT → STOP → RUN）と無効遷移（FAULT 中の運転指令）
 * @par 前提
 * 運転指令 10 Hz で 100 周期運転し（積分項がたまる）、ハードウェア遮断で FAULT
 * @par 手順
 * -# 運転指令 10 Hz を与えて 1 周期進める
 * -# リセットし、運転指令 10 Hz を与えて 1 周期進める
 * @par 期待値
 * - 手順 1: FAULT のまま、電圧を出さない
 * - 手順 2: RUN、電圧は初めての運転の 1 周期目と同じ 0.024 V（誤差 1e-7 V 以内）
 */
TEST_F(VecAppTest, FaultIgnoresStartAndRestartClearsIntegrals)
{
    vec_app_start(&app_, 10.0f);
    Tick(100);
    fake_.hw_trip = true;
    Tick(1);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    const int pwm_before = fake_.pwm_calls;

    vec_app_start(&app_, 10.0f);
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, pwm_before);

    vec_app_reset_fault(&app_);
    vec_app_reset_fault(&app_); /* FAULT 以外では何もしない */
    vec_app_start(&app_, 10.0f);
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    EXPECT_NEAR(vec_app_get_voltage_v(&app_), 0.024, 1e-7);
}

/**
 * @test UT-AVEC-08 RUN 中の電圧は上限の円に収まる
 * @par 目的
 * 大きな電流の誤差があっても、三相の電圧指令がインバータの出せる大きさを超えないことを確認する。
 * @verifies SPEC-VEC-007, SPEC-VEC-010
 * @par 技法
 * 境界値分析（電圧の上限）
 * @par 前提
 * 運転指令 10 Hz で RUN
 * @par 手順
 * -# q 軸電流 −14 A（目標から大きく外れた値）を計測させて 300 周期進める
 * @par 期待値
 * - 電圧ベクトルの大きさ = 200 V（誤差 1e-3 V 以内）
 * - 三相の電圧の振幅 √(2/3 × (vu² + vv² + vw²)) も 200 V 以下（誤差 1e-3 V 以内）
 */
TEST_F(VecAppTest, VoltageStaysInsideCircle)
{
    vec_app_start(&app_, 10.0f);
    SetDqCurrent(0.0, -14.0, 0.0);
    Tick(300);
    EXPECT_NEAR(vec_app_get_voltage_v(&app_), 200.0, 1e-3);
    const double amp = std::sqrt(2.0 / 3.0 *
                                 ((static_cast<double>(fake_.vu) * fake_.vu) +
                                  (static_cast<double>(fake_.vv) * fake_.vv) +
                                  (static_cast<double>(fake_.vw) * fake_.vw)));
    EXPECT_LE(amp, 200.0 + 1e-3);
}

/**
 * @test UT-AVEC-09 制御の内部の値を読める。RUN でなければ、電流の目標と電圧指令は 0
 * @par 目的
 * 波形に出す値が、実際に HAL へ出した電圧と合っていて、止まった後に古い値が残らないことを確認する。
 * @verifies SPEC-PARAM-009
 * @par 技法
 * 計算式との一致、状態遷移（STOP → RUN → FAULT、RUN → STOP）
 * @par 手順
 * -# 初期化の直後に読む
 * -# 10 Hz の運転指令を与え、1 周期進めて読む
 * -# しきい値を超える電流（20 A）を 1 周期、続けて FAULT になるまで与えて読む
 * -# 初期化し直し、運転を始めてから、停止指令を与えて STOP になるまで進めて読む
 * @par 期待値
 * - 手順 1: 目標・運転指令・回数・電圧指令はすべて 0
 * - 手順 2: 目標 10 Hz、運転指令あり、q 軸電流の目標 0.004 A、q 軸の電圧 = 出力電圧 = 0.024 V
 * - 手順 3: 1 周期目の回数は 1。FAULT では電流の目標と電圧指令が 0
 * - 手順 4: 電流の目標と電圧指令は 0、運転指令なし
 */
TEST_F(VecAppTest, ExposesInternalValues)
{
    const auto expect_no_output = [this]() {
        EXPECT_EQ(vec_app_get_current_ref_dq(&app_).d, 0.0f);
        EXPECT_EQ(vec_app_get_current_ref_dq(&app_).q, 0.0f);
        EXPECT_EQ(vec_app_get_voltage_dq(&app_).d, 0.0f);
        EXPECT_EQ(vec_app_get_voltage_dq(&app_).q, 0.0f);
    };
    expect_no_output();
    EXPECT_FALSE(vec_app_get_run_cmd(&app_));
    EXPECT_EQ(vec_app_get_oc_count(&app_), 0U);
    EXPECT_EQ(vf_get_target_hz(vec_app_get_ramp(&app_)), 0.0f);

    vec_app_start(&app_, 10.0f);
    Tick(1);
    EXPECT_TRUE(vec_app_get_run_cmd(&app_));
    EXPECT_EQ(vf_get_target_hz(vec_app_get_ramp(&app_)), 10.0f);
    EXPECT_NEAR(vec_app_get_current_ref_dq(&app_).q, 0.004, 1e-7);
    EXPECT_NEAR(vec_app_get_voltage_dq(&app_).q, 0.024, 1e-7);
    EXPECT_FLOAT_EQ(vec_app_get_voltage_v(&app_), vec_app_get_voltage_dq(&app_).q);
    EXPECT_GT(vec_app_get_controller(&app_)->speed_integral_a, 0.0f);

    SetDqCurrent(0.0, 20.0, 0.0);
    Tick(1);
    EXPECT_EQ(vec_app_get_oc_count(&app_), 1U);
    Tick(OC_TRIP_COUNT);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    expect_no_output();

    SetUp();
    SetDqCurrent(0.0, 0.0, 0.0);
    vec_app_start(&app_, 10.0f);
    Tick(10);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    vec_app_stop(&app_);
    Tick(20);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_STOP);
    expect_no_output();
    EXPECT_FALSE(vec_app_get_run_cmd(&app_));
}

/**
 * @test UT-AVEC-10 保護と上限の値は STOP のときだけ変えられ、変えた後の値で FAULT になる
 * @par 目的
 * RUN と FAULT の間は保護の値を変えられず、STOP で下げたしきい値が実際の保護に使われることを確認する。
 * @verifies SPEC-PARAM-003 SPEC-PARAM-008
 * @par 技法
 * 状態遷移（STOP・RUN・FAULT）× 設定値の種類
 * @par 手順
 * -# STOP で過電流しきい値を 5 A、q 軸電流の上限を 4 A にする。16 A も指定する。上限の範囲を読む
 * -# 運転を始め、保護と上限の値、ゲインと加減速レートを変えようとする
 * -# 6 A を流して FAULT にし、しきい値を 15 A に戻そうとする
 * @par 期待値
 * - 手順 1: 5 A と 4 A は受け付け、16 A は範囲の外。q 軸電流の上限の最大は、始めの 10 A のまま
 * - 手順 2: 保護と上限の値は断り、ゲインと加減速レートは受け付ける
 * - 手順 3: 3 回目の判定で FAULT になり、しきい値の変更は断る
 */
TEST_F(VecAppTest, ProtectionParamsOnlyWhileStopped)
{
    EXPECT_EQ(vec_app_set_ramp_param(&app_, VF_PARAM_OC_THRESHOLD, 5.0f), PARAM_OK);
    EXPECT_EQ(vec_app_set_ramp_param(&app_, VF_PARAM_OC_THRESHOLD, 16.0f), PARAM_OUT_OF_RANGE);
    EXPECT_EQ(vec_app_set_param(&app_, VEC_PARAM_IQ_MAX, 4.0f), PARAM_OK);
    EXPECT_EQ(vec_app_get_param_range(&app_, VEC_PARAM_IQ_MAX).max, 10.0f);

    vec_app_start(&app_, 10.0f);
    Tick(1);
    ASSERT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    EXPECT_EQ(vec_app_set_ramp_param(&app_, VF_PARAM_OC_THRESHOLD, 4.0f), PARAM_NOT_STOPPED);
    EXPECT_EQ(vec_app_set_param(&app_, VEC_PARAM_IQ_MAX, 3.0f), PARAM_NOT_STOPPED);
    EXPECT_EQ(vec_app_set_param(&app_, VEC_PARAM_CURRENT_KP, 8.0f), PARAM_OK);
    EXPECT_EQ(vec_app_set_ramp_param(&app_, VF_PARAM_ACCEL_RATE, 80.0f), PARAM_OK);
    EXPECT_EQ(vec_get_param(vec_app_get_controller(&app_), VEC_PARAM_CURRENT_KP), 8.0f);

    SetDqCurrent(0.0, 6.0, 0.0);
    Tick(OC_TRIP_COUNT - 1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_RUN);
    Tick(1);
    EXPECT_EQ(vec_app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(vec_app_set_ramp_param(&app_, VF_PARAM_OC_THRESHOLD, 15.0f), PARAM_NOT_STOPPED);
}

/**
 * @test UT-AVEC-11 電気角を、0〜2π に戻して返す
 * @par 目的
 * 波形で観測する電気角が、極対数 × 機械角を 1 回転の中に戻した値であることと、計算できない角度でも NaN を返さないことを確認する。
 * @verifies SPEC-PARAM-009
 * @par 技法
 * 同値分割（1 回転目の前半・後半・2 回転目・逆転）、異常系（範囲外・NaN）
 * @par 前提
 * 初期化した直後。極対数 2
 * @par 手順
 * -# 何もせずに電気角を読む
 * -# 機械角 0.3・3.0・4.0・−0.5 rad で、それぞれ 1 周期進めて読む
 * -# 機械角 513 rad（電気角 1026 rad。上限 1024 rad を超える）と NaN で、それぞれ 1 周期進めて読む
 * @par 期待値
 * - 手順 1: 0 rad
 * - 手順 2: 0.6、6.0、8 − 2π ≒ 1.7168、2π − 1 ≒ 5.2832 rad（誤差 1e-5 rad 以内）
 * - 手順 3: どちらも 0 rad
 */
TEST_F(VecAppTest, ElectricalAngleIsWrapped)
{
    EXPECT_EQ(vec_app_get_elec_angle_rad(&app_), 0.0f);
    const struct {
        float mech;
        double elec;
    } cases[] = {{0.3f, 0.6}, {3.0f, 6.0}, {4.0f, 8.0 - (2.0 * kPi)}, {-0.5f, (2.0 * kPi) - 1.0}};
    for (const auto &c : cases) {
        fake_.angle_rad = c.mech;
        Tick(1);
        EXPECT_NEAR(vec_app_get_elec_angle_rad(&app_), c.elec, 1e-5) << c.mech;
    }
    for (const float mech : {513.0f, std::nanf("")}) {
        fake_.angle_rad = mech;
        Tick(1);
        EXPECT_EQ(vec_app_get_elec_angle_rad(&app_), 0.0f) << mech;
    }
}

}  // namespace
