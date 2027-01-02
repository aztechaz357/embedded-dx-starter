/**
 * @file test_sim_debug.cpp
 * @brief 設定値の指令（sim_debug）と制御ソフト・模擬モータのコンポーネント統合テスト（IT-SDBG-01〜06）
 *
 * @par テスト対象
 * app_main/sim_debug.h の sim_debug_execute から、Application 層と HAL 層の模擬インバータまで。
 *
 * @par 共通の前提条件
 * 本物の Application 層に模擬モータ（20 Ω、0.5 H）と仮想 PMSM を DI でつなぐ（sim_inv と同じ構成）。返事は一時ファイルに書かせて読む。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "inverter_io.h"
#include "sim_debug.h"

namespace {

/** @brief ベクトル制御のパラメータ（製品と同じ値） */
constexpr VecConfig kVec = {6.0f, 600.0f, 0.8f, 5.0f, 10.0f, 200.0f, 0.005f, 0.2f, 2.0f};
/** @brief 仮想 PMSM の定数（製品と同じ値） */
constexpr SimVecInverterConfig kPmsm = {0.5f, 0.005f, 0.2f, 0.005f, 0.001f, 2.0f};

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
        sim_vec_inverter_init(&pmsm_, &kPmsm);
        vhal_ = sim_vec_inverter_as_hal(&pmsm_);
        vec_inverter_io_init(&vio_, &vhal_);
        vec_app_init(&vapp_, &vio_, &cfg, &kVec);
        target_ = {SIM_CONTROL_VF, &app_, &motor_, &vapp_, &pmsm_, &kPmsm};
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
    SimVecInverter pmsm_{};  ///< 仮想 PMSM
    HalVectorInverter vhal_{};  ///< pmsm_ を使う HAL
    VecInverterIo vio_{};    ///< vhal_ を使う入出力
    VecAppContext vapp_{};   ///< ベクトル制御のソフト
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
 * - 制御方式と 7 つの設定値が 1 行ずつ出て、最後に "# end params"。負荷抵抗の最大は 50 Ω、インダクタンスの最小は 0.2 H
 */
