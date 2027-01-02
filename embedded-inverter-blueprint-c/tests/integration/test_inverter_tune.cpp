/**
 * @file test_inverter_tune.cpp
 * @brief 調整用のファームウェアの指令（inverter_tune）と制御の処理のコンポーネント統合テスト（IT-TUNE-01〜05・07）
 *
 * @par テスト対象
 * firmware/inverter_tune.h から、Application 層の control_task まで。UART に送る部分は仮想評価ボードで確かめる。
 *
 * @par 共通の前提条件
 * 同じ標準パラメータの制御ソフトを 2 つ用意し、片方にファームウェアの指令、もう片方にシミュレータの指令（sim_debug・sim_watch）を使う。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "inverter_tune.h"
#include "sim_debug.h"
#include "sim_watch.h"

namespace {

constexpr float kDt = 0.01f;       ///< 制御周期 [s]
constexpr uint32_t kTick = 123U;   ///< 次に記録する行の番号（1.23 s）

/** @brief 割り込み禁止の代わり（割り込みは起きない） @return 0 */
unsigned int FakeLock()
{
    return 0U;
}
/** @brief 割り込み禁止の解除の代わり */
void FakeUnlock(unsigned int)
{
}
/** @brief カウンタの代わり @return 0 */
unsigned int FakeNow()
{
    return 0U;
}

/** @brief ファームウェアとシミュレータの制御ソフトを並べたテストフィクスチャ */
class InverterTuneTest : public ::testing::Test {
protected:
    /** @brief 標準パラメータで組み立てる */
    void SetUp() override
    {
        const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
        const ControlPort port = {FakeLock, FakeUnlock, FakeNow};
        sim_inverter_init(&motor_, 20.0f, 0.5f);
        hal_ = sim_inverter_as_hal(&motor_);
        inverter_io_init(&io_, &hal_);
        control_task_init(&task_, &port, &io_, &cfg, kDt, 1U);
        sim_inverter_init(&sim_motor_, 20.0f, 0.5f);
        sim_hal_ = sim_inverter_as_hal(&sim_motor_);
        inverter_io_init(&sim_io_, &sim_hal_);
        app_init(&sim_app_, &sim_io_, &cfg);
        target_ = {SIM_CONTROL_VF, &sim_app_, &sim_motor_, nullptr, nullptr, nullptr};
        sim_watch_init(&sim_watch_, &target_);
    }

    /** @brief 両方に 50 Hz の運転指令を出し、制御周期の処理を 1 回行う */
    void RunBoth()
    {
        control_task_start(&task_, 50.0f);
        app_start(&sim_app_, 50.0f);
        control_task_on_timer(&task_);
        app_tick(&sim_app_, kDt);
    }

    /**
     * @brief ファームウェアの指令を 1 つ実行し、UART に送る返事をつなげて返す
     * @param line 指令
     * @return 返事
     */
    std::string Execute(const std::string &line)
    {
        InverterReply reply{};
        inverter_tune_execute(line.c_str(), &task_, kTick, &reply);
        kind_ = reply.kind;
        if (reply.kind == INVERTER_REPLY_WATCH) {
            watch_ = reply.watch;
        }
        if ((reply.kind != INVERTER_REPLY_PARAMS) && (reply.kind != INVERTER_REPLY_VARS)) {
            return std::string(reply.reason) + "\n";
        }
        std::string text;
        char buffer[INVERTER_LINE_SIZE];
        for (size_t i = 0; inverter_tune_list_line(reply.kind, &task_, i, buffer, sizeof buffer);
             ++i) {
            text += buffer;
        }
        return text;
    }

    /** @brief 一時ファイルに書かせた文字列を返す @param write 書く処理 @return 書かれた文字列 */
    static std::string Capture(const std::function<void(FILE *)> &write)
    {
        FILE *fp = std::tmpfile();
        if (fp == nullptr) {
            ADD_FAILURE() << "tmpfile";
            return "";
        }
        write(fp);
        std::rewind(fp);
        std::string text;
        for (int c = std::fgetc(fp); c != EOF; c = std::fgetc(fp)) {
            text += static_cast<char>(c);
        }
        std::fclose(fp);
        return text;
    }

    /** @brief シミュレータの指令を 1 つ実行する @param line 指令 @return 返事 */
    std::string Simulate(const std::string &line)
    {
        return Capture([&](FILE *fp) {
            if (!sim_watch_execute(line.c_str(), &sim_watch_, fp)) {
                sim_debug_execute(line.c_str(), &target_, 1.23, fp);
            }
        });
    }

