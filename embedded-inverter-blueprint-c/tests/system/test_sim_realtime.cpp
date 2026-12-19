/**
 * @file test_sim_realtime.cpp
 * @brief sim_inv の実時間モードと指令のシステムテスト（ST-RT-01〜09）
 *
 * @par テスト対象
 * ビルドした sim_inv を別プロセスとして起動し、標準出力を 1 行ずつ読む（波形表示ツールと同じつなぎ方）。
 *
 * @par 共通の前提条件
 * - sim_inv のパスは CMake が SIM_INV_PATH として、指令ファイルのフォルダは SIM_SCENARIO_DIR として渡す
 * - 行が届いた時刻は、このテストのプロセスで std::chrono::steady_clock により測る
 * - CI の負荷を考え、遅れの許容は波形表示ツールの表示遅れの上限（0.1 s）に合わせる
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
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

/**
 * @brief ファイルの全行を読む（行末の CR は除く）
 * @param path ファイル
 * @return 行の一覧
 */
std::vector<std::string> ReadLines(const std::string &path)
{
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string s;
    while (std::getline(in, s)) {
        if (!s.empty() && s.back() == '\r') {
            s.pop_back();
        }
        lines.push_back(s);
    }
    return lines;
}

/**
 * @brief CSV の 1 行から列を取り出す
 * @param line  CSV の行
 * @param index 列の番号（0 始まり）
 * @return 列の文字列
 */
std::string Field(const std::string &line, int index)
{
    std::stringstream ss(line);
    std::string f;
    for (int i = 0; i <= index; ++i) {
        std::getline(ss, f, ',');
    }
    return f;
}

/**
 * @brief 状態の列から、続けて同じ状態を 1 つにまとめた並びを返す
 * @param lines CSV の全行（ヘッダを含む）
 * @return 状態の並び（例: STOP RUN FAULT）
 */
std::string StateSequence(const std::vector<std::string> &lines)
{
    std::string seq;
    std::string prev;
    for (size_t i = 1; i < lines.size(); ++i) {
        const std::string st = Field(lines[i], 1);
        if (st != prev) {
            seq += (seq.empty() ? "" : " ") + st;
            prev = st;
        }
    }
    return seq;
}

/**
 * @test ST-RT-04 実時間モードで標準入力の指令を反映し、形式の違う指令は理由を出して無視する
 * @par 目的
 * 表示ツールの操作パネルから送った運転・終了の指令が、動いているシミュレーションに届くことを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * システムテスト（別プロセスの標準入力に書き込む）
 * @par 手順
 * -# sim_inv --realtime --manual --duration 3 を起動する（標準出力・標準エラーはファイルへ）
 * -# 標準入力に "run 30" と "bogus 1" を書く
 * -# 0.5 s 待って "quit" を書き、終了を待つ
 * @par 期待値
 * - 最初の RUN の行は 0.2 s 以内（指令は次の制御周期で反映する）
 * - RUN の間、周波数は増え続ける
 * - quit で 3 s より前に終わる（最後の行は 2 s より前）
 * - 標準エラーに "bogus" を含む理由が出る
 */
TEST(SimRealtimeTest, StdinCommandsAreAppliedNextPeriod)
{
    const std::string dir = ::testing::TempDir();
    const std::string out = dir + "sim_rt04_out.csv";
    const std::string err = dir + "sim_rt04_err.txt";
    std::string cmd = std::string("\"") + SIM_INV_PATH + "\" --realtime --manual --duration 3 >\"" +
                      out + "\" 2>\"" + err + "\"";
#ifdef _WIN32
    cmd = "\"" + cmd + "\""; /* cmd /c が外側の引用符を外すため */
#endif
    FILE *p = SIM_POPEN(cmd.c_str(), "w");
    ASSERT_NE(p, nullptr);
    std::fputs("run 30\nbogus 1\n", p);
    std::fflush(p);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    std::fputs("quit\n", p);
    std::fflush(p);
    SIM_PCLOSE(p);

    const auto lines = ReadLines(out);
    ASSERT_GT(lines.size(), 2U);
    double first_run = -1.0;
    double prev_freq = -1.0;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (Field(lines[i], 1) != "RUN") {
            continue;
        }
        const double t = std::stod(Field(lines[i], 0));
        const double f = std::stod(Field(lines[i], 2));
        if (first_run < 0.0) {
            first_run = t;
        } else {
            EXPECT_GT(f, prev_freq) << lines[i];
        }
        prev_freq = f;
    }
    ASSERT_GE(first_run, 0.0) << "RUN の行がない";
    EXPECT_LE(first_run, 0.2);
    EXPECT_LT(std::stod(Field(lines.back(), 0)), 2.0);
    std::ifstream e(err);
    const std::string err_text((std::istreambuf_iterator<char>(e)), std::istreambuf_iterator<char>());
    EXPECT_NE(err_text.find("bogus"), std::string::npos) << err_text;
}

