/**
 * @file test_app_state.cpp
 * @brief Application 層（app_state）のコンポーネントテスト（UT-APP-01〜27）
 *
 * @par テスト対象
 * app_state.h の状態遷移（STOP / RUN / FAULT）と制御周期処理 app_tick。
 *
 * @par テスト構成
 * HAL の実装（sim_inverter）はリンクせず、HAL に Fake（FakeHal）を注入する。
 * FakeHal は HAL の呼び出し回数と最後の引数を記録し、read_current_a が返す電流をテストから自由に設定できる。
 * これにより「同じ周期に PWM を出さない」「遮断を重複して呼ばない」といった呼び出しの順序・回数まで検証する。
 *
 * @par 共通の前提条件
 * - パラメータ: v_per_hz = 4.0 V/Hz、max_voltage_v = 200 V、accel_rate_hz_s = 50 Hz/s、oc_threshold_a = 15 A、
 *   過電流でトリップする連続の周期数 kN = OC_TRIP_COUNT = 3
 * - 周期 kDt = 0.01 s（1 周期のランプ幅は 0.5 Hz）
 * - 各テストの開始時は STOP、電流 0 A、HAL の呼び出し回数 0
 * - 浮動小数の比較は EXPECT_FLOAT_EQ（4 ULP 以内）
 *
 * @par テスト技法
 * 状態遷移テスト（遷移 T0〜T7 の網羅と無効遷移）とデシジョンテーブル（R1〜R7）。
 * docs/design/test-design.md の 4.2 節・4.3 節を参照。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <limits>

#include "app_state.h"
#include "hal_inverter.h"
#include "inverter_io.h"

namespace {

/** @brief テストの制御周期 [s]（1 周期のランプ幅 = 0.5 Hz） */
constexpr float kDt = 0.01f;

/** @brief 過電流でトリップするのに要る連続の周期数（OC_TRIP_COUNT = 3） */
constexpr int kN = static_cast<int>(OC_TRIP_COUNT);

// ---- Fake HAL ----

/**
 * @brief HAL のテストダブル（Fake）
 *
 * HalInverter の ctx に渡し、各関数ポインタ（FakeSetPwm / FakeReadCurrent / FakeGateShutdown）から更新される。
 */
struct FakeHal {
    float current_a = 0.0f;         ///< read_current_a() が返す電流 [A]（テストで設定する入力）
    float last_voltage_v = -1.0f;   ///< 最後に set_pwm_voltage へ渡された電圧 [V]（未呼び出しは −1）
    float last_freq_hz = -1.0f;     ///< 最後に set_pwm_voltage へ渡された周波数 [Hz]（未呼び出しは −1）
    int pwm_calls = 0;              ///< set_pwm_voltage の呼び出し回数
    int shutdown_calls = 0;         ///< gate_shutdown の呼び出し回数
    bool hw_input = false;          ///< ハードウェア遮断の原因が続いているか（テストで設定する入力）
    bool hw_latched = false;        ///< ハードウェア遮断の記録（テストで設定する入力）
};

/**
 * @brief HalInverter::set_pwm_voltage の Fake 実装（引数と回数を記録する）
 * @param ctx       FakeHal へのポインタ
 * @param voltage_v 電圧指令 [V]
 * @param freq_hz   周波数指令 [Hz]
 */
void FakeSetPwm(void *ctx, float voltage_v, float freq_hz)
{
    auto *f = static_cast<FakeHal *>(ctx);
    f->last_voltage_v = voltage_v;
    f->last_freq_hz = freq_hz;
    ++f->pwm_calls;
}

/**
 * @brief HalInverter::read_current_a の Fake 実装
 * @param ctx FakeHal へのポインタ
 * @return FakeHal::current_a に設定された電流 [A]
 */
float FakeReadCurrent(void *ctx)
{
    return static_cast<FakeHal *>(ctx)->current_a;
}

/**
 * @brief HalInverter::gate_shutdown の Fake 実装（回数を記録する）
 * @param ctx FakeHal へのポインタ
 */
void FakeGateShutdown(void *ctx)
{
    ++static_cast<FakeHal *>(ctx)->shutdown_calls;
}

/**
 * @brief HalInverter::poll_hw_trip の Fake 実装（読むと記録を消す。原因が続いていれば残る）
 * @param ctx FakeHal へのポインタ
 * @return 遮断の記録があれば true
 */
bool FakePollHwTrip(void *ctx)
{
    auto *f = static_cast<FakeHal *>(ctx);
    const bool tripped = f->hw_latched || f->hw_input;
    f->hw_latched = false;
    return tripped;
}

/**
 * @brief app_state のテストフィクスチャ
 *
 * 各テストの前に FakeHal を注入した AppContext を app_init で初期化する（テスト間で状態を共有しない）。
 */