    SimInverter motor_{};       ///< ファームウェアの側の模擬モータ
    HalInverter hal_{};         ///< motor_ を使う HAL
    InverterIo io_{};           ///< hal_ を使う入出力
    ControlTask task_{};        ///< ファームウェアの制御周期の処理
    SimInverter sim_motor_{};   ///< シミュレータの側の模擬モータ
    HalInverter sim_hal_{};     ///< sim_motor_ を使う HAL
    InverterIo sim_io_{};       ///< sim_hal_ を使う入出力
    AppContext sim_app_{};      ///< シミュレータの制御ソフト
    SimTarget target_{};        ///< シミュレータの指令を反映する先
    SimWatch sim_watch_{};      ///< シミュレータで選んだ変数
    InverterWatch watch_{};     ///< ファームウェアで選んだ変数
    InverterReplyKind kind_{};  ///< 最後の返事の種類
};

/**
 * @test IT-TUNE-01 設定値と変数の一覧を返す
 * @par 目的
 * 波形表示ツールが、シミュレータと同じように一覧を読めることを確認する。
 * @verifies SPEC-FW-012 SPEC-FW-014
 * @par 技法
 * 期待する文字列との一致
 * @par 手順
 * -# params と vars を実行する
 * @par 期待値
 * - 設定値 5 つと "# end params"、変数 19 と "# max 4" と "# end vars"。モータの定数はない
 */
TEST_F(InverterTuneTest, ListsParametersAndVariables)
{
    EXPECT_EQ(Execute("params"),
              "# param v_per_hz 4 0.5 8 V/Hz any\n"
              "# param accel_rate_hz_s 50 1 200 Hz/s any\n"
              "# param max_voltage_v 200 10 200 V stop\n"
              "# param oc_threshold_a 15 1 15 A stop\n"
              "# param oc_trip_count 3 1 3 回 stop\n"
              "# end params\n");
    EXPECT_EQ(Execute("vars"),
              "# var freq_hz Hz analog\n"
              "# var voltage_v V analog\n"
              "# var current_a A analog\n"
              "# var target_hz Hz variable\n"
              "# var run_cmd - digital\n"
              "# var oc_count 回 variable\n"
              "# var gate_on - digital\n"
              "# var state - variable\n"
              "# var fault - digital\n"
              "# var iu_a A analog\n"
              "# var iv_a A analog\n"
              "# var iw_a A analog\n"
              "# var vu_v V analog\n"
              "# var vv_v V analog\n"
              "# var vw_v V analog\n"
              "# var duty_u % variable\n"
              "# var duty_v % variable\n"
              "# var duty_w % variable\n"
              "# var phase_rad rad variable\n"
              "# max 4\n# end vars\n");
}

/**
 * @test IT-TUNE-02 set の返事が、シミュレータと同じ文になる
 * @par 目的
 * 受け付ける値と断る理由が、シミュレータとファームウェアで違わないことを確認する。
 * @verifies SPEC-FW-012 SPEC-FW-013
 * @par 技法
 * 比較（同じ制御ソフトを使うシミュレータの返事を正解とする）× 境界値分析
 * @par 手順
 * -# STOP で、範囲の端・その外・小数・数でない値・知らない名前・値の数の違う指令を、両方で実行する
 * -# 両方を RUN にして、いつでも変えられる値と、STOP だけの値を変える
 * @par 期待値
 * - 手順 1・2: 返事が 1 文字も違わず、5 つの設定値も同じ
 */
TEST_F(InverterTuneTest, SetRepliesLikeSimulator)
{
    const std::string commands[] = {
        "set v_per_hz 0.5",         "set v_per_hz 8",          "set v_per_hz 8.001",
        "set v_per_hz 3.3",         "set v_per_hz 1.234567",   "set v_per_hz 0.9999999",
        "set v_per_hz nan",         "set v_per_hz inf",        "set v_per_hz",
        "set v_per_hz 3 4",         "set v_per_hz abc",        "set v_per_hz 3x",
        "set accel_rate_hz_s 200",  "set accel_rate_hz_s 0.9", "set accel_rate_hz_s 123.4567",
        "set max_voltage_v 10",     "set max_voltage_v 200",   "set max_voltage_v 200.1",
        "set max_voltage_v 99.999999", "set oc_threshold_a 15", "set oc_threshold_a 15.1",
        "set oc_threshold_a 0.99",  "set oc_threshold_a 12.5", "set oc_trip_count 2",
        "set oc_trip_count 1.5",    "set oc_trip_count 0",     "set oc_trip_count 4",
        "set  oc_trip_count\t3",    "set unknown 1",           "set",
        "params 1",                 "vars 1",
    };
    for (const std::string &c : commands) {
        EXPECT_EQ(Execute(c), Simulate(c)) << c;
    }
    RunBoth();
    for (const std::string c : {"set accel_rate_hz_s 75", "set v_per_hz 5", "set oc_threshold_a 10",
                                "set oc_trip_count 2", "set max_voltage_v 100"}) {
        EXPECT_EQ(Execute(c), Simulate(c)) << c;
    }
    for (const VfParam id : {VF_PARAM_V_PER_HZ, VF_PARAM_ACCEL_RATE, VF_PARAM_MAX_VOLTAGE,
                             VF_PARAM_OC_THRESHOLD, VF_PARAM_OC_TRIP_COUNT}) {
        EXPECT_FLOAT_EQ(control_task_get_param(&task_, id), app_get_param(&sim_app_, id));
    }
}

