/**
 * @file test_sim_options.cpp
 * @brief sim_inv の起動オプション解析（sim_options）のコンポーネントテスト（UT-OPT-01〜09）
 *
 * @par テスト対象
 * app_main/sim_options.h の sim_parse_options と sim_options_last_step。
 *
 * @par 共通の前提条件
 * - argv[0] はプログラム名 "sim_inv"
 * - エラーの理由は 160 byte のバッファに受け取る
 *
 * @par テスト技法
 * 同値分割（オプションなし / 実時間 / 実行時間あり / 不正）と境界値（実行時間 0）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "sim_options.h"

namespace {

/** @brief sim_parse_options を呼ぶテストフィクスチャ */
class SimOptionsTest : public ::testing::Test {
protected:
    /**
     * @brief プログラム名に続けて args を渡して解析する
     * @param args オプション（プログラム名を除く）
     * @return 解析結果
     */
    SimOptResult Parse(std::vector<const char *> args)
    {
        args.insert(args.begin(), "sim_inv");
        return sim_parse_options(static_cast<int>(args.size()), args.data(), &opt_, err_,
                                 sizeof err_);
    }

    SimOptions opt_{};  ///< 解析結果
    char err_[160]{};   ///< エラーの理由
};

/**
 * @test UT-OPT-01 オプションなしは今までどおりの一括出力（251 行）
 * @par 目的
 * オプションを付けない起動の動作と出力が変わらない（C 版・Rust 版の CSV 一致を保つ）ことを確認する。
 * @verifies SPEC-SIM-005 SPEC-SIM-006
 * @par 技法
 * 同値分割（オプションなし）
 * @par 手順
 * -# オプションなしで解析する
 * -# sim_options_last_step を呼ぶ
 * @par 期待値
 * - 結果 = SIM_OPT_OK、realtime = false、duration_s = 2.5
 * - 最後の周期 = 250（0〜2.5 s の 251 行）
 */
TEST_F(SimOptionsTest, NoOptionKeepsBatchMode)
{
    ASSERT_EQ(Parse({}), SIM_OPT_OK);
    EXPECT_FALSE(opt_.realtime);
    EXPECT_DOUBLE_EQ(opt_.duration_s, 2.5);
    EXPECT_EQ(sim_options_last_step(&opt_), 250L);
}

/**
 * @test UT-OPT-02 --realtime だけなら標準シナリオの長さで実時間出力する
 * @par 目的
 * 実時間モードの既定の実行時間が標準シナリオの長さ（2.5 s）であることを確認する。
 * @verifies SPEC-SIM-005 SPEC-SIM-006
 * @par 技法
 * 同値分割（実時間・実行時間なし）
 * @par 手順
 * -# --realtime で解析する
 * @par 期待値
 * - 結果 = SIM_OPT_OK、realtime = true
 * - 最後の周期 = 250
 */
TEST_F(SimOptionsTest, RealtimeDefaultsToStandardScenarioLength)
{
    ASSERT_EQ(Parse({"--realtime"}), SIM_OPT_OK);
    EXPECT_TRUE(opt_.realtime);
    EXPECT_EQ(sim_options_last_step(&opt_), 250L);
}

/**
 * @test UT-OPT-03 --duration は 2 つの書き方で指定でき、周期数に四捨五入される
 * @par 目的
 * 実行時間を秒で指定でき、制御周期の数に正しく換算されることを確認する。
 * @verifies SPEC-SIM-006
 * @par 技法
 * 同値分割（"--duration 値" と "--duration=値"）
 * @par 手順
 * -# --realtime --duration 0.5 で解析する
 * -# --duration=10 --realtime で解析する（順序を入れ替える）
 * @par 期待値
 * - 手順 1: duration_s = 0.5、最後の周期 = 50
 * - 手順 2: duration_s = 10、最後の周期 = 1000
 */
TEST_F(SimOptionsTest, DurationAcceptsBothForms)
{
    ASSERT_EQ(Parse({"--realtime", "--duration", "0.5"}), SIM_OPT_OK);
    EXPECT_DOUBLE_EQ(opt_.duration_s, 0.5);
    EXPECT_EQ(sim_options_last_step(&opt_), 50L);

    ASSERT_EQ(Parse({"--duration=10", "--realtime"}), SIM_OPT_OK);
    EXPECT_DOUBLE_EQ(opt_.duration_s, 10.0);
    EXPECT_EQ(sim_options_last_step(&opt_), 1000L);
}

