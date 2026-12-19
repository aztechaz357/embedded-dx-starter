/**
 * @file test_sim_watch.cpp
 * @brief 変数の指令（sim_watch）と制御ソフト・模擬モータのコンポーネント統合テスト（IT-SWCH-01〜05）
 *
 * @par テスト対象
 * app_main/sim_watch.h の sim_watch_execute・sim_watch_print から、Application 層と HAL 層の模擬インバータまで。
 *
 * @par 共通の前提条件
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）と仮想 PMSM を DI でつなぐ（sim_inv と同じ構成）。返事は一時ファイルに書かせて読む。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "inverter_io.h"
#include "sim_watch.h"

namespace {

/** @brief ベクトル制御のパラメータ（製品と同じ値） */
constexpr VecConfig kVec = {6.0f, 600.0f, 0.8f, 5.0f, 10.0f, 200.0f, 0.005f, 0.2f, 2.0f};
/** @brief 仮想 PMSM の定数（製品と同じ値） */
constexpr SimVecInverterConfig kPmsm = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};

/** @brief sim_inv と同じ構成の制御ソフトと模擬モータ */
class SimWatchTest : public ::testing::Test {
protected:
    /** @brief 標準パラメータで組み立てる */
    void SetUp() override
    {
        const VfConfig cfg = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
        sim_inverter_init(&motor_, 20.0f, 0.5f);
        hal_ = sim_inverter_as_hal(&motor_);
        inverter_io_init(&io_, &hal_);
        app_init(&app_, &io_, &cfg);
        sim_vec_inverter_init(&pmsm_, &kPmsm);
        vhal_ = sim_vec_inverter_as_hal(&pmsm_);
        vec_inverter_io_init(&vio_, &vhal_);
        vec_app_init(&vapp_, &vio_, &cfg, &kVec);
        target_ = {SIM_CONTROL_VF, &app_, &motor_, &vapp_, &pmsm_, &kPmsm};
    }

    /**
     * @brief 指令を 1 つ実行し、返事を受け取る
     * @param line 指令
     * @return 返事（vars・watch・period でなければ "(no)"）
     */
    std::string Execute(const std::string &line)
    {
        FILE *fp = std::tmpfile();
        if (fp == nullptr) {
            ADD_FAILURE() << "tmpfile";
            return "";
        }
        if (!sim_watch_execute(line.c_str(), &target_, &watch_, fp)) {
            std::fputs("(no)", fp);
        }
        return ReadAndClose(fp);
    }

    /**
     * @brief 選んだ変数の行を受け取る
     * @return 1 行（選んでいなければ空）。時刻は 1.23 s とする
     */
    std::string Print()
    {
        FILE *fp = std::tmpfile();
        if (fp == nullptr) {
            ADD_FAILURE() << "tmpfile";
            return "";
        }
        sim_watch_print(&watch_, &target_, 1.23, fp);
        return ReadAndClose(fp);
    }

