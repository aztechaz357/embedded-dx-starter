/**
 * @file test_inverter_core.cpp
 * @brief Application 層 制御方式に共通の本体（inverter_core）のコンポーネントテスト（UT-CORE-01〜05）
 *
 * @par テスト構成
 * 入出力も制御方式もつながず、InverterCore だけを動かす。
 *
 * @par 共通の前提条件
 * - 加減速レート 50 Hz/s、周期 kDt = 0.01 s（1 周期のランプ幅 = 0.5 Hz）
 * - 過電流でトリップする連続の周期数 = OC_TRIP_COUNT = 3、開始時は STOP
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include "inverter_core.h"

namespace {

/** @brief テストの制御周期 [s] */
constexpr float kDt = 0.01f;

/** @brief 本体を初期化するフィクスチャ */
class InverterCoreTest : public ::testing::Test {
protected:
    /** @brief 標準の値で初期化する */
    void SetUp() override
    {
        VfConfig cfg{};
        cfg.v_per_hz = 4.0f;
        cfg.max_voltage_v = 200.0f;
        cfg.accel_rate_hz_s = 50.0f;
        cfg.oc_threshold_a = 15.0f;
        cfg.oc_trip_count = OC_TRIP_COUNT;
        inv_core_init(&core_, &cfg);
    }

    /** @brief ランプの今の周波数 @return 周波数 [Hz] */
    float Freq() const { return vf_get_freq_hz(&core_.ramp); }

    InverterCore core_{}; /**< テスト対象 */
};

/**
 * @test UT-CORE-01 運転の始まり・継続・停止で、制御方式が行うことを 1 周期ごとに返す
 * @par 目的
 * 制御方式が、戻り値だけで電圧の指令とゲートの遮断を決められることを確認する。
 * @verifies SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-004 SPEC-CMD-005 SPEC-CMD-006
 * @par 技法
 * 状態遷移テスト（STOP → RUN → STOP）
 * @par 手順
 * -# 指令なしで 1 周期進める
 * -# 運転指令 1 Hz を与え、2 周期進める
 * -# 停止指令を与え、3 周期進める
 * @par 期待値
 * - 手順 1: INV_STEP_IDLE
 * - 手順 2: INV_STEP_START（0.5 Hz）、INV_STEP_OUTPUT（1.0 Hz）
 * - 手順 3: INV_STEP_OUTPUT（0.5 Hz）、INV_STEP_SHUTDOWN（状態は STOP）、INV_STEP_IDLE
 */
TEST_F(InverterCoreTest, StepTellsWhatToDoEachCycle)
{
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_IDLE);
    inv_core_start(&core_, 1.0f);
    EXPECT_TRUE(core_.run_cmd);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_START);
    EXPECT_FLOAT_EQ(Freq(), 0.5f);
    EXPECT_EQ(core_.state, INV_STATE_RUN);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_OUTPUT);
    EXPECT_FLOAT_EQ(Freq(), 1.0f);
    inv_core_stop(&core_);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_OUTPUT);
    EXPECT_FLOAT_EQ(Freq(), 0.5f);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_SHUTDOWN);
    EXPECT_TRUE(inv_core_is_stopped(&core_));
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_IDLE);
}

/**
 * @test UT-CORE-02 運転指令があれば、目標が 0 Hz でも停止しない
 * @par 目的
 * 停止の条件が「運転指令がなく、かつ 0 Hz 以下」の両方であることを確認する。
 * @verifies SPEC-CMD-006
 * @par 技法
 * デシジョンテーブル（運転指令あり・0 Hz）
 * @par 手順
 * -# 運転指令 0 Hz を与え、2 周期進める
 * @par 期待値
 * - INV_STEP_START（0 Hz）、INV_STEP_OUTPUT（0 Hz）。状態は RUN のまま
 */
TEST_F(InverterCoreTest, ZeroTargetWithCommandKeepsRunning)
{
    inv_core_start(&core_, 0.0f);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_START);
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_OUTPUT);
    EXPECT_FLOAT_EQ(Freq(), 0.0f);
    EXPECT_EQ(core_.state, INV_STATE_RUN);
}

