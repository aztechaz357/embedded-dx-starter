/**
 * @file test_sim_debug.cpp
 * @brief 設定値の指令（sim_debug）と制御ソフト・模擬モータのコンポーネント統合テスト（IT-SDBG-01〜04）
 *
 * @par テスト対象
 * app_main/sim_debug.h の sim_debug_execute から、Application 層と HAL 層の模擬インバータまで。
 *
 * @par 共通の前提条件
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）を DI でつなぐ（sim_inv と同じ構成）。返事は一時ファイルに書かせて読む。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "inverter_io.h"
#include "sim_debug.h"

namespace {

/** @brief sim_inv と同じ構成の制御ソフトと模擬モータ */
class SimDebugTest : public ::testing::Test {
protected:
    /** @brief 標準パラメータで組み立てる */
    void SetUp() override
    {
        const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
        sim_inverter_init(&motor_, 20.0f, 0.5f);
        hal_ = sim_inverter_as_hal(&motor_);
        inverter_io_init(&io_, &hal_);
        app_init(&app_, &io_, &cfg);
        target_ = {SIM_CONTROL_VF, &app_, &motor_, &vapp_, &pmsm_};
    }

    /**
     * @brief 指令を 1 つ実行し、返事を受け取る
     * @param line 指令
     * @return 返事（複数行のこともある。時刻は 1.23 s とする）
     */
    std::string Execute(const std::string &line)
    {
        FILE *fp = std::tmpfile();
        if (fp == nullptr) {
            ADD_FAILURE() << "tmpfile";
            return "";
        }
        sim_debug_execute(line.c_str(), &target_, 1.23, fp);
        std::rewind(fp);
        std::string text;
        for (int c = std::fgetc(fp); c != EOF; c = std::fgetc(fp)) {
            text += static_cast<char>(c);
        }
        std::fclose(fp);
        return text;
    }

    SimInverter motor_{};    ///< 模擬モータ
    HalInverter hal_{};      ///< motor_ を使う HAL
    InverterIo io_{};        ///< hal_ を使う入出力
    AppContext app_{};       ///< V/f 制御のソフト
    VecAppContext vapp_{};   ///< 使わない（ベクトル制御の置き場所）
    SimVecInverter pmsm_{};  ///< 使わない（ベクトル制御の置き場所）
    SimTarget target_{};     ///< 指令を反映する先
};

/**
 * @test IT-SDBG-01 params で設定値の一覧を返す
 * @par 目的
 * 波形表示ツールが、名前・今の値・範囲・単位・変えられるときを表にできることを確認する。
 * @verifies SPEC-PARAM-001
 * @par 技法
 * 期待する文字列との一致
 * @par 手順
 * -# params を実行する
 * @par 期待値
 * - 7 つの設定値が 1 行ずつ出て、最後に "# end params"。負荷抵抗の最大は 50 Ω、インダクタンスの最小は 0.2 H
 */
TEST_F(SimDebugTest, ListsParameters)
{
    EXPECT_EQ(Execute("params"),
              "# param v_per_hz 4 0.5 8 V/Hz any\n"
              "# param accel_rate_hz_s 50 1 200 Hz/s any\n"
              "# param max_voltage_v 200 10 200 V stop\n"
              "# param oc_threshold_a 15 1 15 A stop\n"
              "# param oc_trip_count 3 1 3 回 stop\n"
              "# param motor_r_ohm 20 0.1 50 Ω any\n"
              "# param motor_l_h 0.5 0.2 5 H any\n"
              "# end params\n");
}

/**
 * @test IT-SDBG-02 set が制御ソフトと模擬モータの両方に届く
 * @par 目的
 * 設定値の置き場所（Application 層・模擬モータ）ごとに、値が反映されることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-004
 * @par 技法
 * 同値分割（置き場所ごとに 1 つ以上）
 * @par 手順
 * -# accel_rate_hz_s を 80、oc_trip_count を 2、motor_r_ohm を 10、motor_l_h を 0.7 にする
 * @par 期待値
 * - 返事は "# ok set <名前> <値> 1.23" で、制御ソフトと模擬モータの値も同じ
 */