    /**
     * @brief 書いた内容を始めから読み、閉じる
     * @param fp 一時ファイル
     * @return 内容
     */
    static std::string ReadAndClose(FILE *fp)
    {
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
    SimVecInverter pmsm_{};  ///< 仮想 PMSM
    HalVectorInverter vhal_{};  ///< pmsm_ を使う HAL
    VecInverterIo vio_{};    ///< vhal_ を使う入出力
    VecAppContext vapp_{};   ///< ベクトル制御のソフト
    SimTarget target_{};     ///< 変数を読む先
    SimWatch watch_{};       ///< 選んだ変数
};

/**
 * @test IT-SWCH-01 vars で変数の一覧を返す
 * @par 目的
 * 波形表示ツールが、選べる変数の名前と単位を受け取れることを確認する。
 * @verifies SPEC-PARAM-006
 * @par 技法
 * 期待する文字列との一致、同値分割（余分な語・ほかの指令）
 * @par 手順
 * -# V/f 制御で vars を実行する
 * -# vars all、params、空の行を実行する
 * @par 期待値
 * - 手順 1: 8 つの変数が 1 行ずつ出て、最後に "# end vars"
 * - 手順 2: vars all は "# error vars"、params は変数の指令ではないので何もしない
 */
TEST_F(SimWatchTest, ListsVariables)
{
    EXPECT_EQ(Execute("vars"),
              "# var freq_hz Hz\n"
              "# var voltage_v V\n"
              "# var current_a A\n"
              "# var target_hz Hz\n"
              "# var run_cmd -\n"
              "# var oc_count 回\n"
              "# var gate_on -\n"
              "# var motor_r_ohm Ω\n"
              "# end vars\n");
    EXPECT_EQ(Execute("vars all"), "# error vars この指令に値はいりません\n");
    EXPECT_EQ(Execute("params"), "(no)");
    EXPECT_EQ(Execute(""), "(no)");
}

/**
 * @test IT-SWCH-02 選んだ変数の今の値を、選んだ順に出す
 * @par 目的
 * 8 つの変数が、どれも制御ソフトと模擬モータの今の値になることを確認する。
 * @verifies SPEC-PARAM-006 SPEC-PARAM-007
 * @par 技法
 * 同値分割（運転前・運転中・過電流の判定中）、境界値分析（上限の 8 個）
 * @par 手順
 * -# 何も選ばずに出す
 * -# 8 つすべてを選んで出す
 * -# 50 Hz で運転し、1 周期進めてから出す
 * -# しきい値を 1 A に下げて運転し直し、電流が 1 A を超えた周期で出す
 * -# watch off の後に出す
 * @par 期待値
 * - 手順 1・5: 何も出ない
 * - 手順 2: 抵抗だけ 20、ほかは 0
 * - 手順 3: 周波数 0.5、電圧 2、電流 0、目標 50、運転指令 1、判定 0 回、ゲート 1、抵抗 20
 * - 手順 4: 判定が続いた回数は 1
 */
TEST_F(SimWatchTest, PrintsSelectedValuesInOrder)
{
    EXPECT_EQ(Print(), "");
    const std::string all =
        "freq_hz,voltage_v,current_a,target_hz,run_cmd,oc_count,gate_on,motor_r_ohm";
    EXPECT_EQ(Execute("watch " + all), "# ok watch " + all + "\n");
    EXPECT_EQ(Print(), "@1.23,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,0.0000,20.0000\n");

    app_start(&app_, 50.0f);
    app_tick(&app_, 0.01f);
    EXPECT_EQ(Print(), "@1.23,0.5000,2.0000,0.0000,50.0000,1.0000,0.0000,1.0000,20.0000\n");

    app_stop(&app_);
    app_tick(&app_, 0.01f);
    ASSERT_EQ(app_get_state(&app_), INV_STATE_STOP);
    ASSERT_EQ(app_set_param(&app_, VF_PARAM_OC_THRESHOLD, 1.0f), PARAM_OK);
    app_start(&app_, 50.0f);
    for (int i = 0; (i < 100) && (app_get_current_a(&app_) <= 1.0f); ++i) {
        sim_inverter_step(&motor_, 0.01f);
        app_tick(&app_, 0.01f);
    }
    EXPECT_EQ(Execute("watch oc_count,gate_on"), "# ok watch oc_count,gate_on\n");
    EXPECT_EQ(Print(), "@1.23,1.0000,1.0000\n");
    EXPECT_EQ(Execute("watch off"), "# ok watch off\n");
    EXPECT_EQ(Print(), "");
}

/**
 * @test IT-SWCH-03 受け付けない watch は、理由を返して選択を変えない
 * @par 目的
 * 誤った指定で、出ている波形が途切れたり入れ替わったりしないことを確認する。
 * @verifies SPEC-PARAM-007
 * @par 技法
 * 同値分割（断る理由ごと）
 * @par 手順
 * -# target_hz を選ぶ
 * -# 知らない名前・名前の一部・空の名前・重複・名前なし・余分な語を指定する
 * @par 期待値
 * - すべて "# error watch" と理由が返り、target_hz を出し続ける
 */
TEST_F(SimWatchTest, RejectsWithReasonAndKeepsSelection)
{
    EXPECT_EQ(Execute("watch target_hz"), "# ok watch target_hz\n");
    const struct {
        const char *line;
        const char *reason;
    } cases[] = {
        {"watch speed", "この名前の変数はありません: speed"},
        {"watch freq", "この名前の変数はありません: freq"},
        {"watch freq_hz,", "この名前の変数はありません: "},
        {"watch freq_hz,,run_cmd", "この名前の変数はありません: "},
        {"watch freq_hz,freq_hz", "同じ変数が 2 回あります: freq_hz"},
        {"watch", "コンマで区切って"},
        {"watch freq_hz run_cmd", "コンマで区切って"},
    };
    for (const auto &c : cases) {
        const std::string reply = Execute(c.line);
        EXPECT_EQ(reply.rfind("# error watch ", 0), 0U) << reply;
        EXPECT_NE(reply.find(c.reason), std::string::npos) << reply;
        EXPECT_EQ(Print(), "@1.23,0.0000\n") << c.line;
    }
}

/**
 * @test IT-SWCH-04 ベクトル制御の変数の一覧と値
 * @par 目的
 * 18 の変数が、どれもベクトル制御のソフトと仮想 PMSM の今の値になることを確認する。
 * @verifies SPEC-PARAM-009 SPEC-PARAM-011
 * @par 技法
 * 期待する文字列との一致、制御ソフトから読んだ値との比較
 * @par 手順
 * -# 制御方式をベクトル制御にして、vars を実行する
 * -# 電圧の上限を 10 V、負荷トルクを 1 N·m にし、30 Hz の運転を始めて 0.2 s 進める
 * -# 8 個ずつに分けて、18 の変数をすべて選んで出す
 * @par 期待値
 * - 手順 1: 18 の変数と、選べる間隔 10 ms・1 ms、最後に "# end vars"
 * - 手順 3: どの値も、制御ソフトと仮想 PMSM から読んだ値と同じ（誤差 1e-4 以内）。電圧は上限に収めている
 */
TEST_F(SimWatchTest, VectorControlVariables)
{
    target_.control = SIM_CONTROL_VECTOR;
    EXPECT_EQ(Execute("vars"),
              "# var freq_hz Hz\n"
              "# var voltage_v V\n"
              "# var current_a A\n"
              "# var target_hz Hz\n"
              "# var speed_hz Hz\n"
              "# var id_a A\n"
              "# var iq_a A\n"
              "# var iq_ref_a A\n"
              "# var vd_v V\n"
              "# var vq_v V\n"
              "# var id_integral_v V\n"
              "# var iq_integral_v V\n"
              "# var speed_integral_a A\n"
              "# var voltage_limited -\n"
              "# var run_cmd -\n"
              "# var oc_count 回\n"
              "# var gate_on -\n"
              "# var load_nm N·m\n"
              "# period 10\n"
              "# period 1\n"
              "# end vars\n");

    ASSERT_EQ(vec_app_set_param(&vapp_, VEC_PARAM_MAX_VOLTAGE, 10.0f), PARAM_OK);
    sim_vec_inverter_set_load_torque(&pmsm_, 1.0f);
    vec_app_start(&vapp_, 30.0f);
    for (int i = 0; i < 2000; ++i) {
        vec_app_tick(&vapp_, 1e-4f);
        sim_vec_inverter_step(&pmsm_, 1e-4f);
    }
    const VecController *vec = vec_app_get_controller(&vapp_);
    const VecDq i = vec_app_get_current_dq(&vapp_);
    const VecDq v = vec_app_get_voltage_dq(&vapp_);
    ASSERT_TRUE(vec->voltage_limited);
    const struct {
        const char *name;
        float value;
    } cases[] = {
        {"freq_hz", vec_app_get_freq_hz(&vapp_)},
        {"voltage_v", vec_app_get_voltage_v(&vapp_)},
        {"current_a", vec_app_get_current_a(&vapp_)},
        {"target_hz", 30.0f},
        {"speed_hz", vec_app_get_speed_hz(&vapp_)},
        {"id_a", i.d},
        {"iq_a", i.q},
        {"iq_ref_a", vec_app_get_current_ref_dq(&vapp_).q},
        {"vd_v", v.d},
        {"vq_v", v.q},
        {"id_integral_v", vec->id_integral_v},
        {"iq_integral_v", vec->iq_integral_v},
        {"speed_integral_a", vec->speed_integral_a},
        {"voltage_limited", 1.0f},
        {"run_cmd", 1.0f},
        {"oc_count", 0.0f},
        {"gate_on", 1.0f},
        {"load_nm", 1.0f},
    };
    for (const auto &c : cases) {
        EXPECT_EQ(Execute(std::string("watch ") + c.name), std::string("# ok watch ") + c.name + "\n");
        const std::string line = Print();
        ASSERT_EQ(line.rfind("@1.23,", 0), 0U) << line;
        EXPECT_NEAR(std::stod(line.substr(6)), c.value, 1e-4) << c.name;
    }
}

/**
 * @test IT-SWCH-05 計測の間隔を選ぶ。V/f 制御では 1 ms を断る
 * @par 目的
 * 新しい値のない間隔を選べないことと、断っても前の間隔のままになることを確認する。
 * @verifies SPEC-PARAM-011
 * @par 技法
 * デシジョンテーブル（制御方式 × 間隔）、同値分割（選べない間隔・値なし）
 * @par 手順
 * -# V/f 制御で、period 10・period 1 を実行する
 * -# ベクトル制御で、period 1、続けて period 5・period・period 10 を実行する
 * @par 期待値
 * - V/f 制御: 10 は受け付け、1 は断る。変数の行の時刻は小数点以下 2 桁
 * - ベクトル制御: 1 は受け付け、時刻は小数点以下 3 桁になる。5 と値なしは断り、3 桁のまま。10 で 2 桁に戻る
 */
TEST_F(SimWatchTest, SelectsPeriod)
{
    EXPECT_EQ(Execute("watch run_cmd"), "# ok watch run_cmd\n");
    EXPECT_EQ(Execute("period 10"), "# ok period 10\n");
    EXPECT_EQ(Execute("period 1").rfind("# error period V/f 制御は", 0), 0U);
    EXPECT_EQ(Print(), "@1.23,0.0000\n");

    target_.control = SIM_CONTROL_VECTOR;
    EXPECT_EQ(Execute("watch run_cmd"), "# ok watch run_cmd\n");
    EXPECT_EQ(Execute("period 1"), "# ok period 1\n");
    EXPECT_EQ(Print(), "@1.230,0.0000\n");
    EXPECT_EQ(Execute("period 5"), "# error period 選べる間隔は 10 か 1 [ms] です: 5\n");
    EXPECT_EQ(Execute("period").rfind("# error period 選べる間隔は", 0), 0U);
    EXPECT_EQ(Print(), "@1.230,0.0000\n");
    EXPECT_EQ(Execute("period 10"), "# ok period 10\n");
    EXPECT_EQ(Print(), "@1.23,0.0000\n");
}

}  // namespace
