/**
 * @file test_sim_command.cpp
 * @brief sim_inv への指令（sim_command）の単体テスト（UT-SCMD-01〜07・09・10。UT-SCMD-08 は Rust 版だけ）
 *
 * @par テスト対象
 * app_main/sim_command.h の sim_command_parse / sim_command_apply / sim_script_load / sim_script_next。
 *
 * @par 共通の前提条件
 * - 制御周期は 10 ms（SIM_DT_S）
 * - 指令の反映先は、本物の Application 層と模擬モータ（sim_motor）を DI でつないだもの
 *
 * @par テスト技法
 * 同値分割（5 種類の指令 / 空行 / 形式違い）と境界値（周波数・抵抗の範囲、行の長さ）。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "inverter_io.h"
#include "sim_command.h"
#include "sim_command_vec.h"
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
 * @test UT-SCMD-04 指令を制御ソフトとシミュレーションに反映する
 * @par 目的
 * 指令が Application 層の運転・停止・異常リセットと、模擬モータの負荷抵抗に届くことを確認する。
 * @verifies SPEC-SIM-007
 * @par 技法
 * 状態遷移（STOP → RUN → FAULT → STOP）
 * @par 前提
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（sim_inv と同じ構成）
 * @par 手順
 * -# run 50 を反映して 1 周期進める
 * -# load 1 を反映し、過電流になるまで周期を進める
 * -# reset を反映する
 * -# run 30、続けて stop を反映する
 * -# quit を反映する
 * @par 期待値
 * - 手順 1: RUN
 * - 手順 2: 模擬モータの抵抗は 1 Ω、状態は FAULT
 * - 手順 3: STOP
 * - 手順 4: 運転指令が取り消されている（run_cmd が false）
 * - 手順 5: 状態は変わらない（終了は呼び出し側で行う）
 */
TEST(SimCommandTest, AppliesCommandsToAppAndMotor)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f};
    SimInverter motor;
    sim_inverter_init(&motor, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&motor);
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);

    SimCommand c{SIM_CMD_RUN, 50.0};
    sim_command_apply(&c, &app, &motor);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);

    c = {SIM_CMD_LOAD, 1.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FLOAT_EQ(motor.motor.r_ohm, 1.0f);
    for (int k = 0; k < 300 && app_get_state(&app) != INV_STATE_FAULT; ++k) {
        sim_inverter_step(&motor, 0.01f);
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);

    c = {SIM_CMD_RESET, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_EQ(app_get_state(&app), INV_STATE_STOP);

    c = {SIM_CMD_RUN, 30.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_TRUE(app.run_cmd);
    c = {SIM_CMD_STOP, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FALSE(app.run_cmd);

    c = {SIM_CMD_QUIT, 0.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_EQ(app_get_state(&app), INV_STATE_STOP);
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
 * @test UT-SCMD-10 ベクトル制御では指令を app_vec と仮想 PMSM に反映し、load は無視する
 * @par 目的
 * 制御方式ごとに、指令が正しい相手に届くことと、そのモータにない量を変える指令を無視することを確認する。
 * @verifies SPEC-SIM-007, SPEC-VEC-023
 * @par 技法
 * 状態遷移（STOP → RUN → FAULT → STOP）と同値分割（使える指令 / 無視する指令）
 * @par 前提
 * 本物の Application 層（app_vec）に仮想 PMSM を DI でつなぐ（sim_inv --control vector と同じ構成）。
 * 比べるために、V/f 制御の Application 層と模擬モータ（20 Ω）も用意する
 * @par 手順
 * -# run 20、torque 1.5 をベクトル制御に反映して 1 周期進める
 * -# load 1 をベクトル制御に、torque 3 を V/f 制御に反映する
 * -# ハードウェア遮断の代わりに過電流を起こす電流を仮想 PMSM に入れて OC_TRIP_COUNT（3）周期進め、reset を反映する
 * -# run 30、続けて stop、quit を反映する
 * @par 期待値
 * - 手順 1: RUN、仮想 PMSM の負荷トルク 1.5 N·m
 * - 手順 2: 仮想 PMSM の負荷トルクは 1.5 N·m のまま、模擬モータの抵抗は 20 Ω のまま
 * - 手順 3: FAULT の後、STOP
 * - 手順 4: 運転指令が取り消され（run_cmd が false）、状態は STOP のまま
 */
TEST(SimCommandTest, AppliesCommandsToVectorAppAndPmsm)
{
    const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f};
    const VecConfig vcfg = {6.0f, 600.0f, 0.8f, 5.0f, 10.0f, 200.0f, 0.005f, 0.2f, 2.0f};
    const SimVecInverterConfig pcfg = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};
    SimVecInverter pmsm;
    sim_vec_inverter_init(&pmsm, &pcfg);
    const HalVectorInverter vhal = sim_vec_inverter_as_hal(&pmsm);
    VecAppContext vapp;
    VecInverterIo vio;
    vec_inverter_io_init(&vio, &vhal);
    vec_app_init(&vapp, &vio, &cfg, &vcfg);
    SimInverter motor;
    sim_inverter_init(&motor, 20.0f, 0.5f);
    const HalInverter hal = sim_inverter_as_hal(&motor);
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);

    SimCommand c{SIM_CMD_RUN, 20.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    c = {SIM_CMD_TORQUE, 1.5};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    vec_app_tick(&vapp, 1e-4f);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_RUN);
    EXPECT_FLOAT_EQ(pmsm.pmsm.load_nm, 1.5f);

    c = {SIM_CMD_LOAD, 1.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_FLOAT_EQ(pmsm.pmsm.load_nm, 1.5f);
    c = {SIM_CMD_TORQUE, 3.0};
    sim_command_apply(&c, &app, &motor);
    EXPECT_FLOAT_EQ(motor.motor.r_ohm, 20.0f);

    pmsm.pmsm.iq_a = 20.0f;
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        vec_app_tick(&vapp, 1e-4f);
    }
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_FAULT);
    c = {SIM_CMD_RESET, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_STOP);

    c = {SIM_CMD_RUN, 30.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_TRUE(vapp.run_cmd);
    c = {SIM_CMD_STOP, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_FALSE(vapp.run_cmd);
    c = {SIM_CMD_QUIT, 0.0};
    sim_command_apply_vec(&c, &vapp, &pmsm);
    EXPECT_EQ(vec_app_get_state(&vapp), INV_STATE_STOP);
}

}  // namespace
