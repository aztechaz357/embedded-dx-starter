/**
 * @file test_acceptance.cpp
 * @brief 受け入れテスト（AT-01〜06）：装置を使う人の要求が満たされているかを確かめる
 *
 * @par テスト対象
 * ビルドした sim_inv。中の構造は見ず、操作（指令ファイル）と、見えるもの（CSV）だけで判定する。
 *
 * @par テストベース
 * 要求（USDM の REQ）とその理由。仕様の数値の境界は、コンポーネントテストとシステムテストで確かめる。
 * 操作の手順は spec/acceptance/ にあり、Rust 版と共通。
 *
 * @par 位置づけ
 * 利用者による受け入れの前に、自動で繰り返し確かめるためのもの。
 * 利用者の判断と実機での受け入れ（テスト設計書 10 章）の代わりにはならない。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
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

/** @brief 運転の記録の 1 行 */
struct Record {
    double t = 0.0;      ///< 時刻 [s]
    std::string state;   ///< 状態
    double freq = 0.0;   ///< 出力周波数（ベクトル制御では速度の目標）[Hz]
    double volt = 0.0;   ///< 出力電圧 [V]
    double cur = 0.0;    ///< 電流 [A]
    double speed = 0.0;  ///< 速度 [Hz]（ベクトル制御だけ）
};

/** @brief 運転の記録（行 k は時刻 k × 0.01 s） */
struct Operation {
    std::string header;        ///< CSV のヘッダ
    std::vector<Record> rows;  ///< 各行
    /**
     * @brief 続けて同じ状態を 1 つにまとめた並び
     * @return 例: "STOP RUN FAULT"
     */
    std::string States() const
    {
        std::string seq;
        std::string last;
        for (const Record &r : rows) {
            if (r.state != last) {
                seq += (seq.empty() ? "" : " ") + r.state;
                last = r.state;
            }
        }
        return seq;
    }
};

/**
 * @brief sim_inv を動かして記録を読む
 * @param args 起動オプション
 * @return 運転の記録
 */
Operation Operate(const std::string &args)
{
    Operation op;
    const std::string cmd = std::string("\"") + SIM_INV_PATH + "\" " + args;
    FILE *p = SIM_POPEN(cmd.c_str(), "r");
    if (p == nullptr) {
        ADD_FAILURE() << "cannot start: " << cmd;
        return op;
    }
    char buf[256];
    while (std::fgets(buf, sizeof buf, p) != nullptr) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
            line.pop_back();
        }
        if (op.header.empty()) {
            op.header = line;
            continue;
        }
        std::stringstream ss(line);
        std::vector<std::string> c;
        for (std::string cell; std::getline(ss, cell, ',');) {
            c.push_back(cell);
        }
        if (c.size() < 5U) {
            ADD_FAILURE() << "列が足りない: " << line;
            continue;
        }
        Record r{std::stod(c[0]), c[1], std::stod(c[2]), std::stod(c[3]), std::stod(c[4]), 0.0};
        if (c.size() > 5U) {
            r.speed = std::stod(c[5]);
        }
        op.rows.push_back(r);
    }
    EXPECT_EQ(SIM_PCLOSE(p), 0) << cmd;
    return op;
}

/**
 * @brief spec/acceptance/ の操作手順で sim_inv を動かす
 * @param file 操作手順のファイル名
 * @param args 追加の起動オプション
 * @return 運転の記録
 */
Operation Follow(const std::string &file, const std::string &args = "")
{
    return Operate(args + " --commands \"" + SPEC_ACCEPTANCE_DIR + "/" + file + "\" --duration 10");
}

/**
 * @test AT-01 操作者が装置を起動し、速度を変え、止められる
 * @par 要求
 * REQ-CMD-01、REQ-VF-01、REQ-VF-02
 * @par 目的
 * ポンプやファンの日常の操作が、機械に衝撃を与えずにできることを確認する。
 * @verifies SPEC-CMD-002 SPEC-CMD-005 SPEC-CMD-006 SPEC-VF-001 SPEC-VF-005 SPEC-VF-006
 * @par 技法
 * ユースケース（at-01-pump-operation.txt）
 * @pre 装置は止まっている
 * @par 手順
 * -# 30 Hz で運転し、途中で 50 Hz に上げ、最後に停止を指令する
 * @par 期待値
 * - 状態は STOP → RUN → STOP の順に変わり、0.10 s の指令と同じ周期に運転を始める
 * - 速度を変える前は 30 Hz、停止の前は 50 Hz で運転している
 * - 周波数は 1 行（10 ms）に 0.5 Hz を超えて変わらず、運転中の電圧は周波数の 4 倍
 * - 最後は止まっていて、0 Hz・0 V、電流は 0.1 A 未満
 */