/**
 * @test UT-CORE-03 過電流が N 回続いた周期に 1 回だけ、遮断を求める
 * @par 目的
 * 制御方式によらず、同じ条件で保護が働くことを確認する。
 * @verifies SPEC-PROT-003 SPEC-PROT-005 SPEC-PROT-007 SPEC-PROT-011 SPEC-PROT-012
 * @par 技法
 * 境界値分析（連続 N − 1 回と N 回）・状態遷移テスト（RUN → FAULT → FAULT）
 * @pre 運転指令 50 Hz で 2 周期運転（1.0 Hz）
 * @par 手順
 * -# 過電流で 2 回、正常で 1 回、過電流で 2 回判定する
 * -# もう 1 回、過電流で判定する
 * -# FAULT のまま、過電流とハードウェア遮断で判定し、1 周期進める
 * @par 期待値
 * - 手順 1: すべて false
 * - 手順 2: true。状態は FAULT、運転指令なし、周波数と目標は 0 Hz、過電流の連続の数は 0
 * - 手順 3: false、INV_STEP_IDLE
 */
TEST_F(InverterCoreTest, ProtectTripsOnceAfterNConsecutive)
{
    inv_core_start(&core_, 50.0f);
    (void)inv_core_step(&core_, kDt);
    (void)inv_core_step(&core_, kDt);
    for (const bool overcurrent : {true, true, false, true, true}) {
        EXPECT_FALSE(inv_core_protect(&core_, overcurrent, false));
    }
    EXPECT_TRUE(inv_core_protect(&core_, true, false));
    EXPECT_EQ(core_.state, INV_STATE_FAULT);
    EXPECT_FALSE(core_.run_cmd);
    EXPECT_FLOAT_EQ(Freq(), 0.0f);
    EXPECT_FLOAT_EQ(vf_get_target_hz(&core_.ramp), 0.0f);
    EXPECT_EQ(oc_filter_get_count(&core_.oc_filter), 0u);
    EXPECT_FALSE(inv_core_protect(&core_, true, true));
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_IDLE);
}

/**
 * @test UT-CORE-04 ハードウェア遮断は、STOP でも 1 回で FAULT にする
 * @par 目的
 * ハードウェアの遮断は連続の数を待たないことを確認する。
 * @verifies SPEC-PROT-009
 * @par 技法
 * 状態遷移テスト（STOP → FAULT）
 * @par 手順
 * -# STOP で、過電流なし・ハードウェア遮断ありで判定する
 * @par 期待値
 * - true。状態は FAULT
 */
TEST_F(InverterCoreTest, HardwareTripFaultsImmediately)
{
    EXPECT_TRUE(inv_core_protect(&core_, false, true));
    EXPECT_EQ(core_.state, INV_STATE_FAULT);
}

/**
 * @test UT-CORE-05 FAULT 中は運転指令を無視し、リセットで STOP に戻る
 * @par 目的
 * 異常の後に、リセットなしで運転を再開しないことを確認する。
 * @verifies SPEC-PROT-006 SPEC-PROT-008
 * @par 技法
 * 状態遷移テスト（無効遷移と FAULT → STOP）
 * @par 手順
 * -# 運転中（50 Hz、1 周期）に異常リセットする
 * -# ハードウェア遮断で FAULT にし、運転指令を与える
 * -# 異常リセットし、1 周期進める
 * @par 期待値
 * - 手順 1: RUN のまま、運転指令も残る
 * - 手順 2: FAULT のまま、運転指令なし
 * - 手順 3: STOP、INV_STEP_IDLE
 */
TEST_F(InverterCoreTest, FaultIgnoresStartUntilReset)
{
    inv_core_start(&core_, 50.0f);
    (void)inv_core_step(&core_, kDt);
    inv_core_reset_fault(&core_);
    EXPECT_EQ(core_.state, INV_STATE_RUN);
    EXPECT_TRUE(core_.run_cmd);
    EXPECT_TRUE(inv_core_protect(&core_, false, true));
    inv_core_start(&core_, 50.0f);
    EXPECT_EQ(core_.state, INV_STATE_FAULT);
    EXPECT_FALSE(core_.run_cmd);
    inv_core_reset_fault(&core_);
    EXPECT_TRUE(inv_core_is_stopped(&core_));
    EXPECT_EQ(inv_core_step(&core_, kDt), INV_STEP_IDLE);
}

} // namespace
