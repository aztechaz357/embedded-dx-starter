/**
 * @file test_control_task.cpp
 * @brief 制御周期の割り込み処理と共有データの保護（control_task）のコンポーネントテスト（UT-TASK-01〜10）
 *
 * @par テスト対象
 * control_task.h の、制御周期の実行・ジッタの計測・割り込み禁止区間。
 *
 * @par テスト構成
 * - UT-TASK-01〜06・08: 割り込み禁止とカウンタを Fake に差し替え、時刻をテストから決める。
 *   HAL の Fake は、呼ばれたときに割り込みが禁止されていたかを記録する
 * - UT-TASK-07・09: タイマ割り込み・PWM の更新割り込み・メイン処理をスレッドで、割り込み禁止をミューテックスで代用する。
 *   `just tsan` では ThreadSanitizer を付けて実行し、排他されていない読み書きがあれば失敗にする
 *
 * 本物の割り込みは起きない。実機での割り込みとジッタは #43 で確認する。
 *
 * @par 共通の前提条件
 * 4.0 V/Hz、上限 200 V、50 Hz/s、15 A。制御周期 0.01 s = 1000 カウント（1 周期のランプ幅は 0.5 Hz）
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "control_task.h"
#include "hal_inverter.h"
#include "inverter_io.h"

namespace {

constexpr float kDt = 0.01f;              ///< 制御周期 [s]
constexpr unsigned int kPeriod = 1000U;   ///< 制御周期 [カウント]
constexpr unsigned int kUnmasked = 0U;    ///< 割り込みを許可している状態
constexpr unsigned int kMasked = 1U;      ///< 割り込みを禁止している状態
const VfConfig kVf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT}; ///< 標準パラメータ

// ---- Fake の割り込み禁止・カウンタ・HAL ----

unsigned int g_mask;       ///< 模擬の割り込み禁止の状態（PRIMASK の代わり）
int g_lock_calls;          ///< lock を呼んだ回数
unsigned int g_now;        ///< 模擬のカウンタ
unsigned int g_exec_count; ///< 電流の計測に掛かったことにする時間 [カウント]
float g_current_a;         ///< 計測される電流 [A]
int g_unprotected_calls;   ///< 割り込みを禁止せずに HAL が呼ばれた回数
int g_pwm_calls;           ///< set_pwm_voltage の呼び出し回数

/** @brief 割り込み禁止の Fake @return 禁止する前の状態 */
unsigned int FakeLock()
{
    const unsigned int saved = g_mask;
    g_mask = kMasked;
    ++g_lock_calls;
    return saved;
}
/** @brief 割り込み禁止の解除の Fake @param saved 戻す状態 */
void FakeUnlock(unsigned int saved)
{
    g_mask = saved;
}
/** @brief カウンタの Fake @return 現在の値 */
unsigned int FakeNow()
{
    return g_now;
}
/** @brief 割り込みが許可されたまま HAL が呼ばれたら数える */
void CheckMasked()
{
    g_unprotected_calls += (g_mask == kMasked) ? 0 : 1;
}
/** @brief set_pwm_voltage の Fake（回数を数える） */
void FakeSetPwm(void *, float, float)
{
    CheckMasked();
    ++g_pwm_calls;
}
/** @brief read_current_a の Fake（時間が進んだことにする） @return 設定した電流 [A] */
float FakeReadCurrent(void *)
{
    CheckMasked();
    g_now += g_exec_count;
    return g_current_a;
}
/** @brief gate_shutdown の Fake */
void FakeGateShutdown(void *)
{
    CheckMasked();
}
/** @brief poll_hw_trip の Fake @return 常に false（遮断なし） */
bool FakePollHwTrip(void *)
{
    CheckMasked();
    return false;
}

