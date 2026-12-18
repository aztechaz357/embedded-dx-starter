/**
 * @file test_inverter_io.cpp
 * @brief Middleware 層の入出力（inverter_io）のコンポーネントテスト（UT-IO-01〜04）
 *
 * @par テスト対象
 * inverter_io.h の計測・電圧指令・遮断。Application 層の代わりに HAL を呼ぶ唯一の部品。
 *
 * @par テスト構成
 * HAL に、呼ばれた順番と引数を記録する Fake（Log）を注入する。Application 層と HAL の実装はリンクしない。
 *
 * @par テスト技法
 * 呼び出しの順番と引数の確認。V/f 制御用とベクトル制御用のそれぞれで、計測と指令・遮断を確かめる。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hal_inverter.h"
#include "inverter_io.h"

namespace {

/** @brief HAL の呼び出しの記録と、HAL が返す値 */
struct Log {
    std::vector<std::string> calls; ///< 呼ばれた関数（順番どおり）
    std::vector<float> args;        ///< 最後の電圧指令の引数
    bool hw_trip = false;           ///< poll_hw_trip が返す値（入力）
};

/** @brief ctx を Log に戻す @param ctx HAL の ctx @return 記録 */
Log &AsLog(void *ctx)
{
    return *static_cast<Log *>(ctx);
}

/** @brief gate_shutdown の Fake @param ctx 記録 */
void FakeShutdown(void *ctx)
{
    AsLog(ctx).calls.emplace_back("shutdown");
}

/** @brief poll_hw_trip の Fake @param ctx 記録 @return Log::hw_trip */
bool FakePoll(void *ctx)
{
    AsLog(ctx).calls.emplace_back("poll");
    return AsLog(ctx).hw_trip;
}

/** @brief V/f 制御用の Fake HAL @param log 記録 @return HAL */
HalInverter MakeHal(Log *log)
{
    return {[](void *ctx, float v, float f) {
                AsLog(ctx).calls.emplace_back("pwm");
                AsLog(ctx).args = {v, f};
            },
            [](void *ctx) {
                AsLog(ctx).calls.emplace_back("current");
                return -3.5f;
            },
            FakeShutdown, FakePoll, log};
}

/** @brief ベクトル制御用の Fake HAL @param log 記録 @return HAL */
HalVectorInverter MakeVecHal(Log *log)
{
    return {[](void *ctx, float u, float v, float w) {
                AsLog(ctx).calls.emplace_back("pwm");
                AsLog(ctx).args = {u, v, w};
            },
            [](void *ctx, float *iu, float *iv, float *iw) {
                AsLog(ctx).calls.emplace_back("currents");
                *iu = 1.0f;
                *iv = 2.0f;
                *iw = -3.0f;
            },
            [](void *ctx) {
                AsLog(ctx).calls.emplace_back("angle");
                return 0.5f;
            },
            FakeShutdown, FakePoll, log};
}

/**
 * @test UT-IO-01 V/f 制御の計測は、電流・ハードウェア遮断の順に 1 回ずつ読む
 * @par 目的
 * 遮断の記録は読むと消えるので、1 回の計測で 1 回だけ読むことを確認する。
 * @verifies SPEC-ARCH-001, SPEC-PROT-009
 * @par 技法
 * 呼び出しの順番の確認、同値分割（遮断なし / あり）
 * @par 手順
 * -# 遮断なしで計測し、続けて遮断ありで計測する
 * @par 期待値
 * - 電流 −3.5 A（符号付き）、遮断 = false → true、呼び出しは current → poll を 2 回
 */
TEST(InverterIo, MeasureReadsCurrentThenTrip)
{
    Log log;
    const HalInverter hal = MakeHal(&log);
    InverterIo io;
    inverter_io_init(&io, &hal);
    EXPECT_TRUE(log.calls.empty());

    InverterInput in = inverter_io_measure(&io);
    EXPECT_EQ(in.current_a, -3.5f);
    EXPECT_FALSE(in.hw_tripped);
    log.hw_trip = true;
    in = inverter_io_measure(&io);
    EXPECT_TRUE(in.hw_tripped);
    EXPECT_EQ(log.calls, (std::vector<std::string>{"current", "poll", "current", "poll"}));
}