TEST(AcceptanceTest, OperatorStartsChangesSpeedAndStops)
{
    const Operation op = Follow("at-01-pump-operation.txt");
    ASSERT_EQ(op.rows.size(), 500U);
    EXPECT_EQ(op.States(), "STOP RUN STOP");
    EXPECT_EQ(op.rows[10].state, "RUN");
    EXPECT_EQ(op.rows[149].freq, 30.0);
    EXPECT_EQ(op.rows[299].freq, 50.0);
    for (size_t k = 1U; k < op.rows.size(); ++k) {
        const Record &r = op.rows[k];
        EXPECT_LE(std::fabs(r.freq - op.rows[k - 1U].freq), 0.5 + 1e-9) << r.t;
        if (r.state == "RUN") {
            EXPECT_NEAR(r.volt, 4.0 * r.freq, 0.05) << r.t;
        }
    }
    const Record &last = op.rows.back();
    EXPECT_EQ(last.freq, 0.0);
    EXPECT_EQ(last.volt, 0.0);
    EXPECT_LT(std::fabs(last.cur), 0.1);
}

/**
 * @test AT-02 過負荷で自動的に止まり、操作者が解除するまで動き出さない
 * @par 要求
 * REQ-PROT-01、REQ-PROT-02
 * @par 目的
 * 過電流で装置を壊さないことと、止まった装置が作業者の意図なしに動き出さないことを確認する。
 * @verifies SPEC-PROT-003 SPEC-PROT-005 SPEC-PROT-006 SPEC-PROT-007 SPEC-PROT-008 SPEC-PROT-011
 * @par 技法
 * ユースケース（at-02-overload.txt）
 * @pre 50 Hz で運転している
 * @par 手順
 * -# 負荷を重くし、止まった後、解除せずに運転を指令する
 * -# 負荷を戻して異常を解除し、運転を指令する
 * @par 期待値
 * - 状態は STOP → RUN → FAULT → STOP → RUN の順に変わる
 * - 電流が初めて 15 A を超えた行から 3 行目までに FAULT になる
 * - 解除するまでの行はすべて FAULT・0 V（運転の指令では動き出さない）
 * - 解除だけでは動き出さず、運転を指令してから 30 Hz まで運転できる
 */
TEST(AcceptanceTest, OverloadStopsUntilTheOperatorResets)
{
    const Operation op = Follow("at-02-overload.txt");
    ASSERT_EQ(op.rows.size(), 400U);
    EXPECT_EQ(op.States(), "STOP RUN FAULT STOP RUN");
    size_t over = 0U;
    while (over < op.rows.size() && std::fabs(op.rows[over].cur) <= 15.0) {
        ++over;
    }
    size_t fault = 0U;
    while (fault < op.rows.size() && op.rows[fault].state != "FAULT") {
        ++fault;
    }
    ASSERT_LT(fault, 200U) << "解除前の運転指令（2.00 s）より前に止まること";
    EXPECT_LE(over, fault);
    EXPECT_LE(fault - over, 2U);
    for (size_t k = fault; k < 250U; ++k) {
        EXPECT_EQ(op.rows[k].state, "FAULT") << op.rows[k].t;
        EXPECT_EQ(op.rows[k].volt, 0.0) << op.rows[k].t;
    }
    for (size_t k = 250U; k < 260U; ++k) {
        EXPECT_EQ(op.rows[k].state, "STOP") << op.rows[k].t;
    }
    EXPECT_EQ(op.rows.back().freq, 30.0);
}

/**
 * @test AT-03 一瞬の過電流では止まらず、運転を続ける
 * @par 要求
 * REQ-PROT-03
 * @par 目的
 * 短い乱れのたびに装置が止まり、操作者が解除に行くことにならないことを確認する。
 * @verifies SPEC-PROT-011 SPEC-PROT-012
 * @par 技法
 * ユースケース（at-03-momentary-overcurrent.txt）
 * @pre 50 Hz で運転している
 * @par 手順
 * -# 負荷を 2 周期（20 ms）だけ重くして戻す
 * @par 期待値
 * - 電流は一度 15 A を超えるが、状態は RUN のまま
 * - 最後は元の電流 10 A に戻る（誤差 0.05 A 以内）
 */
TEST(AcceptanceTest, MomentaryOvercurrentDoesNotStopTheMachine)
{
    const Operation op = Follow("at-03-momentary-overcurrent.txt");
    ASSERT_EQ(op.rows.size(), 250U);
    EXPECT_EQ(op.States(), "STOP RUN");
    double peak = 0.0;
    for (const Record &r : op.rows) {
        peak = std::fmax(peak, r.cur);
    }
    EXPECT_GT(peak, 15.0);
    EXPECT_NEAR(op.rows.back().cur, 10.0, 0.05);
}