class AppStateTest : public ::testing::Test {
protected:
    /** @brief Fake の関数ポインタを HAL に設定し、標準パラメータで app_init する */
    void SetUp() override
    {
        hal_.set_pwm_voltage = FakeSetPwm;
        hal_.read_current_a = FakeReadCurrent;
        hal_.gate_shutdown = FakeGateShutdown;
        hal_.poll_hw_trip = FakePollHwTrip;
        hal_.ctx = &fake_;

        cfg_.v_per_hz = 4.0f;
        cfg_.max_voltage_v = 200.0f;
        cfg_.accel_rate_hz_s = 50.0f;
        cfg_.oc_threshold_a = 15.0f;
        cfg_.oc_trip_count = OC_TRIP_COUNT;
        inverter_io_init(&io_, &hal_);
        app_init(&app_, &io_, &cfg_);
    }

    /**
     * @brief 制御周期を n 回進める
     * @param n app_tick(&app_, kDt) を呼ぶ回数
     */
    void Tick(int n)
    {
        for (int i = 0; i < n; ++i) {
            app_tick(&app_, kDt);
        }
    }

    FakeHal fake_{};     ///< HAL の Fake（入力の設定と呼び出しの記録）
    HalInverter hal_{};  ///< fake_ を ctx に持つ HAL
    InverterIo io_{};    ///< hal_ を使う Middleware 層の入出力
    VfConfig cfg_{};     ///< 標準パラメータ
    AppContext app_{};   ///< テスト対象
};

// ---- 初期状態 ----

/**
 * @test UT-APP-01 初期化直後は STOP・0 Hz
 * @par 目的
 * 起動直後に運転状態にならない（安全側で始まる）ことを確認する。
 * @verifies SPEC-CMD-001
 * @par 技法
 * 状態遷移テスト（初期状態）
 * @pre app_init 直後（SetUp）
 * @par 期待値
 * - 状態 = STOP
 * - 周波数 = 0.0 Hz
 */
TEST_F(AppStateTest, InitialStateIsStop)
{
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
}

/**
 * @test UT-APP-02 運転指令がなければ STOP のまま PWM を出さない
 * @par 目的
 * 運転指令なしに出力が出ないことを確認する。
 * @verifies SPEC-CMD-004
 * @par 技法
 * 状態遷移テスト（T0: STOP → STOP）・デシジョンテーブル R3
 * @pre STOP、電流 0 A、運転指令なし
 * @par 手順
 * -# 5 周期進める
 * @par 期待値
 * - 状態 = STOP
 * - set_pwm_voltage の呼び出し 0 回
 */
TEST_F(AppStateTest, StopWithoutCommandDoesNothing)
{
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(fake_.pwm_calls, 0);
}

// ---- 通常運転 ----

/**
 * @test UT-APP-03 運転指令を受けた周期のうちに RUN になり V/f 出力を始める
 * @par 目的
 * STOP → RUN の遷移と、遷移した同じ周期にランプ・V/f 演算・PWM 出力まで行うこと（ADR-3）を確認する。
 * @verifies SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-007 SPEC-VF-004
 * @par 技法
 * 状態遷移テスト（T1: STOP → RUN）・デシジョンテーブル R4
 * @pre STOP
 * @par 手順
 * -# app_start(50 Hz)
 * -# 1 周期進める
 * @par 期待値
 * - 状態 = RUN、周波数 = 0.5 Hz
 * - PWM 指令 = 2.0 V（0.5 Hz × 4 V/Hz）、0.5 Hz
 * - app_get_voltage_v = 2.0 V
 */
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

/**
 * @test UT-APP-04 目標周波数に到達し、電圧は上限でクリップされる
 * @par 目的
 * 加速完了後の定速運転で、周波数が目標を保ち、電圧が 200 V に制限されることを確認する。
 * @verifies SPEC-VF-002 SPEC-VF-004 SPEC-VF-005
 * @par 技法
 * 状態遷移テスト（T2: RUN → RUN）・デシジョンテーブル R5
 * @pre STOP、app_start(50 Hz)
 * @par 手順
 * -# 120 周期進める（到達に必要な 100 周期より多い）
 * @par 期待値
 * - 状態 = RUN、周波数 = 50.0 Hz
 * - PWM 指令 = 200.0 V
 * - gate_shutdown の呼び出し 0 回
 */
TEST_F(AppStateTest, RunReachesTargetWithClippedVoltage)
{
    app_start(&app_, 50.0f);
    Tick(120);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 50.0f);
    EXPECT_FLOAT_EQ(fake_.last_voltage_v, 200.0f);
    EXPECT_EQ(fake_.shutdown_calls, 0);
}