TEST_F(SimDebugTest, SetReachesAppAndMotor)
{
    EXPECT_EQ(Execute("set accel_rate_hz_s 80"), "# ok set accel_rate_hz_s 80 1.23\n");
    EXPECT_EQ(Execute("set oc_trip_count 2"), "# ok set oc_trip_count 2 1.23\n");
    EXPECT_EQ(Execute("set motor_r_ohm 10"), "# ok set motor_r_ohm 10 1.23\n");
    EXPECT_EQ(Execute("set motor_l_h 0.7"), "# ok set motor_l_h 0.7 1.23\n");
    EXPECT_FLOAT_EQ(app_get_param(&app_, VF_PARAM_ACCEL_RATE), 80.0f);
    EXPECT_FLOAT_EQ(app_get_param(&app_, VF_PARAM_OC_TRIP_COUNT), 2.0f);
    EXPECT_FLOAT_EQ(sim_inverter_get_load_ohm(&motor_), 10.0f);
    EXPECT_FLOAT_EQ(sim_inverter_get_inductance_h(&motor_), 0.7f);
}

/**
 * @test IT-SDBG-03 受け付けない set は、理由を返して何も変えない
 * @par 目的
 * 誤った値や操作の理由が画面に出て、動作が変わらないことを確認する。
 * @verifies SPEC-PARAM-002 SPEC-PARAM-003 SPEC-PARAM-005
 * @par 技法
 * 同値分割（断る理由ごと）
 * @par 手順
 * -# 知らない名前・数でない値・範囲の外・整数でない値・値なし・余分な値・発散する組み合わせ・NaN を指定する
 * -# 運転を始め、oc_threshold_a 10 を指定する
 * -# params の後に余分な語を付ける
 * @par 期待値
 * - すべて "# error" で始まり、理由の言葉を含む。params の結果は、始めと同じ
 */
TEST_F(SimDebugTest, RejectsWithReason)
{
    const std::string before = Execute("params");
    const struct {
        const char *line;
        const char *reason;
    } cases[] = {
        {"set speed 1", "この名前の設定値はありません"},
        {"set v_per_hz fast", "数ではありません: fast"},
        {"set v_per_hz 5x", "数ではありません: 5x"},
        {"set v_per_hz 9", "範囲は 0.5〜8 V/Hz です: 9"},
        {"set oc_threshold_a 16", "範囲は 1〜15 A です: 16"},
        {"set oc_trip_count 1.5", "整数で指定してください"},
        {"set v_per_hz", "名前と値を 1 つずつ"},
        {"set v_per_hz 5 6", "名前と値を 1 つずつ"},
        {"set motor_r_ohm 51", "範囲は 0.1〜50 Ω です: 51"},
        {"set motor_l_h 0.19", "範囲は 0.2〜5 H です: 0.19"},
        {"set motor_l_h nan", "範囲は"},
        {"set accel_rate_hz_s 1e999", "範囲は"},
    };
    for (const auto &c : cases) {
        const std::string reply = Execute(c.line);
        EXPECT_EQ(reply.rfind("# error set ", 0), 0U) << reply;
        EXPECT_NE(reply.find(c.reason), std::string::npos) << reply;
    }
    app_start(&app_, 50.0f);
    app_tick(&app_, 0.01f);
    EXPECT_EQ(Execute("set oc_threshold_a 10"),
              "# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）\n");
    EXPECT_EQ(Execute("params all"), "# error params この指令に値はいりません\n");
    EXPECT_EQ(Execute("params"), before);
}

/**
 * @test IT-SDBG-04 ベクトル制御では、まだ設定値の一覧が空になる
 * @par 目的
 * ベクトル制御で、使っていない V/f 制御の設定値を変えてしまわないことを確認する。
 * @verifies SPEC-PARAM-002
 * @par 技法
 * 同値分割（制御方式）
 * @par 手順
 * -# 制御方式をベクトル制御にして、params と set v_per_hz 5 を実行する
 * @par 期待値
 * - params は "# end params" だけ、set は「この名前の設定値はありません」
 */
TEST_F(SimDebugTest, VectorControlHasNoParametersYet)
{
    target_.control = SIM_CONTROL_VECTOR;
    EXPECT_EQ(Execute("params"), "# end params\n");
    EXPECT_NE(Execute("set v_per_hz 5").find("この名前の設定値はありません"), std::string::npos);
    EXPECT_FLOAT_EQ(app_get_param(&app_, VF_PARAM_V_PER_HZ), 4.0f);
}

}  // namespace