/**
 * @test UT-OPT-04 実行時間 0 は止められるまで続ける
 * @par 目的
 * 表示ツールから長時間つなぐために、終わりのない実行を指定できることを確認する。
 * @verifies SPEC-SIM-006
 * @par 技法
 * 境界値（実行時間 0）
 * @par 手順
 * -# --realtime --duration 0 で解析する
 * @par 期待値
 * - 結果 = SIM_OPT_OK
 * - 最後の周期 = SIM_UNLIMITED_STEPS
 */
TEST_F(SimOptionsTest, ZeroDurationRunsUntilStopped)
{
    ASSERT_EQ(Parse({"--realtime", "--duration", "0"}), SIM_OPT_OK);
    EXPECT_EQ(sim_options_last_step(&opt_), SIM_UNLIMITED_STEPS);
}

/**
 * @test UT-OPT-05 --duration は --realtime（または --commands）なしでは使えない
 * @par 目的
 * オプションなしの一括出力の長さが変わらない（parity を壊さない）ように、組み合わせを制限していることを確認する。
 * @verifies SPEC-SIM-005
 * @par 技法
 * 同値分割（不正な組み合わせ）
 * @par 手順
 * -# --duration 1 で解析する
 * @par 期待値
 * - 結果 = SIM_OPT_ERROR
 * - 理由に "--realtime" を含む
 */
TEST_F(SimOptionsTest, DurationRequiresRealtime)
{
    ASSERT_EQ(Parse({"--duration", "1"}), SIM_OPT_ERROR);
    EXPECT_NE(std::string(err_).find("--realtime"), std::string::npos);
}

/**
 * @test UT-OPT-06 不正な実行時間・不明なオプションはエラーになる
 * @par 目的
 * 誤った指定で意図しない長さの実行をしないことを確認する。
 * @verifies SPEC-SIM-006
 * @par 技法
 * 同値分割（不正な値）
 * @par 手順
 * -# --duration の値を、なし・"-1"・"abc"・"1s"・"" にして解析する
 * -# --fast（不明なオプション）で解析する
 * @par 期待値
 * - すべて SIM_OPT_ERROR
 * - 不明なオプションの理由にオプション名を含む
 */
TEST_F(SimOptionsTest, RejectsInvalidValuesAndUnknownOptions)
{
    EXPECT_EQ(Parse({"--realtime", "--duration"}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--realtime", "--duration", "-1"}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--realtime", "--duration", "abc"}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--realtime", "--duration", "1s"}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--realtime", "--duration="}), SIM_OPT_ERROR);
    ASSERT_EQ(Parse({"--fast"}), SIM_OPT_ERROR);
    EXPECT_NE(std::string(err_).find("--fast"), std::string::npos);
}

/**
 * @test UT-OPT-07 --help で使い方を出す
 * @par 目的
 * 利用者がオプションを調べられることを確認する。
 * @verifies SPEC-SIM-005
 * @par 技法
 * 同値分割（ヘルプ）
 * @par 手順
 * -# --help と -h で解析する
 * -# sim_options_usage を呼ぶ
 * @par 期待値
 * - どちらも SIM_OPT_HELP
 * - 使い方に "--realtime" と "--duration" を含む
 */
TEST_F(SimOptionsTest, HelpPrintsUsage)
{
    EXPECT_EQ(Parse({"--help"}), SIM_OPT_HELP);
    EXPECT_EQ(Parse({"-h"}), SIM_OPT_HELP);
    const std::string usage = sim_options_usage();
    EXPECT_NE(usage.find("--realtime"), std::string::npos);
    EXPECT_NE(usage.find("--duration"), std::string::npos);
}

/**
 * @test UT-OPT-08 指令ファイルとシナリオなしを指定できる
 * @par 目的
 * 時刻付きの指令ファイル（--commands）と、標準シナリオなし（--manual）を選べることを確認する。
 * @verifies SPEC-SIM-007 SPEC-SIM-008
 * @par 技法
 * 同値分割（2 つの書き方 / 実時間モードとの組み合わせ）
 * @par 手順
 * -# オプションなしで解析する
 * -# --commands cmds.txt で解析する
 * -# --realtime --commands=cmds.txt で解析する
 * -# --realtime --manual で解析する
 * -# --commands cmds.txt --duration 4（実時間モードなし）で解析する
 * @par 期待値
 * - 手順 1: commands_path は NULL、manual は false
 * - 手順 2・3: SIM_OPT_OK、commands_path は "cmds.txt"
 * - 手順 4: SIM_OPT_OK、manual は true
 * - 手順 5: SIM_OPT_OK、最後の周期は 400 番（指令ファイルなら一気に計算する時間も変えられる）
 */