/**
 * @test UT-APP-05 電流は毎周期 HAL から読み出される
 * @par 目的
 * 過電流保護の前提として、電流がどの状態でも周期ごとに計測されることを確認する。
 * @verifies SPEC-PROT-001 SPEC-CMD-007
 * @par 技法
 * 正常系
 * @pre STOP、Fake の電流 = 3.5 A
 * @par 手順
 * -# 1 周期進める
 * @par 期待値
 * - app_get_current_a = 3.5 A
 */
TEST_F(AppStateTest, CurrentIsSampledEveryTick)
{
    fake_.current_a = 3.5f;
    Tick(1);
    EXPECT_FLOAT_EQ(app_get_current_a(&app_), 3.5f);
}

// ---- 停止遷移 ----

/**
 * @test UT-APP-06 停止指令で減速し、0 Hz 到達で STOP になってゲートを遮断する
 * @par 目的
 * 停止指令ですぐに出力を切らず減速すること、0 Hz に達した周期で STOP とゲート遮断を行うことを確認する。
 * @verifies SPEC-CMD-005 SPEC-CMD-006
 * @par 技法
 * 状態遷移テスト（T2 減速中、T3: RUN → STOP）・デシジョンテーブル R6、R7
 * @pre app_start(10 Hz) で 20 周期運転し、10 Hz に到達済み
 * @par 手順
 * -# app_stop
 * -# 1 周期進める（減速中の確認）
 * -# さらに 19 周期進める（10 Hz ÷ 0.5 Hz = 20 周期で 0 Hz）
 * @par 期待値
 * - 手順 2 の後: 状態 = RUN、周波数 = 9.5 Hz、遮断 0 回
 * - 手順 3 の後: 状態 = STOP、周波数 = 0.0 Hz、電圧 = 0.0 V、遮断 1 回
 */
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

/**
 * @test UT-APP-07 停止後に再び運転を開始できる
 * @par 目的
 * RUN → STOP → RUN の往復で、内部状態（run_cmd・ランプ）が残らず再起動できることを確認する。
 * @verifies SPEC-CMD-002 SPEC-CMD-006
 * @par 技法
 * 状態遷移テスト（T1 → T3 → T1 の遷移列）
 * @pre app_start(1 Hz) で 2 周期（1.0 Hz）
 * @par 手順
 * -# app_stop して 2 周期（0 Hz に到達し STOP）
 * -# app_start(1 Hz) して 1 周期
 * @par 期待値
 * - 手順 1 の後: 状態 = STOP
 * - 手順 2 の後: 状態 = RUN
 */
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

/**
 * @test UT-APP-08 運転中の過電流が N 周期続くと FAULT になり、その周期に PWM を出さない
 * @par 目的
 * 過電流が N（= 3）周期続くまでは運転を続け、N 周期目のうちにゲートを遮断して、その周期に PWM 指令を出さないこと
 * （保護処理が状態別処理より優先されること、ADR-2）を確認する。安全上もっとも重要なケース。
 * @verifies SPEC-PROT-003 SPEC-PROT-004 SPEC-PROT-005 SPEC-PROT-011
 * @par 技法
 * 状態遷移テスト（T5: RUN → FAULT）・デシジョンテーブル R1、R8・境界値分析（連続 N − 1 回 / N 回）
 * @pre app_start(50 Hz) で 10 周期運転（5 Hz）
 * @par 手順
 * -# Fake の電流を 20 A にして N − 1 = 2 周期進める。この時点の PWM 呼び出し回数を記録
 * -# 1 周期進める（連続 N 周期目）
 * @par 期待値
 * - 手順 1 の後: 状態 = RUN のまま、gate_shutdown の呼び出し 0 回、set_pwm_voltage は毎周期呼ばれる（計 12 回）
 * - 手順 2 の後: 状態 = FAULT
 * - gate_shutdown の呼び出し 1 回
 * - set_pwm_voltage の呼び出し回数が増えていない
 * - 電圧 = 0.0 V、周波数 = 0.0 Hz（ランプはリセット）
 */
TEST_F(AppStateTest, OvercurrentTripsAfterNConsecutiveTicks)
{
    app_start(&app_, 50.0f);
    Tick(10);

    fake_.current_a = 20.0f;
    Tick(kN - 1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_EQ(fake_.shutdown_calls, 0);
    EXPECT_EQ(fake_.pwm_calls, 10 + (kN - 1));
    const int pwm_before = fake_.pwm_calls;

    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, pwm_before);  // 同一周期で PWM を出さない
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
}

/**
 * @test UT-APP-09 負方向の過電流でもトリップする
 * @par 目的
 * 電流の符号によらず（絶対値で）保護が働くことを、Application 層の結合で確認する。
 * @verifies SPEC-PROT-002 SPEC-PROT-003
 * @par 技法
 * 状態遷移テスト（T5: RUN → FAULT）・同値分割（負の過電流）
 * @pre app_start(50 Hz) で 5 周期運転
 * @par 手順
 * -# Fake の電流を −20 A にする
 * -# N = 3 周期進める
 * @par 期待値
 * - 状態 = FAULT
 * - gate_shutdown の呼び出し 1 回
 */
