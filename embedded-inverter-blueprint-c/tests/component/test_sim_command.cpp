/**
 * @file test_sim_command.cpp
 * @brief sim_inv への指令（sim_command）のコンポーネントテスト（UT-SCMD-01〜03・05〜07・09・11。UT-SCMD-08 は Rust 版だけ）
 *
 * @par テスト対象
 * app_main/sim_command.h の sim_command_parse / sim_script_load / sim_script_next。
 * 指令の反映（sim_command_apply）は integration/test_sim_command_apply.cpp で確かめる。
 *
 * @par 共通の前提条件
 * 制御周期は 10 ms（SIM_DT_S）
 *
 * @par テスト技法
 * 同値分割（5 種類の指令 / 空行 / 形式違い）と境界値（周波数・抵抗の範囲、行の長さ）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "sim_command.h"
#include "sim_options.h"

namespace {

/**
 * @brief 1 行を解析する（理由も受け取る）
 * @param line 行
 * @param[out] cmd 指令
 * @param[out] why 形式が違う理由
 * @return 解析結果
 */
SimCmdParseResult Parse(const char *line, SimCommand *cmd, std::string *why = nullptr)
{
    char err[160];
    const SimCmdParseResult r = sim_command_parse(line, cmd, err, sizeof err);
    if (why != nullptr) {
        *why = err;
    }
    return r;
}

/**
 * @brief 文字列を一時ファイルに書いて、指令ファイルとして読む
 * @param text ファイルの中身
 * @param[out] script 読んだ指令の列
 * @param[out] why 失敗の理由
 * @return sim_script_load の結果
 */
bool LoadScript(const std::string &text, SimScript *script, std::string *why)
{
    char err[200] = "";
    FILE *fp = std::tmpfile();
    if (fp == nullptr) {
        ADD_FAILURE() << "tmpfile";
        return false;
    }
    std::fputs(text.c_str(), fp);
    std::rewind(fp);
    const bool ok = sim_script_load(fp, SIM_DT_S, script, err, sizeof err);
    std::fclose(fp);
    *why = err;
    return ok;
}

/**
 * @test UT-SCMD-01 5 種類の指令を読める
 * @par 目的
 * 運転・停止・異常リセット・負荷抵抗・終了の指令を、表示ツールが送る形式で読めることを確認する。
 * @verifies SPEC-SIM-007 SPEC-SIM-008
 * @par 技法
 * 同値分割（指令の種類ごとに 1 つ）
 * @par 手順
 * -# "run 50"、"stop"、"reset"、"load 5"、"quit" を解析する
 * -# 前後の空白と CR 付きの "  run 12.5\r\n" を解析する
 * @par 期待値
 * - すべて SIM_CMD_PARSE_OK で、種類と値が合う（値のない指令は 0）
 * - 手順 2 は run、12.5 Hz
 */
