/**
 * @file test_sim_realtime.cpp
 * @brief sim_inv の実時間モードのシステムテスト（ST-RT-01〜03）
 *
 * @par テスト対象
 * ビルドした sim_inv を別プロセスとして起動し、標準出力を 1 行ずつ読む（波形表示ツールと同じつなぎ方）。
 *
 * @par 共通の前提条件
 * - sim_inv のパスは CMake が SIM_INV_PATH として渡す
 * - 行が届いた時刻は、このテストのプロセスで std::chrono::steady_clock により測る
 * - CI の負荷を考え、遅れの許容は波形表示ツールの表示遅れの上限（0.1 s）に合わせる
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#ifdef _WIN32
#define SIM_POPEN  _popen  /**< 子プロセスを起動して標準出力を読む（Windows） */
#define SIM_PCLOSE _pclose /**< SIM_POPEN で起動したプロセスの終了を待つ（Windows） */
#else
#define SIM_POPEN  popen  /**< 子プロセスを起動して標準出力を読む（POSIX） */
#define SIM_PCLOSE pclose /**< SIM_POPEN で起動したプロセスの終了を待つ（POSIX） */
#endif

namespace {

/** @brief 届いた 1 行と、その時刻 */
struct Line {
    std::string text;  ///< 改行を除いた行
    double at_s;       ///< 起動からの経過時間 [s]
};

/**
 * @brief sim_inv を起動し、標準出力の全行と届いた時刻を返す
 * @param args sim_inv に渡すオプション
 * @return 行の一覧（終了まで読む）
 */
std::vector<Line> RunSim(const std::string &args)
{
    using Clock = std::chrono::steady_clock;
    const std::string cmd = std::string("\"") + SIM_INV_PATH + "\" " + args;
    std::vector<Line> lines;
    char buf[256];

    const auto start = Clock::now();
    FILE *p = SIM_POPEN(cmd.c_str(), "r");
    if (p == nullptr) {
        ADD_FAILURE() << "cannot start: " << cmd;
        return lines;
    }
    while (std::fgets(buf, sizeof buf, p) != nullptr) {
        std::string s(buf);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) {
            s.pop_back();
        }
        const std::chrono::duration<double> dt = Clock::now() - start;
        lines.push_back({s, dt.count()});
    }
    SIM_PCLOSE(p);
    return lines;
}

/**
 * @test ST-RT-01 実時間モードは 10 ms ごとに 1 行ずつ遅れなく届く
 * @par 目的
 * 表示ツールが運転中の挙動をその場で表示できるよう、行が実時間に合わせて 1 行ずつ届くことを確認する。
 * @verifies SPEC-SIM-005 SPEC-SIM-006
 * @par 技法
 * システムテスト（別プロセスとして起動し、行の到着時刻を測る）
 * @par 手順
 * -# sim_inv --realtime --duration 0.5 を起動し、全行と到着時刻を記録する
 * @par 期待値
 * - ヘッダ 1 行 ＋ データ 51 行（0.00〜0.50 s）
 * - k 番目のデータ行は、最初のデータ行から k × 10 ms の 0.01 s 前〜0.1 s 後に届く
 * - 最後の行は最初の行から 0.45 s 以上後に届く（一気に出していない）
 */
TEST(SimRealtimeTest, LinesArriveEveryControlPeriod)
{
    const auto lines = RunSim("--realtime --duration 0.5");
    ASSERT_EQ(lines.size(), 52U);
    EXPECT_EQ(lines[0].text, "time_s,state,freq_hz,voltage_v,current_a");
    EXPECT_EQ(lines[51].text.rfind("0.50,", 0), 0U);

    const double first = lines[1].at_s;
    for (size_t k = 1; k < lines.size(); ++k) {
        const double expected = static_cast<double>(k - 1) * 0.01;
        const double actual = lines[k].at_s - first;
        EXPECT_GE(actual, expected - 0.01) << "line " << k;
        EXPECT_LE(actual, expected + 0.1) << "line " << k;
    }
    EXPECT_GE(lines.back().at_s - first, 0.45);
}

/**
 * @test ST-RT-02 実時間モードでも値はオプションなしの出力と同じ
 * @par 目的
 * 実時間モードは出力の時刻を合わせるだけで、計算結果を変えないことを確認する。
 * @verifies SPEC-SIM-005
 * @par 技法
 * システムテスト（2 つのモードの出力の比較）
 * @par 手順
 * -# sim_inv（オプションなし）を起動して全行を記録する
 * -# sim_inv --realtime --duration 0.3 を起動して全行を記録する
 * @par 期待値
 * - 手順 1 はヘッダ ＋ 251 行
 * - 手順 2 の 32 行（ヘッダ ＋ 0.00〜0.30 s）が、手順 1 の先頭 32 行と一致する
 */
TEST(SimRealtimeTest, RealtimeValuesMatchBatchOutput)
{
    const auto batch = RunSim("");
    const auto rt = RunSim("--realtime --duration 0.3");
    ASSERT_EQ(batch.size(), 252U);
    ASSERT_EQ(rt.size(), 32U);
    for (size_t i = 0; i < rt.size(); ++i) {
        EXPECT_EQ(rt[i].text, batch[i].text) << "line " << i;
    }
}

/**
 * @test ST-RT-03 不正なオプションでは何も出力せずに終了する
 * @par 目的
 * 表示ツールが誤ったオプションで起動したとき、壊れた CSV を受け取らないことを確認する。
 * @verifies SPEC-SIM-006
 * @par 技法
 * システムテスト（異常系）
 * @par 手順
 * -# sim_inv --duration 1（--realtime なし）を起動する
 * @par 期待値
 * - 標準出力に 1 行も出ない（理由と使い方は標準エラーに出る）
 */
TEST(SimRealtimeTest, InvalidOptionPrintsNothingToStdout)
{
#ifdef _WIN32
    const auto lines = RunSim("--duration 1 2>NUL");
#else
    const auto lines = RunSim("--duration 1 2>/dev/null");
#endif
    EXPECT_TRUE(lines.empty());
}

}  // namespace