TEST_F(AppStateTest, NegativeOvercurrentAlsoTrips)
{
    app_start(&app_, 50.0f);
    Tick(5);
    fake_.current_a = -20.0f;
    Tick(kN);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-APP-10 停止中の過電流でもトリップする
 * @par 目的
 * 運転していない STOP でも過電流（例: 外部要因や故障による電流）を検出して FAULT にすることを確認する。
 * @verifies SPEC-PROT-003
 * @par 技法
 * 状態遷移テスト（T4: STOP → FAULT）・デシジョンテーブル R1
 * @pre STOP、運転指令なし
 * @par 手順
 * -# Fake の電流を 16 A にする
 * -# N = 3 周期進める
 * @par 期待値
 * - 状態 = FAULT
 * - gate_shutdown の呼び出し 1 回
 */
TEST_F(AppStateTest, OvercurrentInStopAlsoTrips)
{
    fake_.current_a = 16.0f;
    Tick(kN);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-APP-11 FAULT 中は運転指令を無視し、出力停止を維持する
 * @par 目的
 * 異常リセットなしに再起動できないこと、FAULT 中に PWM を出さず、遮断も重複して呼ばないことを確認する。
 * @verifies SPEC-PROT-006 SPEC-PROT-007
 * @par 技法
 * 状態遷移テスト（T6: FAULT → FAULT、無効遷移: FAULT 中の app_start）・デシジョンテーブル R2
 * @pre 電流 20 A で N = 3 周期進めて FAULT（遮断 1 回）
 * @par 手順
 * -# Fake の電流を 0 A に戻す
 * -# app_start(50 Hz)
 * -# 10 周期進める
 * @par 期待値
 * - 状態 = FAULT のまま
 * - set_pwm_voltage の呼び出し 0 回
 * - gate_shutdown の呼び出しは 1 回のまま（重複して呼ばない）
 */
TEST_F(AppStateTest, FaultHoldsOutputOffAndIgnoresStart)
{
    fake_.current_a = 20.0f;
    Tick(kN);
    fake_.current_a = 0.0f;

    app_start(&app_, 50.0f);
    Tick(10);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, 0);
    EXPECT_EQ(fake_.shutdown_calls, 1);  // 再遮断は不要（重複呼び出ししない）
}

// ---- FAULT リセット ----

/**
 * @test UT-APP-12 異常リセットで STOP に戻り、再び運転できる
 * @par 目的
 * FAULT → STOP の復帰と、復帰後にランプが 0 Hz から正常に再開することを確認する。
 * @verifies SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（T4 → T7 → T1 の遷移列）
 * @pre 電流 20 A で N = 3 周期進めて FAULT、その後電流を 0 A に戻す
 * @par 手順
 * -# app_reset_fault
 * -# app_start(50 Hz) して 1 周期
 * @par 期待値
 * - 手順 1 の後: 状態 = STOP
 * - 手順 2 の後: 状態 = RUN、周波数 = 0.5 Hz（0 Hz から再加速）
 */
TEST_F(AppStateTest, ResetFaultReturnsToStop)
{
    fake_.current_a = 20.0f;
    Tick(kN);
    fake_.current_a = 0.0f;

    app_reset_fault(&app_);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);

    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.5f);
}

/**
 * @test UT-APP-13 FAULT 以外での異常リセットは何もしない
 * @par 目的
 * 運転中に誤って異常リセットを呼んでも、運転状態やランプが乱れないことを確認する。
 * @verifies SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（無効遷移: RUN 中の app_reset_fault）
 * @pre app_start(50 Hz) で 10 周期運転（5 Hz）
 * @par 手順
 * -# app_reset_fault
 * @par 期待値
 * - 状態 = RUN のまま
 * - 周波数 = 5.0 Hz のまま（ランプがリセットされない）
 */
TEST_F(AppStateTest, ResetFaultIsIgnoredWhenNotFaulted)
{
    app_start(&app_, 50.0f);
    Tick(10);
    app_reset_fault(&app_);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 5.0f);
}

// ---- 状態名 ----

/**
 * @test UT-APP-14 状態名は CSV・ログ用の文字列を返す
 * @par 目的
 * シミュレーション CSV の state 列に使う表記を固定し、範囲外の値でも NULL を返さないことを確認する。
 * @verifies SPEC-CMD-008 SPEC-CMD-009
 * @par 技法
 * 同値分割（有効な 3 状態 ＋ 無効値）
 * @par 手順
 * -# app_state_name を STOP、RUN、FAULT、範囲外の値（99）で呼ぶ
 * @par 期待値
 * - "STOP"、"RUN"、"FAULT"、"UNKNOWN"
 */