/** @brief control_task のテストフィクスチャ（Fake を初期状態に戻してから始める） */
class ControlTaskTest : public ::testing::Test {
protected:
    /** @brief Fake を初期化し、STOP 状態の制御タスクを用意する */
    void SetUp() override
    {
        g_mask = kUnmasked;
        g_lock_calls = 0;
        g_now = 0U;
        g_exec_count = 0U;
        g_current_a = 0.0f;
        g_unprotected_calls = 0;
        g_pwm_calls = 0;
        inverter_io_init(&io_, &hal_);
        control_task_init(&task_, &port_, &io_, &kVf, kDt, kPeriod);
    }
    /**
     * @brief 指定した時刻に割り込みを起こす
     * @param count 割り込みに入る時刻 [カウント]
     */
    void InterruptAt(unsigned int count)
    {
        g_now = count;
        control_task_on_timer(&task_);
    }

    const ControlPort port_ = {FakeLock, FakeUnlock, FakeNow}; ///< 割り込み禁止とカウンタの Fake
    const HalInverter hal_ = {FakeSetPwm, FakeReadCurrent, FakeGateShutdown, FakePollHwTrip,
                              nullptr}; ///< HAL の Fake
    InverterIo io_{}; ///< hal_ を使う Middleware 層の入出力
    ControlTask task_{}; ///< テスト対象
};

/**
 * @test UT-TASK-01 割り込み 1 回で制御周期の処理を 1 回行う
 * @par 目的
 * 割り込みの回数と制御周期の回数が一致し、指令が次の割り込みで反映されることを確認する。
 * @verifies SPEC-TASK-001
 * @par 技法
 * 正常系
 * @par 手順
 * -# 50 Hz の運転指令を出す
 * -# 割り込みを 3 回起こす
 * -# 停止指令を出し、割り込みを 3 回起こす
 * @par 期待値
 * - 手順 1: STOP のまま、PWM の指令 0 回
 * - 手順 2: RUN、1.5 Hz・6 V、PWM の指令 3 回
 * - 手順 3: STOP、0 Hz・0 V
 */
TEST_F(ControlTaskTest, OneInterruptRunsOneTick)
{
    control_task_start(&task_, 50.0f);
    EXPECT_EQ(control_task_get_status(&task_).state, INV_STATE_STOP);
    EXPECT_EQ(g_pwm_calls, 0);

    for (unsigned int i = 0U; i < 3U; ++i) {
        InterruptAt(i * kPeriod);
    }
    ControlStatus s = control_task_get_status(&task_);
    EXPECT_EQ(s.state, INV_STATE_RUN);
    EXPECT_FLOAT_EQ(s.freq_hz, 1.5f);
    EXPECT_FLOAT_EQ(s.voltage_v, 6.0f);
    EXPECT_EQ(g_pwm_calls, 3);

    control_task_stop(&task_);
    for (unsigned int i = 3U; i < 6U; ++i) {
        InterruptAt(i * kPeriod);
    }
    s = control_task_get_status(&task_);
    EXPECT_EQ(s.state, INV_STATE_STOP);
    EXPECT_FLOAT_EQ(s.freq_hz, 0.0f);
    EXPECT_FLOAT_EQ(s.voltage_v, 0.0f);
}

/**
 * @test UT-TASK-02 過電流の停止とリセットができる
 * @par 目的
 * 割り込みで起きた FAULT をメイン処理から読み、復帰できることを確認する。
 * @verifies SPEC-TASK-001 SPEC-TASK-003
 * @par 技法
 * 異常系
 * @par 手順
 * -# 運転中に電流を 20 A にして、割り込みを OC_TRIP_COUNT（3）回起こす
 * -# 電流を 0 A に戻し、リセットする
 * @par 期待値
 * - 手順 1: FAULT、電流 20 A、電圧 0 V
 * - 手順 2: STOP
 */