/**
 * @test IT-TUNE-03 保護の値は、STOP のときだけ、安全な側にだけ変わる
 * @par 目的
 * 断ったときに値が変わらず、下げたしきい値で FAULT になることを確認する。
 * @verifies SPEC-FW-013
 * @par 技法
 * 状態遷移（STOP・RUN）
 * @par 手順
 * -# STOP で、しきい値を 16 A、次に 2 A にする
 * -# 50 Hz で運転して RUN にし、しきい値を 15 A に戻す指令を出す
 * -# FAULT になるまで、100 周期を上限に続ける
 * @par 期待値
 * - 手順 1: 16 A は断り、2 A は受け付ける
 * - 手順 2: 断り、しきい値は 2 A のまま
 * - 手順 3: FAULT になる。そのときの電流は 2 A を超え、標準の 15 A より小さい
 */
TEST_F(InverterTuneTest, ProtectionOnlyGetsStricter)
{
    EXPECT_EQ(Execute("set oc_threshold_a 16"),
              "# error set oc_threshold_a 範囲は 1〜15 A です: 16\n");
    EXPECT_EQ(Execute("set oc_threshold_a 2"), "# ok set oc_threshold_a 2 1.23\n");
    RunBoth();
    EXPECT_EQ(Execute("set oc_threshold_a 15"),
              "# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）\n");
    EXPECT_FLOAT_EQ(control_task_get_param(&task_, VF_PARAM_OC_THRESHOLD), 2.0f);
    for (int i = 0; (i < 100) && (control_task_get_status(&task_).state == INV_STATE_RUN); ++i) {
        control_task_on_timer(&task_);
        sim_inverter_step(&motor_, kDt);
    }
    const ControlStatus s = control_task_get_status(&task_);
    EXPECT_EQ(s.state, INV_STATE_FAULT);
    EXPECT_GT(s.current_a, 2.0f);
    EXPECT_LT(s.current_a, 15.0f);
}

/**
 * @test IT-TUNE-04 変数を 4 個まで選び、断ったときは前の選択を残す
 * @par 目的
 * 名前の間違い・重複・多すぎる指定を断り、選んだ順に値を送ることを確認する。
 * @verifies SPEC-FW-014
 * @par 技法
 * 境界値分析（4 個・5 個）× エラー推測
 * @par 手順
 * -# 両方を RUN にして、変数を 4 個選び、値の行を作る
 * -# 5 個・知らない名前・重複・名前なし・空白で区切った名前を指定する
 * -# watch off、period 10・1・値なしを実行する
 * @par 期待値
 * - 手順 1: 返事と値の行が、シミュレータと 1 文字も違わない
 * - 手順 2: 理由を返し、選択は変わらない（5 個と間隔のほかは、シミュレータと同じ文）
 * - 手順 3: 選択が空になる。間隔は 10 だけ受け付ける
 */
TEST_F(InverterTuneTest, SelectsUpToFourVariables)
{
    RunBoth();
    const std::string four = "watch oc_count,freq_hz,target_hz,voltage_v";
    EXPECT_EQ(Execute(four), Simulate(four));
    ASSERT_EQ(watch_.count, 4U);
    const InverterSignals s = {control_task_get_status(&task_), {}};
    char row[INVERTER_LINE_SIZE];
    inverter_tune_row(&watch_, kTick, &s, row, sizeof row);
    EXPECT_EQ(std::string(row),
              Capture([&](FILE *fp) { sim_watch_print(&sim_watch_, 1.23, fp); }));
    EXPECT_EQ(std::string(row), "@1.23,0.0000,0.5000,50.0000,2.0000\n");

    EXPECT_EQ(Execute("watch freq_hz,voltage_v,current_a,target_hz,run_cmd"),
              "# error watch 一度に選べるのは 4 個までです\n");
    for (const std::string c : {"watch unknown", "watch freq_hz,freq_hz", "watch", "watch ,",
                                "watch freq_hz voltage_v", "watch freq_hz,"}) {
        EXPECT_EQ(Execute(c), Simulate(c)) << c;
        EXPECT_EQ(kind_, INVERTER_REPLY_TEXT) << c;
    }
    EXPECT_EQ(watch_.count, 4U);

    EXPECT_EQ(Execute("watch off"), "# ok watch off\n");
    EXPECT_EQ(watch_.count, 0U);
    EXPECT_EQ(Execute("period 10"), "# ok period 10\n");
    EXPECT_EQ(Execute("period 1"), "# error period 選べる間隔は 10 [ms] だけです: 1\n");
    EXPECT_EQ(Execute("period"), "# error period 選べる間隔は 10 [ms] だけです: \n");
}