TEST(AppStateNameTest, ReturnsReadableNames)
{
    EXPECT_STREQ(app_state_name(INV_STATE_STOP), "STOP");
    EXPECT_STREQ(app_state_name(INV_STATE_RUN), "RUN");
    EXPECT_STREQ(app_state_name(INV_STATE_FAULT), "FAULT");
    EXPECT_STREQ(app_state_name(static_cast<InvState>(99)), "UNKNOWN");
}

// ---- STOP 中の無効な指令 ----

/**
 * @test UT-APP-15 STOP 中の異常リセットは何もしない
 * @par 目的
 * 停止中に異常リセットを呼んでも状態・出力が変わらず、受け付け済みの運転指令も取り消されないことを確認する。
 * @verifies SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（無効遷移: STOP 中の app_reset_fault）・デシジョンテーブル R3、R4
 * @pre STOP、電流 0 A、運転指令なし
 * @par 手順
 * -# app_reset_fault して 5 周期進める
 * -# app_start(50 Hz) の直後（まだ STOP）に app_reset_fault して 1 周期進める
 * @par 期待値
 * - 手順 1 の後: 状態 = STOP のまま、周波数 = 0.0 Hz、電圧 = 0.0 V、set_pwm_voltage と gate_shutdown の呼び出し 0 回
 * - 手順 2 の後: 状態 = RUN、周波数 = 0.5 Hz（運転指令が残っている）
 */
TEST_F(AppStateTest, ResetFaultIsIgnoredInStop)
{
    app_reset_fault(&app_);
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.pwm_calls, 0);
    EXPECT_EQ(fake_.shutdown_calls, 0);

    app_start(&app_, 50.0f);
    app_reset_fault(&app_);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.5f);
}

/**
 * @test UT-APP-16 STOP 中の停止指令は何もしない
 * @par 目的
 * 停止中に停止指令を与えても STOP を維持し、PWM 出力もゲート遮断も指令しないことを確認する。
 * @verifies SPEC-CMD-004
 * @par 技法
 * 状態遷移テスト（無効遷移: STOP 中の app_stop）・デシジョンテーブル R3
 * @pre STOP、電流 0 A、運転指令なし
 * @par 手順
 * -# app_stop
 * -# 5 周期進める
 * @par 期待値
 * - 状態 = STOP のまま
 * - 周波数 = 0.0 Hz、電圧 = 0.0 V
 * - set_pwm_voltage と gate_shutdown の呼び出し 0 回
 */
TEST_F(AppStateTest, StopIsIgnoredInStop)
{
    app_stop(&app_);
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.pwm_calls, 0);
    EXPECT_EQ(fake_.shutdown_calls, 0);
}

// ---- 過電流の境界値 ----

/**
 * @test UT-APP-17 しきい値ちょうど（15.0 A）では運転を続け、少し超えた状態が N 周期続くとトリップする
 * @par 目的
 * 判定が「>」であることを Application 層の結合でも確認し、運転中にしきい値ちょうどで誤トリップしないことを確かめる。
 * @verifies SPEC-PROT-002
 * @par 技法
 * 境界値分析（しきい値ちょうど / わずかに超える値）・状態遷移テスト（T2: RUN → RUN、T5: RUN → FAULT）
 * @pre app_start(50 Hz) して 1 周期進めた RUN、電流 0 A
 * @par 手順
 * -# Fake の電流を 15.0 A にして 5 周期進める
 * -# Fake の電流を 15.01 A にして N = 3 周期進める
 * @par 期待値
 * - 手順 1 の後: 状態 = RUN のまま、gate_shutdown の呼び出し 0 回、set_pwm_voltage は毎周期呼ばれる（計 6 回）
 * - 手順 2 の後: 状態 = FAULT、gate_shutdown の呼び出し 1 回、set_pwm_voltage は N − 1 = 2 周期分だけ増える（計 8 回）
 */
TEST_F(AppStateTest, CurrentAtThresholdDoesNotTripInRun)
{
    app_start(&app_, 50.0f);
    Tick(1);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_RUN);

    fake_.current_a = 15.0f;
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_EQ(fake_.shutdown_calls, 0);
    EXPECT_EQ(fake_.pwm_calls, 6);

    fake_.current_a = 15.01f;
    Tick(kN);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, 6 + (kN - 1));
}

// ---- ハードウェアによる遮断 ----