TEST_F(ControlTaskTest, OvercurrentAndReset)
{
    control_task_start(&task_, 50.0f);
    InterruptAt(0U);
    g_current_a = 20.0f;
    for (unsigned int k = 1U; k <= OC_TRIP_COUNT; ++k) {
        InterruptAt(k * kPeriod);
    }
    const ControlStatus s = control_task_get_status(&task_);
    EXPECT_EQ(s.state, INV_STATE_FAULT);
    EXPECT_FLOAT_EQ(s.current_a, 20.0f);
    EXPECT_FLOAT_EQ(s.voltage_v, 0.0f);

    g_current_a = 0.0f;
    control_task_reset_fault(&task_);
    EXPECT_EQ(control_task_get_status(&task_).state, INV_STATE_STOP);
}

/**
 * @test UT-TASK-03 割り込みの間隔のずれと処理時間を計測する
 * @par 目的
 * 早い側・遅い側のどちらのずれも、最大のジッタとして残ることを確認する。
 * @verifies SPEC-TASK-002
 * @par 技法
 * 同値分割（周期どおり・遅い・早い）
 * @pre 処理に 40 カウント掛かる
 * @par 手順
 * -# 1 回目の割り込みを起こす
 * -# 間隔 1000・1030・950・1000 カウントで割り込みを起こす
 * -# 処理時間を 25 カウントにして、間隔 1000 で割り込みを起こす
 * @par 期待値
 * - 手順 1: 計測結果はまだない（false、出力は変わらない）
 * - 手順 3: 間隔は最小 950・最大 1030、ジッタ 50、処理時間の最大 40
 */
TEST_F(ControlTaskTest, MeasuresJitterAndExecutionTime)
{
    ControlTiming t = {1U, 2U, 3U, 4U};
    g_exec_count = 40U;
    InterruptAt(500U);
    EXPECT_FALSE(control_task_get_timing(&task_, &t));
    EXPECT_EQ(t.interval_min, 1U);

    unsigned int at = 500U;
    for (const unsigned int interval : {1000U, 1030U, 950U, 1000U}) {
        at += interval;
        InterruptAt(at);
    }
    g_exec_count = 25U;
    InterruptAt(at + 1000U);

    ASSERT_TRUE(control_task_get_timing(&task_, &t));
    EXPECT_EQ(t.interval_min, 950U);
    EXPECT_EQ(t.interval_max, 1030U);
    EXPECT_EQ(t.deviation_max, 50U);
    EXPECT_EQ(t.exec_max, 40U);
}

/**
 * @test UT-TASK-04 カウンタが一周しても正しく計測する
 * @par 目的
 * 170 MHz の 32 ビットカウンタは約 25 秒で一周するので、その瞬間に大きなジッタと誤らないことを確認する。
 * @verifies SPEC-TASK-002
 * @par 技法
 * 境界値分析
 * @par 手順
 * -# カウンタが一周する 400 カウント前と、その 1000 カウント後に割り込みを起こす（処理中に一周する場合も含む）
 * @par 期待値
 * - 間隔は最小・最大とも 1000、ジッタ 0、処理時間 500
 */
TEST_F(ControlTaskTest, CounterWrapsAround)
{
    ControlTiming t;
    g_exec_count = 500U;
    InterruptAt(0U - 400U);
    InterruptAt(600U);
    ASSERT_TRUE(control_task_get_timing(&task_, &t));
    EXPECT_EQ(t.interval_min, 1000U);
    EXPECT_EQ(t.interval_max, 1000U);
    EXPECT_EQ(t.deviation_max, 0U);
    EXPECT_EQ(t.exec_max, 500U);
}

/**
 * @test UT-TASK-05 計測をやり直せる
 * @par 目的
 * 起動直後の乱れを除いて計測でき、やり直す前の割り込みとの間隔を数えないことを確認する。
 * @verifies SPEC-TASK-002
 * @par 技法
 * 正常系
 * @par 手順
 * -# 間隔 5000 で割り込みを起こしてから、計測をやり直す
 * -# さらに 7000 カウント後と、その 1010 カウント後に割り込みを起こす
 * @par 期待値
 * - 手順 1: 計測結果はまだない
 * - 手順 2: 間隔は最小・最大とも 1010、ジッタ 10
 */