/**
 * @test IT-TUNE-05 どの値も数として送り、1 行の長さが UART で送れる量に収まる
 * @par 目的
 * 電流を計測できないとき（無限大）も波形表示ツールが読め、4 個の値の行が長くなりすぎないことを確認する。
 * @verifies SPEC-FW-014
 * @par 技法
 * 境界値分析（無限大・負・いちばん長い値）
 * @par 手順
 * -# 周波数 400 Hz、電圧 200 V、電流を +∞・-∞・-0.00004 A にして、値の行を作る
 * -# いちばん長い行（時刻 99999.99 s）の長さを、CSV の行（最大 48 文字）に足す
 * @par 期待値
 * - 手順 1: 電流は 999.9990、-999.9990、0.0000（符号なし）
 * - 手順 2: 10 ms に送れる 115 文字より短い
 */
TEST_F(InverterTuneTest, RowIsAlwaysNumericAndShort)
{
    InverterSignals s = {{INV_STATE_RUN, 400.0f, 200.0f, INFINITY, 400.0f, true, 3U}, {}};
    char row[INVERTER_LINE_SIZE];
    ASSERT_EQ(Execute("watch current_a"), "# ok watch current_a\n");
    inverter_tune_row(&watch_, 0U, &s, row, sizeof row);
    EXPECT_STREQ(row, "@0.00,999.9990\n");
    s.status.current_a = -INFINITY;
    inverter_tune_row(&watch_, 5U, &s, row, sizeof row);
    EXPECT_STREQ(row, "@0.05,-999.9990\n");
    s.status.current_a = -0.00004f;
    inverter_tune_row(&watch_, 5U, &s, row, sizeof row);
    EXPECT_STREQ(row, "@0.05,0.0000\n");

    s.status.current_a = -INFINITY;
    (void)Execute("watch freq_hz,voltage_v,current_a,target_hz");
    inverter_tune_row(&watch_, 9999999U, &s, row, sizeof row);
    EXPECT_STREQ(row, "@99999.99,400.0000,200.0000,-999.9990,400.0000\n");
    EXPECT_LT(std::string(row).size() + 48U, 115U);
}

/**
 * @test IT-TUNE-07 実機インバータの値と状態を、決まった単位で送る
 * @par 目的
 * 三相の順番・単位の換算・ディジタル信号の 0 と 1 を取り違えないことを確認する。
 * @verifies SPEC-FW-014
 * @par 技法
 * すべて違う値による、対応の確認。同値分割（運転中・異常停止）
 * @par 手順
 * -# 運転中の値を用意し、足した 13 の変数を 4 個ずつ選んで、値の行を作る
 * -# 電流を計測できず FAULT になったときの値で、ゲート・状態・異常停止・W 相の電流の行を作る
 * @par 期待値
 * - 手順 1: デューティ比は % に換算し、ほかはそのままの値になる
 * - 手順 2: ゲートは 0、状態は 2、異常停止は 1、電流は -999.9990
 */
TEST_F(InverterTuneTest, SendsInverterSignals)
{
    InverterSignals s = {{INV_STATE_RUN, 50.0f, 200.0f, -3.0f, 50.0f, true, 0U},
                         {true, {1.0f, 2.0f, -3.0f}, {10.5f, 20.5f, -31.0f}, {0.25f, 0.5f, 0.75f}, 3.25f}};
    const auto row = [&](const std::string &names) {
        char text[INVERTER_LINE_SIZE];
        EXPECT_EQ(Execute("watch " + names), "# ok watch " + names + "\n");
        inverter_tune_row(&watch_, 0U, &s, text, sizeof text);
        return std::string(text);
    };
    EXPECT_EQ(row("gate_on,state,fault,phase_rad"), "@0.00,1.0000,1.0000,0.0000,3.2500\n");
    EXPECT_EQ(row("iu_a,iv_a,iw_a"), "@0.00,1.0000,2.0000,-3.0000\n");
    EXPECT_EQ(row("vu_v,vv_v,vw_v"), "@0.00,10.5000,20.5000,-31.0000\n");
    EXPECT_EQ(row("duty_u,duty_v,duty_w"), "@0.00,25.0000,50.0000,75.0000\n");

    s.status.state = INV_STATE_FAULT;
    s.measure.gate_on = false;
    s.measure.current_a[2] = -INFINITY;
    EXPECT_EQ(row("gate_on,state,fault,iw_a"), "@0.00,0.0000,2.0000,1.0000,-999.9990\n");
}

} // namespace