/**
 * @test ST-RT-05 標準シナリオの指令ファイルで、オプションなしと同じ CSV を出す
 * @par 目的
 * 指令ファイルの反映のタイミングが標準シナリオと同じ（周期の始め）であることを確認する。
 * Rust 版でも同じファイルで同じ CSV を出すことは just parity で確かめる。
 * @verifies SPEC-SIM-008
 * @par 技法
 * システムテスト（2 つの起動方法の出力の比較）
 * @par 手順
 * -# sim_inv（オプションなし）を起動する
 * -# sim_inv --commands scenarios/standard.txt を起動する
 * @par 期待値
 * - 2 つの出力が全行一致する（ヘッダ ＋ 251 行）
 */
TEST(SimRealtimeTest, StandardCommandsFileMatchesBuiltInScenario)
{
    const auto batch = RunSim("");
    const auto file = RunSim(std::string("--commands \"") + SIM_SCENARIO_DIR "/standard.txt\"");
    ASSERT_EQ(batch.size(), 252U);
    ASSERT_EQ(file.size(), batch.size());
    for (size_t i = 0; i < batch.size(); ++i) {
        EXPECT_EQ(file[i].text, batch[i].text) << "line " << i;
    }
}

/**
 * @test ST-RT-06 指令ファイルで過電流から復帰して再運転できる
 * @par 目的
 * 異常リセット・負荷抵抗の変更・停止・終了の指令が、決まった周期に反映されることを確認する。
 * @verifies SPEC-SIM-007 SPEC-SIM-008
 * @par 技法
 * システムテスト（状態遷移）
 * @par 手順
 * -# sim_inv --commands scenarios/overload-recovery.txt --duration 5 を起動する
 * @par 期待値
 * - 状態は STOP → RUN → FAULT → STOP → RUN → STOP の順に変わる
 * - 2.00 s の行は STOP（reset を周期の始めに反映）、2.10 s の行は RUN
 * - 4.00 s の quit で終わる（最後の行は 3.99 s、ヘッダ ＋ 400 行）
 */
TEST(SimRealtimeTest, OverloadRecoveryCommandsFile)
{
    const auto rows = RunSim(std::string("--commands \"") + SIM_SCENARIO_DIR +
                             "/overload-recovery.txt\" --duration 5");
    std::vector<std::string> lines;
    for (const auto &r : rows) {
        lines.push_back(r.text);
    }
    ASSERT_EQ(lines.size(), 401U);
    EXPECT_EQ(StateSequence(lines), "STOP RUN FAULT STOP RUN STOP");
    EXPECT_EQ(lines[201].rfind("2.00,STOP,", 0), 0U) << lines[201];
    EXPECT_EQ(lines[211].rfind("2.10,RUN,", 0), 0U) << lines[211];
    EXPECT_EQ(lines.back().rfind("3.99,", 0), 0U) << lines.back();
}

/**
 * @test ST-RT-07 運転中に加減速レートを変えると、加速の傾きが変わる
 * @par 目的
 * 設定値の変更が、止めずに次の制御周期から効くことと、返事が CSV の行の間に出ることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-003
 * @par 技法
 * システムテスト（変更の前後の傾きの比較）
 * @par 手順
 * -# sim_inv --commands scenarios/tune-accel.txt --duration 0.5 を起動する
 *    （0.10 s に run 50、0.20 s にしきい値 10 A、0.30 s に加減速 100 Hz/s）
 * @par 期待値
 * - 0.29 s の周波数は 10 Hz（50 Hz/s × 0.2 s）、0.39 s は 20 Hz（さらに 100 Hz/s × 0.1 s）
 * - 0.20 s の行の前に "# error set oc_threshold_a"、0.30 s の行の前に "# ok set accel_rate_hz_s 100 0.30"
 */
TEST(SimRealtimeTest, AccelRateChangesWhileRunning)
{
    const auto rows =
        RunSim(std::string("--commands \"") + SIM_SCENARIO_DIR + "/tune-accel.txt\" --duration 0.5");
    std::string prev;
    int checked = 0;
    for (const auto &r : rows) {
        if (r.text.rfind("0.20,", 0) == 0) {
            EXPECT_EQ(prev.rfind("# error set oc_threshold_a ", 0), 0U) << prev;
            ++checked;
        } else if (r.text.rfind("0.29,", 0) == 0) {
            EXPECT_EQ(Field(r.text, 2), "10.00");
            ++checked;
        } else if (r.text.rfind("0.30,", 0) == 0) {
            EXPECT_EQ(prev, "# ok set accel_rate_hz_s 100 0.30");
            ++checked;
        } else if (r.text.rfind("0.39,", 0) == 0) {
            EXPECT_EQ(Field(r.text, 2), "20.00");
            ++checked;
        }
        prev = r.text;
    }
    EXPECT_EQ(checked, 4);
}