TEST_F(ControlTaskTest, TimingCanBeReset)
{
    ControlTiming t;
    InterruptAt(0U);
    InterruptAt(5000U);
    control_task_reset_timing(&task_);
    EXPECT_FALSE(control_task_get_timing(&task_, &t));

    InterruptAt(12000U);
    EXPECT_FALSE(control_task_get_timing(&task_, &t));
    InterruptAt(13010U);
    ASSERT_TRUE(control_task_get_timing(&task_, &t));
    EXPECT_EQ(t.interval_min, 1010U);
    EXPECT_EQ(t.interval_max, 1010U);
    EXPECT_EQ(t.deviation_max, 10U);
}

/**
 * @test UT-TASK-06 どの関数も割り込み禁止区間を使い、元の状態に戻す
 * @par 目的
 * 呼ぶ前から割り込みが禁止されていた場合に、途中で許可してしまわないことを確認する。
 * @verifies SPEC-TASK-003 SPEC-TASK-004
 * @par 技法
 * デシジョンテーブル（呼ぶ前の状態 2 通り × 関数 10 個）
 * @par 手順
 * -# 割り込みを許可した状態と禁止した状態のそれぞれで、初期化以外の関数を 1 回ずつ呼ぶ
 * @par 期待値
 * - どの関数も割り込みを 1 回だけ禁止し、戻った後は呼ぶ前の状態と同じ
 * - HAL はすべて割り込みを禁止した状態で呼ばれる
 */
TEST_F(ControlTaskTest, RestoresInterruptState)
{
    void (*const calls[])(ControlTask *) = {
        [](ControlTask *t) { control_task_start(t, 50.0f); },
        [](ControlTask *t) { control_task_on_timer(t); },
        [](ControlTask *t) { (void)control_task_get_status(t); },
        [](ControlTask *t) {
            ControlTiming timing;
            (void)control_task_get_timing(t, &timing);
        },
        [](ControlTask *t) { control_task_reset_timing(t); },
        [](ControlTask *t) { control_task_reset_fault(t); },
        [](ControlTask *t) { control_task_stop(t); },
        [](ControlTask *t) { (void)control_task_set_param(t, VF_PARAM_ACCEL_RATE, 60.0f); },
        [](ControlTask *t) { (void)control_task_get_param(t, VF_PARAM_ACCEL_RATE); },
        [](ControlTask *t) { (void)control_task_get_param_range(t, VF_PARAM_ACCEL_RATE); },
    };
    for (const unsigned int before : {kUnmasked, kMasked}) {
        for (const auto call : calls) {
            g_mask = before;
            g_lock_calls = 0;
            call(&task_);
            EXPECT_EQ(g_lock_calls, 1);
            EXPECT_EQ(g_mask, before);
        }
    }
    EXPECT_EQ(g_pwm_calls, 2);
    EXPECT_EQ(g_unprotected_calls, 0);
}

/**
 * @test UT-TASK-08 保護の判定と出力の処理を、別々の周期で呼べる
 * @par 目的
 * 1 ms ごとの判定と 5 ms ごとの出力に分けても、それぞれの回数と周期で動き、割り込み禁止区間を使うことを確認する。
 * @verifies SPEC-FW-008 SPEC-FW-009 SPEC-FW-010 SPEC-TASK-002
 * @par 技法
 * 境界値分析（oc_trip_count = 5 に対する 4・5 回）
 * @pre oc_trip_count = 5、出力の周期 0.005 s = 1000 カウントで初期化する
 * @par 手順
 * -# 50 Hz の運転指令を出し、「判定 5 回 → 出力 1 回」を 2 回行う
 * -# 電流を 20 A にして判定を 4 回行い、0 A に戻して 1 回行う
 * -# 電流を 20 A にして判定を 5 回行い、出力を 1 回行う
 * @par 期待値
 * - 手順 1: RUN、0.5 Hz、PWM の指令 2 回、計測した間隔は 1000 カウント（判定は間隔に数えない）
 * - 手順 2: RUN のまま
 * - 手順 3: FAULT、0 V、PWM の指令は増えない
 * - HAL はすべて割り込みを禁止した状態で呼ばれ、戻った後は許可に戻る
 */