/**
 * @test UT-APP-18 ハードウェアが遮断したら、電流がしきい値以下でも FAULT になる
 * @par 目的
 * 制御周期の間に起きて終わった過電流でも、運転を続けずに FAULT にすることを確認する。
 * @verifies SPEC-PROT-009
 * @par 技法
 * 状態遷移テスト（T5: RUN → FAULT、T4: STOP → FAULT）
 * @pre 電流 0 A
 * @par 手順
 * -# 運転して 10 周期進め、遮断の記録を付けて 1 周期進める
 * -# 初期化し直し、STOP のまま遮断の記録を付けて 1 周期進める
 * @par 期待値
 * - 手順 1: 状態 = FAULT、0 Hz・0 V、gate_shutdown の呼び出し 1 回、set_pwm_voltage の呼び出しは増えない（10 回）
 * - 手順 2: 状態 = FAULT
 */
TEST_F(AppStateTest, HardwareTripCausesFault)
{
    app_start(&app_, 50.0f);
    Tick(10);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_RUN);
    fake_.hw_latched = true;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, 10);

    app_init(&app_, &io_, &cfg_);
    fake_.hw_latched = true;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
}

/**
 * @test UT-APP-19 遮断の原因が続く間は、リセットしても FAULT に戻る
 * @par 目的
 * 原因を取り除けば復帰でき、取り除くまでは運転できないことを確認する。
 * @verifies SPEC-PROT-009 SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（T4 → T7 の繰り返し）
 * @pre 遮断の原因が続いている
 * @par 手順
 * -# 運転指令を出して 2 周期進める
 * -# 異常リセットと運転指令を出して 1 周期進める
 * -# 原因を取り除いて 1 周期進め、異常リセットと運転指令を出して 1 周期進める
 * @par 期待値
 * - 手順 1・2: 状態 = FAULT、set_pwm_voltage の呼び出し 0 回
 * - 手順 3: 状態 = RUN（FAULT 中の記録は残らない）
 */
TEST_F(AppStateTest, HardwareTripPersistsUntilCauseIsRemoved)
{
    fake_.hw_input = true;
    app_start(&app_, 50.0f);
    Tick(2);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    app_reset_fault(&app_);
    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, 0);

    fake_.hw_input = false;
    fake_.hw_latched = true;
    Tick(1);
    app_reset_fault(&app_);
    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
}

// ---- 電流が分からないとき ----

/**
 * @test UT-APP-20 電流が NaN の状態が N 周期続いたら FAULT になり、測れるようになれば復帰できる
 * @par 目的
 * 電流が分からないまま運転を続けないことと、NaN が内部に残らず復帰できることを確認する。
 * @verifies SPEC-PROT-010 SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（T5: RUN → FAULT、T7 → T4: STOP → FAULT、T7 → T1）
 * @pre app_start(50 Hz) で 10 周期運転、電流 0 A
 * @par 手順
 * -# Fake の電流を NaN にして N = 3 周期進める
 * -# 異常リセットだけを出して N = 3 周期進める
 * -# 電流を 0 A に戻し、異常リセットと運転指令を出して 1 周期進める
 * @par 期待値
 * - 手順 1: 状態 = FAULT、0 Hz・0 V、gate_shutdown の呼び出し 1 回、set_pwm_voltage は N − 1 = 2 周期分だけ増える（12 回）
 * - 手順 2: 状態 = FAULT（STOP でも検出する）
 * - 手順 3: 状態 = RUN、周波数 = 0.5 Hz
 */
TEST_F(AppStateTest, NanCurrentCausesFaultAndCanRecover)
{
    app_start(&app_, 50.0f);
    Tick(10);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_RUN);

    fake_.current_a = std::numeric_limits<float>::quiet_NaN();
    Tick(kN);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.0f);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
    EXPECT_EQ(fake_.shutdown_calls, 1);
    EXPECT_EQ(fake_.pwm_calls, 10 + (kN - 1));

    app_reset_fault(&app_);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_STOP);
    Tick(kN);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);

    fake_.current_a = 0.0f;
    app_reset_fault(&app_);
    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 0.5f);
}

// ---- 過電流の連続 N 回判定（ノイズでの誤トリップ防止） ----

/**
 * @test UT-APP-21 途切れ途切れの過電流ではトリップしない
 * @par 目的
 * 過電流が N − 1 周期続いた後に正常値に戻ると連続の数が 0 に戻り、計測ノイズで FAULT にならないことを確認する。
 * @verifies SPEC-PROT-011 SPEC-PROT-012
 * @par 技法
 * 境界値分析（連続 N − 1 回）・状態遷移テスト（T2: RUN → RUN、T5: RUN → FAULT）・デシジョンテーブル R8
 * @pre app_start(50 Hz) で 10 周期運転（5 Hz）
 * @par 手順
 * -# 20 A で N − 1 = 2 周期、0 A で 1 周期、20 A で N − 1 = 2 周期進める
 * -# 20 A のまま 1 周期進める
 * @par 期待値
 * - 手順 1 の後: 状態 = RUN のまま、gate_shutdown の呼び出し 0 回、set_pwm_voltage は毎周期呼ばれる（計 15 回）
 * - 手順 2 の後: 状態 = FAULT、gate_shutdown の呼び出し 1 回
 */
