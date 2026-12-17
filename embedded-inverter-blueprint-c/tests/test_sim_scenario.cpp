/**
 * @file test_sim_scenario.cpp
 * @brief 標準シナリオのシミュレーションテスト（ST-01〜06）：sim_inv の CSV を期待値 CSV と比べる
 *
 * @par テスト対象
 * ビルドした sim_inv（4 層の結合 ＋ 模擬モータ）をオプションなしで起動したときの標準出力。
 *
 * @par 期待値
 * spec/expected/standard-scenario.csv（C 版・Rust 版に共通、ヘッダ ＋ 251 行）。
 * USDM の仕様の式から sim_inv とは別に計算した値で、パスは CMake が SIM_EXPECTED_CSV として渡す。
 *
 * @par 比べ方
 * 区間ごとにテストを分け、ST-01〜06 で全 251 行を文字列として比べる（書式の違いも失敗にする）。
 * 区間の代表の行は、期待値ファイルの書き換えにも気づけるようにテストにも値を書いている。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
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

/** @brief CSV の行数（ヘッダ ＋ 0.00〜2.50 s の 251 行） */
constexpr size_t kLineCount = 252U;

/**
 * @brief 行末の改行（LF・CRLF）を除く
 * @param s 1 行
 * @return 改行を除いた行
 */
std::string TrimEol(std::string s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) {
        s.pop_back();
    }
    return s;
}

/**
 * @brief 標準シナリオのテストフィクスチャ
 *
 * 各テストの前に期待値 CSV を読み、sim_inv をオプションなしで実行して、行数とヘッダを確かめる。
 */
class SimScenarioTest : public ::testing::Test {
protected:
    /** @brief 期待値と実際の出力を読み込む（行数が違えばここで失敗にする） */
    void SetUp() override
    {
        std::ifstream in(SIM_EXPECTED_CSV);
        ASSERT_TRUE(in.is_open()) << "cannot open: " << SIM_EXPECTED_CSV;
        std::string s;
        while (std::getline(in, s)) {
            expected_.push_back(TrimEol(s));
        }

        const std::string cmd = std::string("\"") + SIM_INV_PATH + "\"";
        FILE *p = SIM_POPEN(cmd.c_str(), "r");
        ASSERT_NE(p, nullptr) << "cannot start: " << cmd;
        char buf[256];
        while (std::fgets(buf, sizeof buf, p) != nullptr) {
            actual_.push_back(TrimEol(buf));
        }
        EXPECT_EQ(SIM_PCLOSE(p), 0);

        ASSERT_EQ(expected_.size(), kLineCount);
        ASSERT_EQ(actual_.size(), kLineCount);
        EXPECT_EQ(actual_[0], expected_[0]);
    }

    /**
     * @brief 制御周期 first〜last の行が期待値と一致することを確かめる
     * @param first 最初の周期の番号（時刻 = 番号 × 0.01 s）
     * @param last  最後の周期の番号（この行も含む）
     */
    void ExpectRows(size_t first, size_t last) const
    {
        for (size_t k = first; k <= last; ++k) {
            EXPECT_EQ(actual_[k + 1U], expected_[k + 1U]) << "step " << k;
        }
    }

    /**
     * @brief sim_inv が出力した、制御周期 k の行を返す
     * @param k 周期の番号（時刻 = 番号 × 0.01 s）
     * @return CSV の行
     */
    const std::string &Row(size_t k) const { return actual_[k + 1U]; }

    std::vector<std::string> expected_;  ///< 期待値 CSV の全行（ヘッダを含む）
    std::vector<std::string> actual_;    ///< sim_inv の出力の全行（ヘッダを含む）
};

/**
 * @test ST-01 起動から運転指令の前までは STOP で出力しない
 * @par 目的
 * 運転指令の前に出力しないことと、CSV のヘッダ・書式を確認する。
 * @verifies SPEC-CMD-001 SPEC-SIM-002 SPEC-SIM-003
 * @par 技法
 * システムテスト（期待値 CSV との比較）・同値分割（運転指令の前）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - ヘッダは time_s,state,freq_hz,voltage_v,current_a
 * - 0.00〜0.09 s の 10 行が期待値と一致する（0.00 s は STOP,0.00,0.00,0.000）
 */
TEST_F(SimScenarioTest, StopsBeforeRunCommand)
{
    ExpectRows(0U, 9U);
    EXPECT_EQ(actual_[0], "time_s,state,freq_hz,voltage_v,current_a");
    EXPECT_EQ(Row(0U), "0.00,STOP,0.00,0.00,0.000");
}