/**
 * @test AT-04 ベクトル制御では、負荷が増えても速度を保てる
 * @par 要求
 * REQ-VEC-03
 * @par 目的
 * 搬送機のように負荷が変わる装置でも、決めた速度で動かせることを確認する。
 * @verifies SPEC-VEC-013 SPEC-VEC-023
 * @par 技法
 * ユースケース（at-04-load-change.txt、--control vector）
 * @pre 40 Hz・負荷なしで運転している
 * @par 手順
 * -# 負荷トルクを 2 N·m にする
 * @par 期待値
 * - 止まらずに運転を続ける
 * - 負荷が増えた直後は速度が 1 % を超えて下がるが、0.8 s 後からは 40 Hz の 1 % 以内に戻る
 */
TEST(AcceptanceTest, VectorControlHoldsSpeedUnderLoad)
{
    const Operation op = Follow("at-04-load-change.txt", "--control vector");
    ASSERT_EQ(op.rows.size(), 250U);
    EXPECT_EQ(op.States(), "STOP RUN");
    EXPECT_NEAR(op.rows[149].speed, 40.0, 0.4);
    double lowest = 100.0;
    for (size_t k = 150U; k < op.rows.size(); ++k) {
        lowest = std::fmin(lowest, op.rows[k].speed);
        if (k >= 230U) {
            EXPECT_NEAR(op.rows[k].speed, 40.0, 0.4) << op.rows[k].t;
        }
    }
    EXPECT_LT(lowest, 39.6);
}

/**
 * @test AT-05 どちらの制御方式を選んでも、同じ操作で運転・停止できる
 * @par 要求
 * REQ-VEC-04、REQ-CMD-01
 * @par 目的
 * 制御方式を変えても、操作を覚え直さなくてよいことを確認する。
 * @verifies SPEC-VEC-012 SPEC-VEC-014 SPEC-VEC-015
 * @par 技法
 * ユースケース（at-05-start-stop.txt）を、2 つの制御方式で比べる
 * @par 手順
 * -# 同じ操作手順を --control vf と --control vector で動かす
 * @par 期待値
 * - どちらも STOP → RUN → STOP の順に変わり、状態が変わる時刻の差は 1 行（10 ms）以内
 */
TEST(AcceptanceTest, SameOperationWorksForBothControlModes)
{
    const Operation vf = Follow("at-05-start-stop.txt", "--control vf");
    const Operation vec = Follow("at-05-start-stop.txt", "--control vector");
    ASSERT_EQ(vf.rows.size(), 250U);
    ASSERT_EQ(vec.rows.size(), 250U);
    EXPECT_EQ(vf.States(), "STOP RUN STOP");
    EXPECT_EQ(vec.States(), "STOP RUN STOP");
    const auto run_rows = [](const Operation &op) {
        int n = 0;
        for (const Record &r : op.rows) {
            n += (r.state == "RUN") ? 1 : 0;
        }
        return n;
    };
    EXPECT_EQ(vf.rows[10].state, "RUN");
    EXPECT_EQ(vec.rows[10].state, "RUN");
    EXPECT_NEAR(run_rows(vf), run_rows(vec), 1);
}

/**
 * @test AT-06 運転の記録から、いつ何が起きたかが分かる
 * @par 要求
 * REQ-CMD-02
 * @par 目的
 * 異常停止の後に、操作者や保守の担当者が原因を調べられることを確認する。
 * @verifies SPEC-CMD-007 SPEC-CMD-008 SPEC-SIM-003
 * @par 技法
 * ユースケース（標準シナリオ）
 * @par 手順
 * -# 標準シナリオ（運転 → 負荷の急変 → 異常停止）を動かし、記録を読む
 * @par 期待値
 * - 見出しに、時刻・状態・周波数・電圧・電流の名前と単位がある
 * - 10 ms ごとの記録が欠けずに並び、状態は STOP・RUN・FAULT の文字で読める
 * - 異常停止の前の行に、しきい値 15 A を超えた電流が残っている
 */
TEST(AcceptanceTest, RecordTellsWhatHappenedAndWhen)
{
    const Operation op = Operate("");
    EXPECT_EQ(op.header, "time_s,state,freq_hz,voltage_v,current_a");
    ASSERT_EQ(op.rows.size(), 251U);
    const std::set<std::string> names = {"STOP", "RUN", "FAULT"};
    size_t fault = 0U;
    for (size_t k = 0U; k < op.rows.size(); ++k) {
        EXPECT_NEAR(op.rows[k].t, static_cast<double>(k) * 0.01, 1e-9);
        EXPECT_EQ(names.count(op.rows[k].state), 1U) << op.rows[k].state;
        if (fault == 0U && op.rows[k].state == "FAULT") {
            fault = k;
        }
    }
    ASSERT_GT(fault, 0U);
    EXPECT_GT(op.rows[fault - 1U].cur, 15.0);
}

}  // namespace
