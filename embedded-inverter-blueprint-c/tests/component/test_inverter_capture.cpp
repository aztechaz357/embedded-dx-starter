/**
 * @file test_inverter_capture.cpp
 * @brief 1 ms ごとの電流の記録（inverter_capture）のコンポーネントテスト（UT-CAP-01〜07）
 *
 * @par テスト対象
 * firmware/inverter_capture.h。タスクからの呼び出しと UART への送信は、仮想評価ボードで確かめる（TN-07〜09）。
 *
 * @par 共通の前提条件
 * ためる行は 500 行で、きっかけの前が 400 行、きっかけの行から後が 100 行。
 * 電流には時刻 [ms] の 100 分の 1 を使い、行の取り違えが分かるようにする。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "inverter_capture.h"

namespace {

constexpr size_t kBefore = INVERTER_CAPTURE_ROWS - INVERTER_CAPTURE_AFTER; ///< きっかけの前の行の数

/** @brief 送る 1 行を読んだもの */
struct Row {
    double time_s;    ///< 時刻 [s]
    double current_a; ///< 電流 [A]
    int oc_count;     ///< 過電流の判定が続いた回数
};

/** @brief 記録を 1 つ持つテストフィクスチャ */
class InverterCaptureTest : public ::testing::Test {
protected:
    /**
     * @brief 1 ms 進めて、1 行ためる
     * @param state     状態
     * @param current_a 電流 [A]
     * @param oc_count  過電流の判定が続いた回数
     */
    void Record(InvState state, float current_a, unsigned int oc_count = 0U)
    {
        ControlStatus status{};
        status.state = state;
        status.current_a = current_a;
        status.oc_count = oc_count;
        ++now_ms_;
        inverter_capture_record(&capture_, now_ms_, &status);
    }

    /** @brief 運転中の行を続けてためる @param count 行の数 */
    void Run(size_t count)
    {
        for (size_t i = 0; i < count; ++i) {
            Record(INV_STATE_RUN, static_cast<float>(now_ms_ + 1U) * 0.01f);
        }
    }

    /** @brief FAULT の行を続けてためる @param count 行の数 */
    void Fault(size_t count)
    {
        for (size_t i = 0; i < count; ++i) {
            Record(INV_STATE_FAULT, 0.0f);
        }
    }

    /** @brief 指令を 1 つ実行する @param text "capture" より後ろの文字列 @return 返事 */
    std::string Execute(const std::string &text)
    {
        const InverterCaptureRequest request = inverter_capture_parse(text.c_str());
        const InverterCaptureResult result = inverter_capture_request(&capture_, request);
        char reply[160];
        inverter_capture_reply(request, result, reply, sizeof reply);
        return reply;
    }

    /** @brief 記録を最後まで送り、次の記録を始める。行は rows_ に入れる @return 見出しの行 */
    std::string Send()
    {
        EXPECT_TRUE(inverter_capture_is_ready(&capture_));
        std::vector<std::string> lines;
        bool more = true;
        while (more && (lines.size() < (INVERTER_CAPTURE_ROWS + 10U))) {
            char line[64];
            more = inverter_capture_line(&capture_, line, sizeof line);
            lines.emplace_back(line);
        }
        inverter_capture_finish(&capture_);
        EXPECT_EQ(lines.back(), "# end capture\n");
        rows_.clear();
        for (size_t i = 1; (i + 1U) < lines.size(); ++i) {
            Row row{};
            EXPECT_EQ(std::sscanf(lines[i].c_str(), "^%lf,%lf,%d\n", &row.time_s, &row.current_a,
                                  &row.oc_count),
                      3)
                << lines[i];
            rows_.push_back(row);
        }
        return lines.front();
    }

    InverterCapture capture_{}; ///< テスト対象
    uint32_t now_ms_ = 999U;    ///< 最後にためた時刻 [ms]
    std::vector<Row> rows_;     ///< 最後に送った記録の行
};