TEST_F(AppStateTest, IntermittentOvercurrentDoesNotTrip)
{
    app_start(&app_, 50.0f);
    Tick(10);

    fake_.current_a = 20.0f;
    Tick(kN - 1);
    fake_.current_a = 0.0f;
    Tick(1);
    fake_.current_a = 20.0f;
    Tick(kN - 1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_EQ(fake_.shutdown_calls, 0);
    EXPECT_EQ(fake_.pwm_calls, 10 + (kN - 1) + 1 + (kN - 1));

    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-APP-22 FAULT への遷移で連続の数を 0 に戻し、リセット後は数え直す
 * @par 目的
 * ハードウェアの遮断で FAULT になったときも連続の数が残らず、異常リセット後の過電流は 1 から数え直すことを確認する。
 * @verifies SPEC-PROT-012 SPEC-PROT-009
 * @par 技法
 * 状態遷移テスト（T5: RUN → FAULT、T7: FAULT → STOP、T4: STOP → FAULT）
 * @pre app_start(50 Hz) で 10 周期運転（5 Hz）
 * @par 手順
 * -# 20 A で N − 1 = 2 周期進め、遮断の記録を付けて 1 周期進める
 * -# 異常リセットし、20 A のまま N − 1 = 2 周期進める
 * -# 1 周期進める
 * @par 期待値
 * - 手順 1 の後: 状態 = FAULT（ハードウェアの遮断は連続を待たない）、gate_shutdown の呼び出し 1 回
 * - 手順 2 の後: 状態 = STOP のまま（連続の数は 0 から数え直している）
 * - 手順 3 の後: 状態 = FAULT、gate_shutdown の呼び出し 2 回
 */
TEST_F(AppStateTest, FaultTransitionClearsOvercurrentCount)
{
    app_start(&app_, 50.0f);
    Tick(10);

    fake_.current_a = 20.0f;
    Tick(kN - 1);
    fake_.hw_latched = true;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);

    app_reset_fault(&app_);
    Tick(kN - 1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);

    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 2);
}

/**
 * @test UT-APP-23 保護の判定（app_protect）だけを呼ぶと、電圧を指令せず、設定した回数でトリップする
 * @par 目的
 * app_protect を app_control より短い間隔で呼べるように、計測と判定だけを行うことを確認する。
 * @verifies SPEC-PROT-001 SPEC-PROT-003 SPEC-PROT-011
 * @par 技法
 * 境界値分析（oc_trip_count = 5 に対する 4・5 回）
 * @pre oc_trip_count = 5 で初期化し、app_start(50 Hz) で 10 周期運転（5 Hz）
 * @par 手順
 * -# 20 A にして app_protect を 4 回呼ぶ
 * -# もう 1 回呼ぶ
 * @par 期待値
 * - 手順 1 の後: 状態 = RUN、計測電流 = 20 A、周波数 = 5 Hz のまま、set_pwm_voltage は増えない、遮断 0 回
 * - 手順 2 の後: 状態 = FAULT、gate_shutdown の呼び出し 1 回
 */
TEST_F(AppStateTest, ProtectOnlyMeasuresAndTripsAtConfiguredCount)
{
    cfg_.oc_trip_count = 5U;
    app_init(&app_, &io_, &cfg_);
    app_start(&app_, 50.0f);
    Tick(10);

    fake_.current_a = 20.0f;
    for (int k = 0; k < 4; ++k) {
        app_protect(&app_);
    }
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(app_get_current_a(&app_), 20.0f);
    EXPECT_FLOAT_EQ(app_get_freq_hz(&app_), 5.0f);
    EXPECT_EQ(fake_.pwm_calls, 10);
    EXPECT_EQ(fake_.shutdown_calls, 0);

    app_protect(&app_);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-APP-24 FAULT の間は、出力の処理（app_control）を呼んでも電圧を指令しない
 * @par 目的
 * 保護が止めた出力を、別の周期で動く app_control が入れ直さないことを確認する。
 * @verifies SPEC-PROT-004 SPEC-PROT-007
 * @par 技法
 * 状態遷移テスト（FAULT での無効遷移）
 * @pre app_start(50 Hz) で 10 周期運転し、遮断の記録を付けて app_protect を 1 回呼んだ FAULT
 * @par 手順
 * -# app_start(50 Hz) で指令してから、app_control だけを 20 回呼ぶ
 * @par 期待値
 * - 状態 = FAULT のまま、set_pwm_voltage は増えない、出力電圧 = 0 V
 */
TEST_F(AppStateTest, ControlNeverReenablesOutputInFault)
{
    app_start(&app_, 50.0f);
    Tick(10);
    fake_.hw_latched = true;
    app_protect(&app_);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_FAULT);

    app_start(&app_, 50.0f);
    for (int k = 0; k < 20; ++k) {
        app_control(&app_, kDt);
    }
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, 10);
    EXPECT_FLOAT_EQ(app_get_voltage_v(&app_), 0.0f);
}