TEST_F(ControlTaskTest, ProtectAndControlRunAtTheirOwnRates)
{
    VfConfig cfg = kVf;
    cfg.oc_trip_count = 5U;
    control_task_init(&task_, &port_, &io_, &cfg, 0.005f, kPeriod);
    const auto protect = [this](int n) {
        for (int i = 0; i < n; ++i) {
            control_task_on_protect(&task_);
            EXPECT_EQ(g_mask, kUnmasked);
        }
    };

    control_task_start(&task_, 50.0f);
    for (unsigned int i = 0U; i < 2U; ++i) {
        g_now = i * kPeriod;
        protect(5);
        control_task_on_control(&task_);
        EXPECT_EQ(g_mask, kUnmasked);
    }
    ControlTiming t;
    EXPECT_EQ(control_task_get_status(&task_).state, INV_STATE_RUN);
    EXPECT_FLOAT_EQ(control_task_get_status(&task_).freq_hz, 0.5f);
    EXPECT_EQ(g_pwm_calls, 2);
    ASSERT_TRUE(control_task_get_timing(&task_, &t));
    EXPECT_EQ(t.interval_min, kPeriod);
    EXPECT_EQ(t.interval_max, kPeriod);

    g_current_a = 20.0f;
    protect(4);
    g_current_a = 0.0f;
    protect(1);
    EXPECT_EQ(control_task_get_status(&task_).state, INV_STATE_RUN);

    g_current_a = 20.0f;
    protect(5);
    control_task_on_control(&task_);
    EXPECT_EQ(control_task_get_status(&task_).state, INV_STATE_FAULT);
    EXPECT_FLOAT_EQ(control_task_get_status(&task_).voltage_v, 0.0f);
    EXPECT_EQ(g_pwm_calls, 2);
    EXPECT_EQ(g_unprotected_calls, 0);
}

// ---- 並行実行 ----

std::mutex g_mutex; ///< 割り込み禁止の代わり

/** @brief ミューテックスによる排他 @return 使わない値 */
unsigned int MutexLock()
{
    g_mutex.lock();
    return 0U;
}
/** @brief ミューテックスによる排他の解除 */
void MutexUnlock(unsigned int)
{
    g_mutex.unlock();
}
/** @brief PC の時計 @return 経過時間 [µs] */
unsigned int SteadyNowUs()
{
    const auto t = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<unsigned int>(
        std::chrono::duration_cast<std::chrono::microseconds>(t).count());
}

/** @brief 実機の HALと同じく、指令を 2 つの変数で割り込みに渡す HAL の状態 */
struct SharedCommand {
    float voltage_v; ///< 電圧の指令 [V]
    float freq_hz;   ///< 周波数の指令 [Hz]
};

/**
 * @test UT-TASK-07 割り込みとメイン処理が同時に動いてもデータが競合しない
 * @par 目的
 * 途中まで書き換えた状態を読まないことと、排他されていない読み書きがないことを確認する。
 * @verifies SPEC-TASK-003
 * @par 技法
 * 並行実行（ThreadSanitizer は `just tsan` で付ける）
 * @pre 割り込み禁止はミューテックス、割り込みはスレッドで代用する
 * @par 手順
 * -# 制御周期の処理を 20000 回、別のスレッドで続けて行う
 * -# その間、PWM の更新割り込みの代わりのスレッドで、HAL に渡った電圧と周波数を読む
 * -# その間、メイン処理から運転・停止・リセット・状態と計測結果の読み出し・計測のやり直しを繰り返す
 * @par 期待値
 * - 読んだ状態と HAL の指令は、いつも 電圧 = 周波数 × 4 V/Hz（上限 200 V）を満たす
 * - ThreadSanitizer がデータ競合を報告しない
 */