/**
 * @test UT-IO-02 V/f 制御の電圧指令と遮断を、そのまま HAL に伝える
 * @par 目的
 * 電圧と周波数を取り違えず、遮断のときに余計な指令を出さないことを確認する。
 * @verifies SPEC-ARCH-001, SPEC-VF-004, SPEC-PROT-003
 * @par 技法
 * 呼び出しの順番と引数の確認
 * @par 手順
 * -# 120 V・30 Hz を指令し、続けて遮断する
 * @par 期待値
 * - 引数 = (120, 30)、呼び出し = pwm → shutdown
 */
TEST(InverterIo, OutputAndShutdownReachHal)
{
    Log log;
    const HalInverter hal = MakeHal(&log);
    InverterIo io;
    inverter_io_init(&io, &hal);
    inverter_io_output(&io, 120.0f, 30.0f);
    inverter_io_shutdown(&io);
    EXPECT_EQ(log.args, (std::vector<float>{120.0f, 30.0f}));
    EXPECT_EQ(log.calls, (std::vector<std::string>{"pwm", "shutdown"}));
}

/**
 * @test UT-IO-03 ベクトル制御の計測は、三相の電流・機械角・ハードウェア遮断の順に 1 回ずつ読む
 * @par 目的
 * 相を取り違えず、電流と角度を続けて読む（時刻のずれを小さくする）ことを確認する。
 * @verifies SPEC-ARCH-001, SPEC-VEC-010, SPEC-PROT-009
 * @par 技法
 * 呼び出しの順番の確認
 * @par 手順
 * -# 遮断ありで計測する
 * @par 期待値
 * - 電流 (1, 2, −3) A、機械角 0.5 rad、遮断 = true、呼び出し = currents → angle → poll
 */
TEST(InverterIo, VectorMeasureReadsCurrentsAngleTrip)
{
    Log log;
    log.hw_trip = true;
    const HalVectorInverter hal = MakeVecHal(&log);
    VecInverterIo io;
    vec_inverter_io_init(&io, &hal);
    const VecInverterInput in = vec_inverter_io_measure(&io);
    EXPECT_EQ(in.current_a.u, 1.0f);
    EXPECT_EQ(in.current_a.v, 2.0f);
    EXPECT_EQ(in.current_a.w, -3.0f);
    EXPECT_EQ(in.mech_angle_rad, 0.5f);
    EXPECT_TRUE(in.hw_tripped);
    EXPECT_EQ(log.calls, (std::vector<std::string>{"currents", "angle", "poll"}));
}

/**
 * @test UT-IO-04 ベクトル制御の電圧指令と遮断を、そのまま HAL に伝える
 * @par 目的
 * 三相の電圧の相を取り違えないことを確認する。
 * @verifies SPEC-ARCH-001, SPEC-VEC-010, SPEC-PROT-003
 * @par 技法
 * 呼び出しの順番と引数の確認
 * @par 手順
 * -# U・V・W = 10・20・−30 V を指令し、続けて遮断する
 * @par 期待値
 * - 引数 = (10, 20, −30)、呼び出し = pwm → shutdown
 */
TEST(InverterIo, VectorOutputAndShutdownReachHal)
{
    Log log;
    const HalVectorInverter hal = MakeVecHal(&log);
    VecInverterIo io;
    vec_inverter_io_init(&io, &hal);
    const VecAbc v = {10.0f, 20.0f, -30.0f};
    vec_inverter_io_output(&io, &v);
    vec_inverter_io_shutdown(&io);
    EXPECT_EQ(log.args, (std::vector<float>{10.0f, 20.0f, -30.0f}));
    EXPECT_EQ(log.calls, (std::vector<std::string>{"pwm", "shutdown"}));
}

}  // namespace