TEST_F(SimOptionsTest, AcceptsCommandsFileAndManual)
{
    ASSERT_EQ(Parse({}), SIM_OPT_OK);
    EXPECT_EQ(opt_.commands_path, nullptr);
    EXPECT_FALSE(opt_.manual);
    ASSERT_EQ(Parse({"--commands", "cmds.txt"}), SIM_OPT_OK);
    EXPECT_STREQ(opt_.commands_path, "cmds.txt");
    ASSERT_EQ(Parse({"--realtime", "--commands=cmds.txt"}), SIM_OPT_OK);
    EXPECT_STREQ(opt_.commands_path, "cmds.txt");
    EXPECT_TRUE(opt_.realtime);
    ASSERT_EQ(Parse({"--realtime", "--manual"}), SIM_OPT_OK);
    EXPECT_TRUE(opt_.manual);
    ASSERT_EQ(Parse({"--commands", "cmds.txt", "--duration", "4"}), SIM_OPT_OK);
    EXPECT_FALSE(opt_.realtime);
    EXPECT_EQ(sim_options_last_step(&opt_), 400L);
}

/**
 * @test UT-OPT-09 指令ファイル・シナリオなしの誤った指定はエラーになる
 * @par 目的
 * 意味のない組み合わせで起動したとき、理由を示して止まることを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * 同値分割（異常系）
 * @par 手順
 * -# --commands（ファイルなし）、--commands=（空）で解析する
 * -# --manual（--realtime なし）で解析する
 * -# --realtime --manual --commands cmds.txt で解析する
 * @par 期待値
 * - すべて SIM_OPT_ERROR
 * - 手順 3 の理由に "--manual" を含む
 */
TEST_F(SimOptionsTest, RejectsInvalidCommandsAndManual)
{
    EXPECT_EQ(Parse({"--commands"}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--commands="}), SIM_OPT_ERROR);
    EXPECT_EQ(Parse({"--manual"}), SIM_OPT_ERROR);
    ASSERT_EQ(Parse({"--realtime", "--manual", "--commands", "cmds.txt"}), SIM_OPT_ERROR);
    EXPECT_NE(std::string(err_).find("--manual"), std::string::npos);
}

/**
 * @test UT-OPT-10 --control で制御方式を選び、既定は V/f 制御
 * @par 目的
 * オプションを書かなければ今までどおり V/f 制御で動き、2 つの書き方でベクトル制御を選べることを確認する。
 * @verifies SPEC-VEC-015
 * @par 技法
 * 同値分割（なし / vf / vector / 不明な名前 / 値なし）
 * @par 手順
 * -# オプションなし、--control vf、--control vector、--control=vector で解析する
 * -# --control vector に --realtime を加えて解析する
 * -# --control dq、--control（値なし）で解析する
 * @par 期待値
 * - 手順 1: SIM_OPT_OK。制御方式は vf、vf、vector、vector
 * - 手順 2: SIM_OPT_OK。vector で実時間モード
 * - 手順 3: SIM_OPT_ERROR。理由に "--control" を含む
 */
TEST_F(SimOptionsTest, SelectsControlMode)
{
    ASSERT_EQ(Parse({}), SIM_OPT_OK);
    EXPECT_EQ(opt_.control, SIM_CONTROL_VF);
    ASSERT_EQ(Parse({"--control", "vf"}), SIM_OPT_OK);
    EXPECT_EQ(opt_.control, SIM_CONTROL_VF);
    ASSERT_EQ(Parse({"--control", "vector"}), SIM_OPT_OK);
    EXPECT_EQ(opt_.control, SIM_CONTROL_VECTOR);
    ASSERT_EQ(Parse({"--control=vector"}), SIM_OPT_OK);
    EXPECT_EQ(opt_.control, SIM_CONTROL_VECTOR);
    ASSERT_EQ(Parse({"--control", "vector", "--realtime"}), SIM_OPT_OK);
    EXPECT_EQ(opt_.control, SIM_CONTROL_VECTOR);
    EXPECT_TRUE(opt_.realtime);

    ASSERT_EQ(Parse({"--control", "dq"}), SIM_OPT_ERROR);
    EXPECT_NE(std::string(err_).find("--control"), std::string::npos);
    ASSERT_EQ(Parse({"--control"}), SIM_OPT_ERROR);
    EXPECT_NE(std::string(err_).find("--control"), std::string::npos);
}

}  // namespace