/**
 * @test ST-RT-08 選んだ変数を、CSV の行の次に出す
 * @par 目的
 * 変数の行が CSV の行と同じ時刻・同じ値になることと、止めれば出なくなることを確認する。
 * @verifies SPEC-PARAM-007
 * @par 技法
 * システムテスト（CSV の値との比較）
 * @par 手順
 * -# sim_inv --commands scenarios/watch-vars.txt --duration 0.5 を起動する
 *    （0.05 s に watch freq_hz,target_hz,run_cmd、0.10 s に run 50、0.40 s に watch off）
 * @par 期待値
 * - "@" の行は 0.05〜0.39 s の 35 行だけで、どれも同じ時刻の CSV の行の次にある
 * - 出力周波数は CSV と同じ（小数点以下 2 桁まで）。目標周波数と運転指令は 0.10 s から 50 と 1
 */
TEST(SimRealtimeTest, WatchedVariablesFollowCsvRows)
{
    const auto rows =
        RunSim(std::string("--commands \"") + SIM_SCENARIO_DIR + "/watch-vars.txt\" --duration 0.5");
    std::string prev;
    int count = 0;
    for (const auto &r : rows) {
        if (r.text.rfind("@", 0) == 0) {
            const std::string time = Field(r.text, 0).substr(1);
            const bool running = std::stod(time) > 0.095;
            EXPECT_EQ(time, Field(prev, 0));
            EXPECT_NEAR(std::stod(Field(r.text, 1)), std::stod(Field(prev, 2)), 0.0051) << r.text;
            EXPECT_EQ(Field(r.text, 2), running ? "50.0000" : "0.0000") << r.text;
            EXPECT_EQ(Field(r.text, 3), running ? "1.0000" : "0.0000") << r.text;
            ++count;
        }
        prev = r.text;
    }
    EXPECT_EQ(count, 35);
}

/**
 * @test ST-RT-09 ベクトル制御で、変数を 1 ms ごとに出す
 * @par 目的
 * 1 ms の計測で行が抜けたり重なったりせず、負荷をかけた直後の動きが波形に出ることを確認する。
 * @verifies SPEC-PARAM-009 SPEC-PARAM-011
 * @par 技法
 * システムテスト（CSV の値との比較、行の間隔）
 * @par 手順
 * -# sim_inv --control vector --commands scenarios/watch-vector.txt --duration 0.5 を起動する
 *    （0.05 s に period 1 と watch iq_a,speed_hz,load_nm、0.10 s に run 30、0.30 s に set load_nm 2、0.40 s に period 10）
 * @par 期待値
 * - "@" の行は、0.050〜0.399 s は 1 ms ごとに 350 行、0.40〜0.50 s は 10 ms ごとに 11 行
 * - CSV の行の次の "@" の行は、同じ時刻の q 軸電流・回転速度と一致する
 * - 負荷トルクは 0.300 s から 2 N·m
 */
TEST(SimRealtimeTest, VectorVariablesEveryMillisecond)
{
    const auto rows = RunSim(std::string("--control vector --commands \"") + SIM_SCENARIO_DIR +
                             "/watch-vector.txt\" --duration 0.5");
    std::string prev;
    std::vector<double> times;
    for (const auto &r : rows) {
        if (r.text.rfind("@", 0) == 0) {
            const double time = std::stod(Field(r.text, 0).substr(1));
            times.push_back(time);
            EXPECT_EQ(Field(r.text, 3), (time > 0.2995) ? "2.0000" : "0.0000") << r.text;
            if ((prev.rfind("@", 0) != 0) && (prev.rfind("#", 0) != 0)) {
                EXPECT_NEAR(time, std::stod(Field(prev, 0)), 1e-6);
                EXPECT_NEAR(std::stod(Field(r.text, 1)), std::stod(Field(prev, 7)), 0.00056);
                EXPECT_NEAR(std::stod(Field(r.text, 2)), std::stod(Field(prev, 5)), 0.0051);
            }
        }
        prev = r.text;
    }
    ASSERT_EQ(times.size(), 361U);
    for (size_t k = 0; k < times.size(); ++k) {
        const double expected =
            (k < 350U) ? 0.05 + (0.001 * static_cast<double>(k)) : 0.40 + (0.01 * static_cast<double>(k - 350U));
        EXPECT_NEAR(times[k], expected, 1e-6) << k;
    }
}

}  // namespace