/**
 * @test UT-CAP-01 FAULT の前 400 ms と後 100 ms を、時刻の順に残す
 * @par 目的
 * いっぱいになった後も古い順に上書きし、FAULT の前後が 1 ms ごとに抜けなく並ぶことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 境界値分析（500 行をためる場所に 700 行）
 * @par 手順
 * -# capture on の後、運転中の行を 600 行、判定の回数が 1〜4 の行を 4 行、FAULT の行を 99 行ためる
 * -# FAULT の行をもう 1 行ためて、送る
 * @par 期待値
 * - 手順 1: まだ送らない
 * - 手順 2: 見出しは FAULT の時刻と 500 行。行は 1 ms ごとで、401 行目が FAULT。その前の 4 行の回数は 1〜4。運転中の行の電流は、その時刻の値
 */
TEST_F(InverterCaptureTest, KeepsRowsAroundFault)
{
    EXPECT_EQ(Execute(" on"), "# ok capture on");
    Run(600);
    for (unsigned int i = 1U; i <= 4U; ++i) {
        Record(INV_STATE_RUN, 20.0f, i);
    }
    Fault(INVERTER_CAPTURE_AFTER - 1U);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));
    Fault(1);
    // 1 行目が 1.000 s、605 行目（FAULT）が 1.604 s
    EXPECT_EQ(Send(), "# capture fault 1.604 500\n");
    ASSERT_EQ(rows_.size(), INVERTER_CAPTURE_ROWS);
    for (size_t i = 0; i < rows_.size(); ++i) {
        EXPECT_NEAR(rows_[i].time_s, 1.204 + (0.001 * static_cast<double>(i)), 1e-6);
    }
    EXPECT_NEAR(rows_[kBefore].time_s, 1.604, 1e-6);
    EXPECT_DOUBLE_EQ(rows_[kBefore].current_a, 0.0);
    for (size_t i = 0; i < 4U; ++i) {
        EXPECT_EQ(rows_[(kBefore - 4U) + i].oc_count, static_cast<int>(i) + 1);
        EXPECT_DOUBLE_EQ(rows_[(kBefore - 4U) + i].current_a, 20.0);
    }
    for (size_t i = 0; i < (kBefore - 4U); ++i) {
        EXPECT_NEAR(rows_[i].current_a, rows_[i].time_s * 10.0, 0.0051);
    }
}

/**
 * @test UT-CAP-02 始めてすぐに FAULT になったら、ためた分だけを送る
 * @par 目的
 * いっぱいになる前の記録に、書いていない行が混ざらないことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 境界値分析（前の行が 0 行・1 行）
 * @par 手順
 * -# capture on の直後の行を FAULT にして、100 行ためて送る
 * -# reset した後の運転中の行を 1 行、FAULT の行を 100 行ためて送る
 * @par 期待値
 * - 手順 1: 100 行で、最初の行が FAULT の時刻
 * - 手順 2: 101 行で、最初の行が FAULT の 1 ms 前
 */
TEST_F(InverterCaptureTest, SendsOnlyStoredRows)
{
    EXPECT_EQ(Execute(" on"), "# ok capture on");
    Fault(INVERTER_CAPTURE_AFTER);
    EXPECT_EQ(Send(), "# capture fault 1.000 100\n");
    ASSERT_EQ(rows_.size(), INVERTER_CAPTURE_AFTER);
    EXPECT_NEAR(rows_[0].time_s, 1.0, 1e-6);

    Run(1);
    Fault(INVERTER_CAPTURE_AFTER);
    EXPECT_EQ(Send(), "# capture fault 1.101 101\n");
    ASSERT_EQ(rows_.size(), INVERTER_CAPTURE_AFTER + 1U);
    EXPECT_NEAR(rows_[0].time_s, 1.100, 1e-6);
}