TEST(ControlTaskConcurrencyTest, NoDataRace)
{
    SharedCommand cmd = {0.0f, 0.0f};
    const HalInverter hal = {
        [](void *ctx, float v, float f) { *static_cast<SharedCommand *>(ctx) = {v, f}; },
        [](void *) { return 1.0f; },
        [](void *ctx) { *static_cast<SharedCommand *>(ctx) = {0.0f, 0.0f}; },
        [](void *) { return false; },
        &cmd,
    };
    const ControlPort port = {MutexLock, MutexUnlock, SteadyNowUs};
    ControlTask task;
    InverterIo io;
    inverter_io_init(&io, &hal);
    control_task_init(&task, &port, &io, &kVf, kDt, kPeriod);

    const auto is_consistent = [](float v, float f) {
        return v == ((f * 4.0f > 200.0f) ? 200.0f : f * 4.0f);
    };
    std::atomic<bool> done{false};
    int torn_commands = 0;
    int torn_status = 0;

    std::thread timer([&] {
        for (int i = 0; i < 20000; ++i) {
            control_task_on_timer(&task);
        }
        done = true;
    });
    std::thread pwm([&] {
        do {
            const unsigned int saved = port.lock();
            const SharedCommand c = cmd;
            port.unlock(saved);
            torn_commands += is_consistent(c.voltage_v, c.freq_hz) ? 0 : 1;
        } while (!done);
    });
    do {
        ControlTiming timing;
        control_task_start(&task, 60.0f);
        const ControlStatus s = control_task_get_status(&task);
        torn_status += is_consistent(s.voltage_v, s.freq_hz) ? 0 : 1;
        (void)control_task_get_timing(&task, &timing);
        control_task_stop(&task);
        control_task_reset_fault(&task);
        control_task_reset_timing(&task);
    } while (!done);
    timer.join();
    pwm.join();
    EXPECT_EQ(torn_commands, 0);
    EXPECT_EQ(torn_status, 0);
}

/** @brief 遮断したゲートが有効に戻されないかを調べる HAL の状態 */
struct GateRecord {
    bool gate_on;  ///< ゲートが有効か
    bool hw_trip;  ///< ハードウェア遮断の記録
};

/**
 * @test UT-TASK-09 出力の処理の途中で異常が起きても、遮断したゲートが有効に戻らない
 * @par 目的
 * 判定と出力を別々のタスクで動かしても、出力の処理の続きがゲートを入れ直さないことを確認する。
 * @verifies SPEC-FW-010
 * @par 技法
 * 並行実行（ThreadSanitizer は `just tsan` で付ける）
 * @pre 割り込み禁止はミューテックス、タスクはスレッドで代用する
 * @par 手順
 * -# 出力の処理と運転の指令を、別のスレッドで続けて行う
 * -# その間に「遮断の記録を付けて判定 → 状態とゲートを読む → リセット」を 5000 回繰り返す
 * @par 期待値
 * - FAULT の間に読んだゲートは、いつも遮断されている
 * - ThreadSanitizer がデータ競合を報告しない
 */