TEST_F(SimDebugTest, ListsParameters)
{
    EXPECT_EQ(Execute("params"),
              "# param control_mode 0 0 1 - stop\n"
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
 * @test IT-SDBG-04 ベクトル制御の設定値を一覧で返し、制御ソフトと仮想 PMSM に届ける
 * @par 目的
 * 制御方式ごとに正しい一覧が出て、設定値の置き場所（ゲイン・ランプと保護・モータの定数・負荷）に値が反映されることを確認する。
 * @verifies SPEC-PARAM-001 SPEC-PARAM-008 SPEC-PARAM-010
 * @par 技法
 * 期待する文字列との一致、同値分割（置き場所ごとに 1 つ以上。モータの定数はすべて）
 * @par 手順
 * -# 制御方式をベクトル制御にして、params を実行する
 * -# 置き場所ごとに値を変え、仮想 PMSM と制御ソフトの値を読む
 * -# V/f 制御だけの設定値・範囲の外の値を指定する
 * -# 運転を始めてから、過電流しきい値を指定する
 * @par 期待値
 * - 手順 1: 制御方式と 15 の設定値と "# end params"。モータの定数の範囲は、標準の値の 1/4〜4 倍
 * - 手順 2: 指定した値になる。極対数は 2 のまま
 * - 手順 3・4: 理由を返して断る
 */
TEST_F(SimDebugTest, VectorControlParameters)
{
    target_.control = SIM_CONTROL_VECTOR;
    EXPECT_EQ(Execute("params"),
              "# param control_mode 1 0 1 - stop\n"
              "# param current_kp 6 0.5 20 V/A any\n"
              "# param current_ki 600 0 3000 V/(A·s) any\n"
              "# param speed_kp 0.8 0 5 A/Hz any\n"
              "# param speed_ki 5 0 50 A/(Hz·s) any\n"
              "# param accel_rate_hz_s 50 1 200 Hz/s any\n"
              "# param iq_max_a 10 0.5 10 A stop\n"
              "# param max_voltage_v 200 10 200 V stop\n"
              "# param oc_threshold_a 15 1 15 A stop\n"
              "# param oc_trip_count 3 1 3 回 stop\n"
              "# param load_nm 0 0 10 N·m any\n"
              "# param motor_r_ohm 0.5 0.125 2 Ω any\n"
              "# param motor_l_h 0.005 0.00125 0.02 H any\n"
              "# param motor_flux_wb 0.2 0.05 0.8 Wb any\n"
              "# param motor_inertia_kgm2 0.005 0.00125 0.02 kg·m² any\n"
              "# param motor_friction_nms 0.001 0.00025 0.004 N·m·s/rad any\n"
              "# end params\n");

    for (const char *line :
         {"current_kp 8", "accel_rate_hz_s 80", "oc_trip_count 2", "load_nm 3", "motor_r_ohm 1",
          "motor_l_h 0.01", "motor_flux_wb 0.3", "motor_inertia_kgm2 0.02",
          "motor_friction_nms 0.002"}) {
        EXPECT_EQ(Execute(std::string("set ") + line), std::string("# ok set ") + line + " 1.23\n");
    }
    EXPECT_EQ(vec_get_param(vec_app_get_controller(&vapp_), VEC_PARAM_CURRENT_KP), 8.0f);
    EXPECT_EQ(vf_get_param(vec_app_get_ramp(&vapp_), VF_PARAM_ACCEL_RATE), 80.0f);
    EXPECT_EQ(vf_get_param(vec_app_get_ramp(&vapp_), VF_PARAM_OC_TRIP_COUNT), 2.0f);
    EXPECT_EQ(sim_vec_inverter_get_load_torque(&pmsm_), 3.0f);
    const SimVecInverterConfig cfg = sim_vec_inverter_get_config(&pmsm_);
    EXPECT_EQ(cfg.r_ohm, 1.0f);
    EXPECT_EQ(cfg.l_h, 0.01f);
    EXPECT_EQ(cfg.flux_wb, 0.3f);
    EXPECT_EQ(cfg.inertia_kgm2, 0.02f);
    EXPECT_EQ(cfg.friction_nms, 0.002f);
    EXPECT_EQ(cfg.pole_pairs, 2.0f);

    const std::string before = Execute("params");
    EXPECT_NE(Execute("set v_per_hz 5").find("この名前の設定値はありません"), std::string::npos);
    EXPECT_NE(Execute("set motor_r_ohm 2.1").find("範囲は 0.125〜2 Ω です"), std::string::npos);
    EXPECT_NE(Execute("set load_nm 10.1").find("範囲は 0〜10 N·m です"), std::string::npos);
    EXPECT_NE(Execute("set speed_ki 51").find("範囲は 0〜50 A/(Hz·s) です"), std::string::npos);
    vec_app_start(&vapp_, 10.0f);
    vec_app_tick(&vapp_, 1e-4f);
    EXPECT_EQ(Execute("set oc_threshold_a 10"),
              "# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）\n");
    EXPECT_EQ(Execute("params"), before);
    EXPECT_FLOAT_EQ(app_get_param(&app_, VF_PARAM_V_PER_HZ), 4.0f);
}

/**
 * @test IT-SDBG-05 ベクトル制御の設定値が範囲の端のどの組み合わせでも、計算が発散しない
 * @par 目的
 * 受け付けた値の組み合わせで、電流が無限大や数でない値（NaN）にならないことを確認する。
 * @verifies SPEC-PARAM-010
 * @par 技法
 * 境界値の総当たり（ゲイン 4 つとモータの定数 5 つの最小・最大、512 通り）
 * @par 手順
 * -# 9 つの設定値を範囲の端にし、加減速レート 200 Hz/s で 100 Hz まで 0.3 s 運転する
 * -# 途中の 0.15 s で負荷トルク 10 N·m をかける
 * @par 期待値
 * - 設定はすべて受け付けられる
 * - 電流の大きさは、いつも有限で 30 A 以下（過電流は 15 A で見つけて止めるので、超えるのは判定の 3 回の間だけ）
 */
TEST_F(SimDebugTest, VectorControlStaysFiniteAtRangeCorners)
{
    const struct {
        const char *name;
        const char *min;
        const char *max;
    } params[] = {
        {"current_kp", "0.5", "20"},
        {"current_ki", "0", "3000"},
        {"speed_kp", "0", "5"},
        {"speed_ki", "0", "50"},
        {"motor_r_ohm", "0.125", "2"},
        {"motor_l_h", "0.00125", "0.02"},
        {"motor_flux_wb", "0.05", "0.8"},
        {"motor_inertia_kgm2", "0.00125", "0.02"},
        {"motor_friction_nms", "0.00025", "0.004"},
    };
    for (unsigned int bits = 0U; bits < 512U; ++bits) {
        SetUp();
        target_.control = SIM_CONTROL_VECTOR;
        ASSERT_EQ(Execute("set accel_rate_hz_s 200").rfind("# ok", 0), 0U);
        for (unsigned int k = 0U; k < 9U; ++k) {
            const bool high = ((bits >> k) & 1U) != 0U;
            const std::string line =
                std::string("set ") + params[k].name + " " + (high ? params[k].max : params[k].min);
            ASSERT_EQ(Execute(line).rfind("# ok", 0), 0U) << line;
        }
        vec_app_start(&vapp_, 100.0f);
        float peak = 0.0f;
        for (int i = 0; i < 3000; ++i) {
            if (i == 1500) {
                sim_vec_inverter_set_load_torque(&pmsm_, 10.0f);
            }
            vec_app_tick(&vapp_, 1e-4f);
            sim_vec_inverter_step(&pmsm_, 1e-4f);
            const float current = vec_app_get_current_a(&vapp_);
            ASSERT_TRUE(std::isfinite(current)) << "bits=" << bits << " i=" << i;
            peak = std::fmax(peak, current);
        }
        EXPECT_LE(peak, 30.0f) << "bits=" << bits;
    }
}

/**
 * @test IT-SDBG-06 制御方式は STOP のときだけ切り替わり、それぞれの設定値は残る
 * @par 目的
 * 運転中や FAULT 中に制御方式が変わらないことと、切り替えても変えた設定値が消えないことを確認する。
 * @verifies SPEC-PARAM-013
 * @par 技法
 * 状態遷移（STOP・RUN・FAULT）、同値分割（0・1・範囲の外・整数でない値・NaN）
 * @par 手順
 * -# v_per_hz を 5 にし、control_mode に 2・0.5・nan を指定する
 * -# control_mode を 1 にし、current_kp を 8 にする
 * -# ベクトル制御で運転を始め、control_mode に 0 を指定する
 * -# 止めてから control_mode を 0 にし、もう一度 1 にする
 * -# V/f 制御を FAULT にし、control_mode に 1 を指定する
 * @par 期待値
 * - 手順 1・3・5: 理由を返して断り、制御方式は変わらない
 * - 手順 2・4: 切り替わり、v_per_hz は 5、current_kp は 8 のまま
 */
TEST_F(SimDebugTest, SwitchesControlOnlyWhenStopped)
{
    Execute("set v_per_hz 5");
    EXPECT_EQ(Execute("set control_mode 2"), "# error set control_mode 範囲は 0〜1 - です: 2\n");
    EXPECT_EQ(Execute("set control_mode 0.5"),
              "# error set control_mode 整数で指定してください: 0.5\n");
    EXPECT_NE(Execute("set control_mode nan").find("範囲は"), std::string::npos);
    EXPECT_EQ(target_.control, SIM_CONTROL_VF);

    EXPECT_EQ(Execute("set control_mode 1"), "# ok set control_mode 1 1.23\n");
    EXPECT_EQ(target_.control, SIM_CONTROL_VECTOR);
    Execute("set current_kp 8");

    vec_app_start(&vapp_, 10.0f);
    vec_app_tick(&vapp_, 1e-4f);
    EXPECT_EQ(Execute("set control_mode 0"),
              "# error set control_mode STOP のときだけ変えられます（今は RUN）\n");
    EXPECT_EQ(target_.control, SIM_CONTROL_VECTOR);

    vec_app_stop(&vapp_);
    for (int i = 0; (i < 10000) && (vec_app_get_state(&vapp_) != INV_STATE_STOP); ++i) {
        vec_app_tick(&vapp_, 1e-4f);
        sim_vec_inverter_step(&pmsm_, 1e-4f);
    }
    EXPECT_EQ(Execute("set control_mode 0"), "# ok set control_mode 0 1.23\n");
    EXPECT_NE(Execute("params").find("# param v_per_hz 5 "), std::string::npos);
    EXPECT_EQ(Execute("set control_mode 1"), "# ok set control_mode 1 1.23\n");
    EXPECT_NE(Execute("params").find("# param current_kp 8 "), std::string::npos);

    Execute("set control_mode 0");
    sim_inverter_set_load_ohm(&motor_, 0.1f);
    app_start(&app_, 50.0f);
    for (int i = 0; (i < 1000) && (app_get_state(&app_) != INV_STATE_FAULT); ++i) {
        app_tick(&app_, 0.01f);
        sim_inverter_step(&motor_, 0.01f);
    }
    EXPECT_EQ(Execute("set control_mode 1"),
              "# error set control_mode STOP のときだけ変えられます（今は FAULT）\n");
    EXPECT_EQ(target_.control, SIM_CONTROL_VF);
}

}  // namespace