/**
 * @test UT-CAP-03 FAULT が続いている間は、送り終わっても同じ記録を繰り返さない
 * @par 目的
 * FAULT になったときだけをきっかけにし、UART を使い続けないことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 状態遷移（FAULT のまま・送っている間の FAULT・やめている間の FAULT）
 * @par 手順
 * -# 記録を 1 つ送り終えてから、FAULT のまま 1000 行ためる
 * -# もう 1 つの記録を送っている間に、RUN に戻り、また FAULT になり、送り終わった後も FAULT が続く
 * -# capture off の間に RUN から FAULT になり、その後に capture on にして 1000 行ためる
 * @par 期待値
 * - 手順 1〜3: 送る記録はできない
 */
TEST_F(InverterCaptureTest, FaultTriggersOnlyOnce)
{
    Execute(" on");
    Run(10);
    Fault(INVERTER_CAPTURE_AFTER);
    Send();
    Fault(1000);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));

    Run(10);
    Fault(INVERTER_CAPTURE_AFTER);
    ASSERT_TRUE(inverter_capture_is_ready(&capture_));
    Run(10);
    Fault(10);
    EXPECT_EQ(Send(), "# capture fault 2.120 500\n"); // 送っている間の行は混ざらない
    EXPECT_NEAR(rows_.back().time_s, 2.219, 1e-6);
    Fault(1000);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));

    Execute(" off");
    Run(10);
    Fault(10);
    Execute(" on");
    Fault(1000);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));
}

/**
 * @test UT-CAP-04 指令した時刻の前後を残す。その間に FAULT になったら、FAULT の前後を残す
 * @par 目的
 * 運転を続けたまま見られることと、先に指令しても FAULT の記録を失わないことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 状態遷移（きっかけの競合）
 * @par 手順
 * -# 500 行ためて capture now を実行し、100 行ためて送る
 * -# 500 行ためて capture now を実行し、50 行の後に FAULT になる
 * @par 期待値
 * - 手順 1: きっかけは now で、401 行目が指令の次の行
 * - 手順 2: きっかけは fault で、401 行目が FAULT の時刻
 */
TEST_F(InverterCaptureTest, NowKeepsRowsAroundRequest)
{
    Execute(" on");
    Run(500);
    EXPECT_EQ(Execute(" now"), "# ok capture now");
    Run(INVERTER_CAPTURE_AFTER);
    EXPECT_EQ(Send(), "# capture now 1.500 500\n");
    EXPECT_NEAR(rows_[kBefore].time_s, 1.5, 1e-6);

    Run(500);
    EXPECT_EQ(Execute(" now"), "# ok capture now");
    Run(50);
    Fault(INVERTER_CAPTURE_AFTER);
    EXPECT_EQ(Send(), "# capture fault 2.150 500\n");
    EXPECT_NEAR(rows_[kBefore].time_s, 2.15, 1e-6);
}

/**
 * @test UT-CAP-05 読めない指令と、受け付けられない時の指令を断る
 * @par 目的
 * 断った理由を返し、記録の状態を変えないことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 同値分割（形式）× 状態遷移（始める前・指令の後・送っている間）
 * @par 手順
 * -# 値なし・知らない語・余分な語・空白なしの指令を実行する
 * -# 始める前と、指令の後の行をためている間と、送っている間に capture now を実行する
 * -# 空白とタブのある指令を実行する
 * @par 期待値
 * - 手順 1: 選べる語を返す
 * - 手順 2: 始める前は「先に capture on」、ほかは「送り終わるまで待つ」ことを返す
 * - 手順 3: 受け付ける
 */