/**
 * @test ST-02 0.10 s の運転指令で RUN になり V/f で加速する
 * @par 目的
 * 指令を受けた周期のうちに RUN になり、周波数と電圧が比例して増えることを確認する。
 * @verifies SPEC-CMD-002 SPEC-CMD-003 SPEC-VF-001 SPEC-VF-005 SPEC-SIM-001 SPEC-SIM-002
 * @par 技法
 * システムテスト（期待値 CSV との比較）・状態遷移テスト（STOP → RUN）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - 0.10〜1.08 s の 99 行が期待値と一致する（0.10 s は RUN,0.50,2.00,0.000）
 */
TEST_F(SimScenarioTest, AcceleratesAfterRunCommand)
{
    ExpectRows(10U, 108U);
    EXPECT_EQ(Row(10U), "0.10,RUN,0.50,2.00,0.000");
}

/**
 * @test ST-03 50 Hz・200 V に到達し、電流が 10 A に収束する
 * @par 目的
 * 目標周波数を保ち、電流が V / R = 200 V / 20 Ω = 10 A に落ち着くことを確認する。
 * @verifies SPEC-VF-002 SPEC-VF-007 SPEC-SIM-001
 * @par 技法
 * システムテスト（期待値 CSV との比較）・同値分割（定常運転）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - 1.09〜1.50 s の 42 行が期待値と一致する（1.09 s で RUN,50.00,200.00、1.50 s の電流は 10.000 A）
 */
TEST_F(SimScenarioTest, HoldsTargetAndSettles)
{
    ExpectRows(109U, 150U);
    EXPECT_EQ(Row(109U), "1.09,RUN,50.00,200.00,9.750");
    EXPECT_EQ(Row(150U), "1.50,RUN,50.00,200.00,10.000");
}

/**
 * @test ST-04 負荷急変の後、15 A を超えても 2 周期までは RUN のまま
 * @par 目的
 * 負荷抵抗の変更が電流に反映されること、15 A 以下ではトリップしないこと、
 * 15 A を超えても連続 N − 1 = 2 周期まではトリップしない（ノイズで誤トリップしない）ことを確認する。
 * @verifies SPEC-PROT-002 SPEC-PROT-011 SPEC-SIM-001 SPEC-SIM-002
 * @par 技法
 * システムテスト（期待値 CSV との比較）・同値分割（しきい値以下）・境界値分析（連続 N − 1 回）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - 1.51〜1.53 s の 3 行が期待値と一致する（1.51 s は RUN,50.00,200.00,13.000、1.53 s は RUN,50.00,200.00,18.130）
 */
TEST_F(SimScenarioTest, KeepsRunningUntilOvercurrentPersists)
{
    ExpectRows(151U, 153U);
    EXPECT_EQ(Row(151U), "1.51,RUN,50.00,200.00,13.000");
    EXPECT_EQ(Row(152U), "1.52,RUN,50.00,200.00,15.700");
    EXPECT_EQ(Row(153U), "1.53,RUN,50.00,200.00,18.130");
}

/**
 * @test ST-05 15 A を超えた状態が 3 周期続いた周期のうちに FAULT になり出力を止める
 * @par 目的
 * 過電流が連続 N = 3 周期になった周期に FAULT へ遷移し、周波数と電圧が 0 になることを確認する。
 * @verifies SPEC-PROT-002 SPEC-PROT-003 SPEC-PROT-005 SPEC-PROT-011
 * @par 技法
 * システムテスト（期待値 CSV との比較）・状態遷移テスト（RUN → FAULT）・境界値分析（連続 N 回）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - 1.54 s の行が期待値と一致する（FAULT,0.00,0.00,20.317）
 */
TEST_F(SimScenarioTest, TripsOnOvercurrent)
{
    ExpectRows(154U, 154U);
    EXPECT_EQ(Row(154U), "1.54,FAULT,0.00,0.00,20.317");
}

/**
 * @test ST-06 FAULT を保ち、電流が 0.9 倍ずつ減って 2.50 s で終わる
 * @par 目的
 * FAULT が保持され、ゲート遮断後の電流が 1 − R·dt / L = 0.9 倍ずつ減ることと、シナリオの長さを確認する。
 * @verifies SPEC-PROT-007 SPEC-SIM-001 SPEC-SIM-002
 * @par 技法
 * システムテスト（期待値 CSV との比較）・状態遷移テスト（FAULT の保持）
 * @par 手順
 * -# sim_inv（オプションなし）を実行し、出力を期待値 CSV と比べる
 * @par 期待値
 * - 1.55〜2.50 s の 96 行が期待値と一致する（1.55 s は FAULT,0.00,0.00,18.285）
 * - 行はヘッダ ＋ 251 行で終わる
 */
TEST_F(SimScenarioTest, HoldsFaultWhileCurrentDecays)
{
    ExpectRows(155U, 250U);
    EXPECT_EQ(Row(155U), "1.55,FAULT,0.00,0.00,18.285");
    EXPECT_EQ(Row(250U), "2.50,FAULT,0.00,0.00,0.001");
}

}  // namespace