// ---- 設定値の変更 ----

/**
 * @test UT-APP-25 下げた過電流しきい値と判定回数で FAULT になる
 * @par 目的
 * 変えた保護の値が、実際の判定に使われることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-003
 * @par 技法
 * 境界値分析（下げたしきい値 10 A に対する 10・11 A）
 * @pre STOP、電流 0 A
 * @par 手順
 * -# STOP のまま、しきい値を 10 A、判定回数を 2 回にする
 * -# 50 Hz で運転し、10 A を 5 周期流す
 * -# 11 A を 1 周期流し、もう 1 周期流す
 * @par 期待値
 * - 手順 1: どちらも PARAM_OK で、読み出した値も同じ
 * - 手順 2: RUN のまま
 * - 手順 3: 1 周期目は RUN、2 周期目で FAULT になりゲートを遮断する
 */
TEST_F(AppStateTest, TripsWithTightenedProtection)
{
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_THRESHOLD, 10.0f), PARAM_OK);
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_TRIP_COUNT, 2.0f), PARAM_OK);
    EXPECT_FLOAT_EQ(app_get_param(&app_, VF_PARAM_OC_THRESHOLD), 10.0f);
    app_start(&app_, 50.0f);
    fake_.current_a = 10.0f;
    Tick(5);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    fake_.current_a = 11.0f;
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_RUN);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.shutdown_calls, 1);
}

/**
 * @test UT-APP-26 RUN と FAULT の間は保護の値を変えられず、状態も変わらない
 * @par 目的
 * 設定値の操作で、運転中の保護の条件が変わったり、FAULT が解除されたりしないことを確認する。
 * @verifies SPEC-PARAM-003
 * @par 技法
 * 状態遷移テスト（RUN・FAULT での無効な操作）
 * @pre 50 Hz で運転中
 * @par 手順
 * -# しきい値 10 A を指定する
 * -# 20 A を 3 周期流して FAULT にし、しきい値 10 A と、加減速 100 Hz/s を指定する
 * @par 期待値
 * - 手順 1: PARAM_NOT_STOPPED。範囲には「STOP のときだけ」の印が付いている
 * - 手順 2: しきい値は PARAM_NOT_STOPPED、加減速は PARAM_OK。状態は FAULT のまま、PWM は出ない
 */
TEST_F(AppStateTest, ProtectionIsLockedWhileRunningAndFaulted)
{
    app_start(&app_, 50.0f);
    Tick(1);
    EXPECT_TRUE(app_get_param_range(&app_, VF_PARAM_OC_THRESHOLD).stop_only);
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_THRESHOLD, 10.0f), PARAM_NOT_STOPPED);

    fake_.current_a = 20.0f;
    Tick(kN);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    const int pwm = fake_.pwm_calls;
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_THRESHOLD, 10.0f), PARAM_NOT_STOPPED);
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_ACCEL_RATE, 100.0f), PARAM_OK);
    Tick(3);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
    EXPECT_EQ(fake_.pwm_calls, pwm);
}

/**
 * @test UT-APP-27 設定値を変え続けても、過電流のトリップは遅れない
 * @par 目的
 * 判定が続いた回数が変更で 0 に戻らず、判定回数を途中で下げれば早く止まることを確認する。
 * @verifies SPEC-PARAM-003 SPEC-PROT-011
 * @par 技法
 * 状態遷移テスト
 * @pre STOP（STOP でも過電流の判定は行う）
 * @par 手順
 * -# 20 A を 2 周期流す間、周期ごとにしきい値 15 A を指定し直す
 * -# 判定回数を 1 回に下げ、もう 1 周期流す
 * @par 期待値
 * - 手順 1: STOP のまま、判定が続いた回数は 2
 * - 手順 2: FAULT
 */
TEST_F(AppStateTest, ChangingParametersDoesNotDelayTrip)
{
    fake_.current_a = 20.0f;
    for (int i = 0; i < 2; ++i) {
        Tick(1);
        EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_THRESHOLD, 15.0f), PARAM_OK);
    }
    EXPECT_EQ(app_get_state(&app_), INV_STATE_STOP);
    EXPECT_EQ(oc_filter_get_count(&app_.oc_filter), 2U);
    EXPECT_EQ(app_set_param(&app_, VF_PARAM_OC_TRIP_COUNT, 1.0f), PARAM_OK);
    Tick(1);
    EXPECT_EQ(app_get_state(&app_), INV_STATE_FAULT);
}

}  // namespace