TEST_F(InverterCaptureTest, RejectsInvalidRequests)
{
    for (const std::string text : {"", " ", " start", " on off", "on", " o", " onn"}) {
        EXPECT_EQ(Execute(text), "# error capture on・off・now のどれかを指定してください") << text;
    }
    EXPECT_EQ(Execute(" now"), "# error capture 先に capture on を送ってください");
    EXPECT_EQ(Execute(" \ton\t "), "# ok capture on");
    Run(10);
    Execute(" now");
    Run(1);
    const std::string busy = "# error capture 前の記録を送り終わるまで待ってください";
    EXPECT_EQ(Execute(" now"), busy);
    Run(INVERTER_CAPTURE_AFTER - 1U);
    EXPECT_EQ(Execute(" now"), busy);
    EXPECT_EQ(Send(), "# capture now 1.010 110\n");
    EXPECT_EQ(Execute(" now"), "# ok capture now");
}

/**
 * @test UT-CAP-06 capture off でやめる。送っている記録は最後まで送る
 * @par 目的
 * 途中で切れた記録を送らないことと、始める前と同じ状態に戻ることを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 状態遷移
 * @par 手順
 * -# 始めないで、FAULT にして 1000 行ためる
 * -# capture on で 50 行ためて off にし、もう一度 on にして、50 行の後に FAULT にする
 * -# 送っている間に off にし、送り終わってから RUN と FAULT を繰り返す
 * @par 期待値
 * - 手順 1: 送る記録はできない
 * - 手順 2: off にする前の行は入らず、150 行になる
 * - 手順 3: 150 行をすべて送り、次の記録はできない
 */
TEST_F(InverterCaptureTest, OffStopsRecording)
{
    Run(1);
    Fault(1000);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));

    Execute(" on");
    Run(50);
    EXPECT_EQ(Execute(" off"), "# ok capture off");
    Execute(" on");
    Run(50);
    Fault(INVERTER_CAPTURE_AFTER);
    ASSERT_TRUE(inverter_capture_is_ready(&capture_));
    Execute(" off");
    Send();
    EXPECT_EQ(rows_.size(), 150U);

    Run(10);
    Fault(INVERTER_CAPTURE_AFTER);
    EXPECT_FALSE(inverter_capture_is_ready(&capture_));
}

/**
 * @test UT-CAP-07 どの電流も数として送り、抜けた時間があっても時刻がずれない
 * @par 目的
 * 測れなかった電流で行が壊れないことと、1 ms の処理が遅れたときも、行の時刻が正しいことを確認する。
 * @verifies SPEC-FW-016
 * @par 技法
 * 境界値分析（0.01 A・ためられる上限・測れないとき）
 * @par 手順
 * -# 1.23・-1.23・-0.004・400・-400 A と、+∞・-∞・NaN の行をためる
 * -# 3 ms 空けて 1 行ためた後、capture now の行を 100 行ためて送る
 * @par 期待値
 * - 手順 1: 0.01 A に丸めた値。400 A は上限の 327.66 A、測れなかった値は 999.999
 * - 手順 2: 空けた後の行は 3 ms 後の時刻で、最後の行も正しい時刻
 */
TEST_F(InverterCaptureTest, RowsAreNumericAndTimed)
{
    Execute(" on");
    for (const float a : {1.23f, -1.23f, -0.004f, 400.0f, -400.0f, INFINITY, -INFINITY, NAN}) {
        Record(INV_STATE_RUN, a);
    }
    now_ms_ += 2U;
    Run(1);
    Execute(" now");
    Run(INVERTER_CAPTURE_AFTER);
    EXPECT_EQ(Send(), "# capture now 1.011 109\n");
    const double expected[] = {1.23, -1.23, 0.0, 327.66, -327.66, 999.999, 999.999, 999.999};
    for (size_t i = 0; i < 8U; ++i) {
        EXPECT_DOUBLE_EQ(rows_[i].current_a, expected[i]);
        EXPECT_NEAR(rows_[i].time_s, 1.0 + (0.001 * static_cast<double>(i)), 1e-6);
    }
    EXPECT_NEAR(rows_[8].time_s, 1.010, 1e-6);
    EXPECT_NEAR(rows_.back().time_s, 1.110, 1e-6);
}

} // namespace