TEST(ControlTaskConcurrencyTest, GateStaysOffAfterTrip)
{
    GateRecord gate = {false, false};
    const HalInverter hal = {
        [](void *ctx, float, float) { static_cast<GateRecord *>(ctx)->gate_on = true; },
        [](void *) { return 1.0f; },
        [](void *ctx) { static_cast<GateRecord *>(ctx)->gate_on = false; },
        [](void *ctx) { return static_cast<GateRecord *>(ctx)->hw_trip; },
        &gate,
    };
    const ControlPort port = {MutexLock, MutexUnlock, SteadyNowUs};
    ControlTask task;
    InverterIo io;
    inverter_io_init(&io, &hal);
    control_task_init(&task, &port, &io, &kVf, 0.005f, kPeriod);

    std::atomic<bool> done{false};
    std::thread control([&] {
        while (!done) {
            control_task_start(&task, 50.0f);
            control_task_on_control(&task);
        }
    });
    const auto set_trip = [&](bool tripped) {
        const unsigned int saved = port.lock();
        gate.hw_trip = tripped;
        port.unlock(saved);
    };
    int reenabled = 0;
    int not_fault = 0;
    for (int i = 0; i < 5000; ++i) {
        set_trip(true);
        control_task_on_protect(&task);
        std::this_thread::yield();
        not_fault += (control_task_get_status(&task).state == INV_STATE_FAULT) ? 0 : 1;
        const unsigned int saved = port.lock();
        reenabled += gate.gate_on ? 1 : 0;
        port.unlock(saved);
        set_trip(false);
        control_task_reset_fault(&task);
        std::this_thread::yield();
    }
    done = true;
    control.join();
    EXPECT_EQ(not_fault, 0);
    EXPECT_EQ(reenabled, 0);
}

/**
 * @test UT-TASK-10 設定値を変え、次の制御周期から使う
 * @par 目的
 * 割り込みと共有する設定値を、メイン処理から変えられ、保護の値は STOP のときだけ変わることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-TASK-003
 * @par 技法
 * 状態遷移（STOP・RUN）× 同値分割（いつでも変えられる値・STOP だけの値）
 * @par 手順
 * -# STOP で過電流しきい値を 10 A にする
 * -# 50 Hz で運転し、割り込みを 1 回起こしてから、加減速レートを 100 Hz/s にして、もう 1 回起こす
 * -# 過電流しきい値を 5 A にする
 * -# 電流を 12 A にして、割り込みを 1 回起こす
 * @par 期待値
 * - 手順 1: PARAM_OK。範囲は 1〜15 A、STOP だけ
 * - 手順 2: 周波数は 0.5 Hz の後、1.5 Hz。目標は 50 Hz、運転指令あり
 * - 手順 3: PARAM_NOT_STOPPED で、値は 10 A のまま
 * - 手順 4: 過電流の判定が続いた回数は 1
 */
TEST_F(ControlTaskTest, ParameterIsUsedFromNextPeriod)
{
    const ParamRange range = control_task_get_param_range(&task_, VF_PARAM_OC_THRESHOLD);
    EXPECT_FLOAT_EQ(range.min, 1.0f);
    EXPECT_FLOAT_EQ(range.max, 15.0f);
    EXPECT_TRUE(range.stop_only);
    EXPECT_EQ(control_task_set_param(&task_, VF_PARAM_OC_THRESHOLD, 10.0f), PARAM_OK);

    control_task_start(&task_, 50.0f);
    InterruptAt(0U);
    EXPECT_FLOAT_EQ(control_task_get_status(&task_).freq_hz, 0.5f);
    EXPECT_EQ(control_task_set_param(&task_, VF_PARAM_ACCEL_RATE, 100.0f), PARAM_OK);
    InterruptAt(kPeriod);
    ControlStatus s = control_task_get_status(&task_);
    EXPECT_FLOAT_EQ(s.freq_hz, 1.5f);
    EXPECT_FLOAT_EQ(s.target_hz, 50.0f);
    EXPECT_TRUE(s.run_cmd);
    EXPECT_EQ(s.oc_count, 0U);

    EXPECT_EQ(control_task_set_param(&task_, VF_PARAM_OC_THRESHOLD, 5.0f), PARAM_NOT_STOPPED);
    EXPECT_FLOAT_EQ(control_task_get_param(&task_, VF_PARAM_OC_THRESHOLD), 10.0f);

    g_current_a = 12.0f;
    InterruptAt(2U * kPeriod);
    s = control_task_get_status(&task_);
    EXPECT_EQ(s.oc_count, 1U);
    EXPECT_EQ(s.state, INV_STATE_RUN);
}

} // namespace