TEST(SimCommandTest, ParsesAllCommands)
{
    SimCommand c{};
    ASSERT_EQ(Parse("run 50", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_RUN);
    EXPECT_DOUBLE_EQ(c.value, 50.0);
    ASSERT_EQ(Parse("stop", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_STOP);
    EXPECT_DOUBLE_EQ(c.value, 0.0);
    ASSERT_EQ(Parse("reset", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_RESET);
    ASSERT_EQ(Parse("load 5", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_LOAD);
    EXPECT_DOUBLE_EQ(c.value, 5.0);
    ASSERT_EQ(Parse("quit", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_QUIT);
    ASSERT_EQ(Parse("  run 12.5\r\n", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_RUN);
    EXPECT_DOUBLE_EQ(c.value, 12.5);
}

/**
 * @test UT-SCMD-02 空の行は指令なしとして読み飛ばす
 * @par 目的
 * 改行だけの行で警告を出さないことを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * 同値分割（空の行）
 * @par 手順
 * -# ""、"\n"、"  \t\r\n" を解析する
 * @par 期待値
 * - すべて SIM_CMD_PARSE_EMPTY
 */
TEST(SimCommandTest, EmptyLinesAreSkipped)
{
    SimCommand c{};
    EXPECT_EQ(Parse("", &c), SIM_CMD_PARSE_EMPTY);
    EXPECT_EQ(Parse("\n", &c), SIM_CMD_PARSE_EMPTY);
    EXPECT_EQ(Parse("  \t\r\n", &c), SIM_CMD_PARSE_EMPTY);
}

/**
 * @test UT-SCMD-03 形式の違う指令は理由を付けて拒否する
 * @par 目的
 * 誤った指令で制御ソフトの状態を変えず、理由を標準エラーに出せることを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * 同値分割（不明な指令・値の不足・余分な値・数でない値）と境界値（周波数 0 / 400 / 400.1 Hz、
 * 抵抗 0.09 / 0.1 / 1000 / 1000.5 Ω、行の長さ 127 / 128 byte）
 * @par 手順
 * -# 形式の違う行と範囲の外の値を解析する
 * -# 範囲の端の値を解析する
 * @par 期待値
 * - 手順 1: すべて SIM_CMD_PARSE_ERROR。不明な指令の理由に指令名を含む
 * - 手順 2: run 400、load 0.1、load 1000、127 byte の行（空白で埋めた "stop"）は SIM_CMD_PARSE_OK
 */
TEST(SimCommandTest, RejectsMalformedCommands)
{
    SimCommand c{};
    std::string why;
    ASSERT_EQ(Parse("jump 3", &c, &why), SIM_CMD_PARSE_ERROR);
    EXPECT_NE(why.find("jump"), std::string::npos);
    for (const char *bad : {"run", "run fast", "run 50 60", "run 1e999", "run 0", "run -5",
                            "run 400.1", "load", "load 0.09", "load 1000.5", "stop now",
                            "RUN 50"}) {
        EXPECT_EQ(Parse(bad, &c), SIM_CMD_PARSE_ERROR) << bad;
    }
    EXPECT_EQ(Parse("run 400", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(Parse("load 0.1", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(Parse("load 1000", &c), SIM_CMD_PARSE_OK);
    const std::string ok127 = "stop" + std::string(123, ' ');
    const std::string ng128 = "stop" + std::string(124, ' ');
    EXPECT_EQ(Parse(ok127.c_str(), &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(Parse(ng128.c_str(), &c), SIM_CMD_PARSE_ERROR);
}

/**
 * @test UT-SCMD-05 時刻付きの指令ファイルを周期の順に取り出す
 * @par 目的
 * 指令ファイルの各指令が、時刻 ÷ 制御周期の番号の周期に、書いた順で反映されることを確認する。
 * @verifies SPEC-SIM-008
 * @par 技法
 * 同値分割（コメント・空行・同じ時刻の指令）
 * @par 手順
 * -# "# コメント"、空行、"0.10 run 50"、"1.5 load 5"、"1.50 stop"、"  2 quit" を読む
 * -# 周期 9・10・11・150（2 回）・150・200 で sim_script_next を呼ぶ
 * @par 期待値
 * - 読めて、指令は 4 つ
 * - 周期 9 はなし、10 は run 50、11 はなし
 * - 周期 150 は load 5、stop の順に返し、3 回目はなし
 * - 周期 200 は quit
 */
TEST(SimCommandTest, ScriptYieldsCommandsByStep)
{
    SimScript s{};
    std::string why;
    ASSERT_TRUE(LoadScript("# scenario\n\n0.10 run 50\n1.5 load 5\n1.50 stop\n  2 quit\n", &s,
                           &why))
        << why;
    ASSERT_EQ(s.count, 4U);
    EXPECT_EQ(sim_script_next(&s, 9), nullptr);
    const SimCommand *c = sim_script_next(&s, 10);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->kind, SIM_CMD_RUN);
    EXPECT_DOUBLE_EQ(c->value, 50.0);
    EXPECT_EQ(sim_script_next(&s, 11), nullptr);
    c = sim_script_next(&s, 150);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->kind, SIM_CMD_LOAD);
    c = sim_script_next(&s, 150);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->kind, SIM_CMD_STOP);
    EXPECT_EQ(sim_script_next(&s, 150), nullptr);
    c = sim_script_next(&s, 200);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->kind, SIM_CMD_QUIT);
    sim_script_free(&s);
    EXPECT_EQ(s.items, nullptr);
}

/**
 * @test UT-SCMD-06 誤った指令ファイルは行の番号を付けて拒否する
 * @par 目的
 * 指令ファイルの誤りを、どの行か分かる形で知らせることを確認する。
 * @verifies SPEC-SIM-008
 * @par 技法
 * 同値分割（時刻なし・負の時刻・指令なし・形式の違う指令・長すぎる行・時刻が戻る）
 * @par 手順
 * -# 誤りを 1 つ含むファイルをそれぞれ読む
 * @par 期待値
 * - すべて false
 * - 時刻が戻るファイル（2 行目）の理由は "2 行目" で始まる
 */
TEST(SimCommandTest, ScriptRejectsInvalidLines)
{
    SimScript s{};
    std::string why;
    for (const char *bad : {"run 50\n", "-1 run 50\n", "0.5\n", "0.5 jump\n", "0.5x run 5\n"}) {
        EXPECT_FALSE(LoadScript(bad, &s, &why)) << bad;
    }
    EXPECT_FALSE(LoadScript("0.5 run 10" + std::string(200, ' ') + "\n", &s, &why)) << "長すぎる行";
    ASSERT_FALSE(LoadScript("0.5 run 10\n0.2 stop\n", &s, &why));
    EXPECT_EQ(why.rfind("2 行目", 0), 0U) << why;
}

/**
 * @test UT-SCMD-07 空の指令ファイルは指令なしになる
 * @par 目的
 * コメントだけのファイルでも読めて、シナリオなしで動かせることを確認する。
 * @verifies SPEC-SIM-008
 * @par 技法
 * 境界値（指令 0 個）
 * @par 手順
 * -# "# nothing\n" を読み、周期 0 で sim_script_next を呼ぶ
 * @par 期待値
 * - 読めて、指令は 0 個、取り出せる指令はない
 */
TEST(SimCommandTest, EmptyScriptHasNoCommands)
{
    SimScript s{};
    std::string why;
    ASSERT_TRUE(LoadScript("# nothing\n", &s, &why)) << why;
    EXPECT_EQ(s.count, 0U);
    EXPECT_EQ(sim_script_next(&s, 0), nullptr);
    sim_script_free(&s);
}

/**
 * @test UT-SCMD-09 torque で負荷トルクを指定し、範囲の外と値なしは拒否する
 * @par 目的
 * ベクトル制御の仮想 PMSM に負荷をかける指令を読めることと、範囲の境界を確認する。
 * @verifies SPEC-VEC-023
 * @par 技法
 * 境界値分析（0 N·m・10 N·m・その外）と同値分割（値なし・数でない値・値が 2 つ）
 * @par 手順
 * -# "torque 1.5"、"torque 0"、"torque 10" を解析する
 * -# "torque -0.1"、"torque 10.1"、"torque"、"torque abc"、"torque 1 2" を解析する
 * @par 期待値
 * - 手順 1: SIM_CMD_PARSE_OK、種類 SIM_CMD_TORQUE、値 1.5・0・10
 * - 手順 2: SIM_CMD_PARSE_ERROR。範囲の外は理由に "0〜10 N·m"、ほかは "torque には" を含む
 */
TEST(SimCommandTest, ParsesTorqueWithinRange)
{
    SimCommand c{};
    ASSERT_EQ(Parse("torque 1.5", &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.kind, SIM_CMD_TORQUE);
    EXPECT_DOUBLE_EQ(c.value, 1.5);
    ASSERT_EQ(Parse("torque 0", &c), SIM_CMD_PARSE_OK);
    EXPECT_DOUBLE_EQ(c.value, 0.0);
    ASSERT_EQ(Parse("torque 10", &c), SIM_CMD_PARSE_OK);
    EXPECT_DOUBLE_EQ(c.value, 10.0);

    std::string why;
    for (const char *line : {"torque -0.1", "torque 10.1"}) {
        EXPECT_EQ(Parse(line, &c, &why), SIM_CMD_PARSE_ERROR) << line;
        EXPECT_NE(why.find("0〜10 N·m"), std::string::npos) << line;
    }
    for (const char *line : {"torque", "torque abc", "torque 1 2"}) {
        EXPECT_EQ(Parse(line, &c, &why), SIM_CMD_PARSE_ERROR) << line;
        EXPECT_NE(why.find("torque には"), std::string::npos) << line;
    }
}

/**
 * @test UT-SCMD-11 設定値の指令は、行をそのまま取り出す
 * @par 目的
 * 指令ファイルと標準入力のどちらからでも、設定値の指令を同じように渡せることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-006
 * @par 技法
 * 同値分割（params・set・vars・watch・ほかの指令）、境界値分析（行の長さ 127 / 128 byte、watch は 511 / 512 byte）
 * @par 手順
 * -# "params"、"set v_per_hz 5"、"vars"、"watch freq_hz,run_cmd" を解析する
 * -# "stop" を解析する
 * -# 128 byte の set、511 byte と 512 byte の watch を解析する
 * @par 期待値
 * - 手順 1: 種類は SIM_CMD_DEBUG で、text は元の行と同じ
 * - 手順 2: text は空の文字列
 * - 手順 3: 511 byte の watch だけを受け付け、text は元の行と同じ（すべての信号を 1 行で選べる）
 */
TEST(SimCommandTest, KeepsDebugCommandText)
{
    SimCommand c{};
    for (const char *line : {"params", "set v_per_hz 5", "vars", "watch freq_hz,run_cmd"}) {
        ASSERT_EQ(Parse(line, &c), SIM_CMD_PARSE_OK) << line;
        EXPECT_EQ(c.kind, SIM_CMD_DEBUG);
        EXPECT_STREQ(c.text, line);
    }
    ASSERT_EQ(Parse("stop", &c), SIM_CMD_PARSE_OK);
    EXPECT_STREQ(c.text, "");

    const std::string watch511 = "watch " + std::string(505, 'x');
    EXPECT_EQ(Parse(("set " + std::string(124, 'x')).c_str(), &c), SIM_CMD_PARSE_ERROR);
    ASSERT_EQ(Parse(watch511.c_str(), &c), SIM_CMD_PARSE_OK);
    EXPECT_EQ(c.text, watch511);
    EXPECT_EQ(Parse((watch511 + "x").c_str(), &c), SIM_CMD_PARSE_ERROR);
}

}  // namespace
