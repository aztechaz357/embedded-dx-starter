/**
 * @file test_sim_vector.cpp
 * @brief ベクトル制御のシステムテスト（ST-07〜10）：sim_inv --control vector の CSV を確かめる
 *
 * @par テスト対象
 * ビルドした sim_inv（4 層の結合 ＋ 仮想 PMSM）を --control vector で起動したときの標準出力。
 *
 * @par 期待値
 * 行ごとの値は持たず、モータの式から求めた値（定常状態の速度・電流）と、状態遷移・保護の振る舞いで確かめる。
 * C 版と Rust 版の CSV がバイト単位で一致することは、`just parity` で別に確かめる。
 *
 * @par 共通の前提条件
 * 仮想 PMSM: R = 0.5 Ω、L = 5 mH、鎖交磁束 0.2 Wb、J = 0.005 kg·m²、B = 0.001 N·m·s/rad、極対数 2。
 * 負荷 T [N·m]・速度 f [Hz]（電気角）の定常の q 軸電流は (T + B × 2πf ÷ 2) ÷ (1.5 × 2 × 0.2)。
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

/** @brief 円周率（倍精度） */
constexpr double kPi = 3.14159265358979323846;

/** @brief ベクトル制御の CSV の 1 行 */
struct VecRow {
    double t = 0.0;      ///< 時刻 [s]
    std::string state;   ///< 状態
    double freq = 0.0;   ///< 速度の目標 [Hz]
    double volt = 0.0;   ///< 電圧ベクトルの大きさ [V]
    double cur = 0.0;    ///< 電流ベクトルの大きさ [A]
    double speed = 0.0;  ///< 速度 [Hz]
    double id = 0.0;     ///< d 軸電流 [A]
    double iq = 0.0;     ///< q 軸電流 [A]
};

/**
 * @brief 負荷 load_nm・速度 speed_hz での定常の q 軸電流 [A]
 * @param load_nm  負荷トルク [N·m]
 * @param speed_hz 速度（電気角の周波数）[Hz]
 * @return q 軸電流 [A]
 */
double SteadyIq(double load_nm, double speed_hz)
{
    const double omega_m = 2.0 * kPi * speed_hz / 2.0;
    return (load_nm + (0.001 * omega_m)) / (1.5 * 2.0 * 0.2);
}

/** @brief sim_inv --control vector を実行して CSV を読むフィクスチャ */
class SimVectorTest : public ::testing::Test {
protected:
    /**
     * @brief sim_inv を --control vector と args で実行し、ヘッダと各行を読む
     * @param args 追加のオプション
     */
    void Run(const std::string &args)
    {
        const std::string cmd = std::string("\"") + SIM_INV_PATH + "\" --control vector " + args;
        FILE *p = SIM_POPEN(cmd.c_str(), "r");
        ASSERT_NE(p, nullptr) << "cannot start: " << cmd;
        char buf[256];
        bool first = true;
        while (std::fgets(buf, sizeof buf, p) != nullptr) {
            std::string line(buf);
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
                line.pop_back();
            }
            if (first) {
                header_ = line;
                first = false;
                continue;
            }
            std::stringstream ss(line);
            std::string cell;
            std::vector<std::string> c;
            while (std::getline(ss, cell, ',')) {
                c.push_back(cell);
            }
            ASSERT_EQ(c.size(), 8U) << line;
            VecRow r;
            r.t = std::atof(c[0].c_str());
            r.state = c[1];
            r.freq = std::atof(c[2].c_str());
            r.volt = std::atof(c[3].c_str());
            r.cur = std::atof(c[4].c_str());
            r.speed = std::atof(c[5].c_str());
            r.id = std::atof(c[6].c_str());
            r.iq = std::atof(c[7].c_str());
            rows_.push_back(r);
        }
        EXPECT_EQ(SIM_PCLOSE(p), 0);
    }

    std::string header_;        ///< CSV のヘッダ
    std::vector<VecRow> rows_;  ///< CSV の各行（周期 k の行は rows_[k]）
};

/**
 * @test ST-07 ベクトル制御の標準シナリオで、速度の目標まで加速する
 * @par 目的
 * 4 層と仮想 PMSM を結合し、速度制御と電流制御で 50 Hz まで加速できることと、CSV の形を確認する。
 * @verifies SPEC-VEC-015, SPEC-VEC-017, SPEC-VEC-009, SPEC-VEC-012
 * @par 技法
 * システムテスト（ベクトル制御の標準シナリオ。0.1 s で 50 Hz 運転、1.5 s で負荷 1 N·m）
 * @par 手順
 * -# sim_inv --control vector を実行する
 * @par 期待値
 * - ヘッダは time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a で、0.00〜2.50 s の 251 行
 * - 0.09 s までは STOP で電圧 0 V、0.10 s から RUN
 * - 速度の目標は 50 Hz/s で上がり、1.10 s で 50.00 Hz
 * - 1.10 s の速度は 50 Hz の 1% 以内（加速に遅れずに追従する）
 * - すべての行で d 軸電流の絶対値は 0.005 A 以下、電流の大きさは q 軸電流の上限 10 A 以下
 */
TEST_F(SimVectorTest, StandardScenarioAccelerates)
{
    Run("");
    EXPECT_EQ(header_, "time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a");
    ASSERT_EQ(rows_.size(), 251U);
    for (size_t k = 0; k < 10U; ++k) {
        EXPECT_EQ(rows_[k].state, "STOP") << k;
        EXPECT_EQ(rows_[k].volt, 0.0) << k;
    }
    EXPECT_EQ(rows_[10].state, "RUN");
    EXPECT_NEAR(rows_[60].freq, 25.0, 0.02);
    EXPECT_EQ(rows_[110].freq, 50.0);
    EXPECT_NEAR(rows_[110].speed, 50.0, 0.5);
    for (const VecRow &r : rows_) {
        EXPECT_LE(std::fabs(r.id), 0.005) << r.t;
        EXPECT_LE(r.cur, 10.0) << r.t;
    }
}

/**
 * @test ST-08 負荷をかけると速度が一度下がり、定常の速度・電流がモータの式の値に戻る
 * @par 目的
 * 速度制御の積分で負荷の変化を打ち消し、定常の誤差が残らないことと、定常の電流・電圧がモータの式と一致することを確認する。
 * @verifies SPEC-VEC-021, SPEC-VEC-013, SPEC-VEC-020, SPEC-VEC-023
 * @par 技法
 * システムテスト（モータの式から求めた定常状態との比較）
 * @par 手順
 * -# sim_inv --control vector を実行する（1.5 s で負荷 1 N·m）
 * @par 期待値
 * - 1.5〜2.0 s の速度の最小は 49.0 Hz 未満（負荷が効いている）
 * - 2.50 s の速度 = 50 Hz（誤差 0.05 Hz 以内）
 * - 2.50 s の q 軸電流 = (1 + B × 50π) ÷ 0.6 ≒ 1.9285 A（誤差 0.002 A 以内）、d 軸電流 = 0 A（誤差 0.002 A 以内）
 * - 2.50 s の電圧 = √((ω_e L iq)² + (R iq + ω_e × 0.2)²) ≒ 63.87 V（誤差 0.05 V 以内。ω_e = 100π rad/s）
 */
TEST_F(SimVectorTest, RecoversSpeedAfterLoadStep)
{
    Run("");
    ASSERT_EQ(rows_.size(), 251U);
    double lowest = 100.0;
    for (size_t k = 150U; k <= 200U; ++k) {
        lowest = std::fmin(lowest, rows_[k].speed);
    }
    EXPECT_LT(lowest, 49.0);

    const VecRow &last = rows_[250];
    const double iq = SteadyIq(1.0, 50.0);
    const double omega_e = 2.0 * kPi * 50.0;
    const double vd = omega_e * 0.005 * iq;
    const double vq = (0.5 * iq) + (omega_e * 0.2);
    EXPECT_NEAR(last.speed, 50.0, 0.05);
    EXPECT_NEAR(last.iq, iq, 0.002);
    EXPECT_NEAR(last.id, 0.0, 0.002);
    EXPECT_NEAR(last.volt, std::sqrt((vd * vd) + (vq * vq)), 0.05);
}

/**
 * @test ST-09 停止指令で減速して STOP になり、負荷で止まった後に再び運転できる
 * @par 目的
 * ベクトル制御でも、停止と再運転の状態遷移が V/f 制御と同じであることと、ゲート遮断後に電流が 0 A になることを確認する。
 * @verifies SPEC-VEC-014, SPEC-VEC-019, SPEC-VEC-023, SPEC-CMD-006
 * @par 技法
 * システムテスト・状態遷移テスト（RUN → STOP → RUN）
 * @par 手順
 * -# sim_inv --control vector --commands scenarios/vector-torque-stop.txt --duration 4 を実行する
 *    （0.10 s run 30、1.00 s torque 2、1.60 s stop、2.50 s torque 0、2.60 s run 20、3.50 s quit）
 * @par 期待値
 * - 1.60 s の速度 = 30 Hz（誤差 0.2 Hz 以内）、q 軸電流 = 負荷 2 N·m の定常値（誤差 0.02 A 以内）
 * - 速度の目標が 0 Hz に達した 2.20 s に STOP になり、2.21 s 以降は電流 0 A・電圧 0 V
 * - 2.50 s の速度の絶対値は 0.05 Hz 以下（負荷で止まり、逆向きには回らない）
 * - 2.60 s から RUN、3.40 s の速度 = 20 Hz（誤差 0.2 Hz 以内）。quit で 3.49 s の行（350 行）で終わる
 */
TEST_F(SimVectorTest, StopsAndRestartsWithCommands)
{
    Run(std::string("--commands \"") + SIM_SCENARIO_DIR + "/vector-torque-stop.txt\" --duration 4");
    ASSERT_EQ(rows_.size(), 350U);
    EXPECT_NEAR(rows_[160].speed, 30.0, 0.2);
    EXPECT_NEAR(rows_[160].iq, SteadyIq(2.0, 30.0), 0.02);
    EXPECT_EQ(rows_[219].state, "RUN");
    EXPECT_EQ(rows_[220].state, "STOP");
    for (size_t k = 221U; k < 260U; ++k) {
        EXPECT_EQ(rows_[k].state, "STOP") << k;
        EXPECT_EQ(rows_[k].cur, 0.0) << k;
        EXPECT_EQ(rows_[k].volt, 0.0) << k;
    }
    EXPECT_LE(std::fabs(rows_[250].speed), 0.05);
    EXPECT_EQ(rows_[260].state, "RUN");
    EXPECT_NEAR(rows_[340].speed, 20.0, 0.2);
}

/**
 * @test ST-10 停止中に制御方式を切り替え、それぞれの方式で運転できる
 * @par 目的
 * 起動し直さずに V/f 制御とベクトル制御を行き来できることと、出力の形が切り替わることを確認する。
 * @verifies SPEC-PARAM-013
 * @par 技法
 * システムテスト・状態遷移テスト（V/f 制御 → ベクトル制御 → V/f 制御）
 * @par 手順
 * -# sim_inv --commands scenarios/switch-control.txt --duration 2 を実行する
 *    （0.05 s でベクトル制御、0.10 s run 20、0.30 s の切り替えは運転中、0.80 s stop、1.40 s で V/f 制御、1.50 s run 20）
 * @par 期待値
 * - ヘッダは、始め・0.05 s・1.40 s の 3 回で、列の数は 5・8・5
 * - 0.30 s・1.30 s の指令は、理由を出して断る
 * - 0.80 s の速度は 20 Hz（誤差 0.5 Hz 以内）。1.95 s は V/f 制御の 20 Hz・80 V
 * - 時刻は 0.00 s から 2.00 s まで、抜けも戻りもない
 */
TEST(SimSwitchTest, SwitchesControlWhileStopped)
{
    const std::string cmd = std::string("\"") + SIM_INV_PATH + "\" --commands \"" + SIM_SCENARIO_DIR +
                            "/switch-control.txt\" --duration 2";
    FILE *p = SIM_POPEN(cmd.c_str(), "r");
    ASSERT_NE(p, nullptr) << "cannot start: " << cmd;
    std::vector<std::string> rows;
    std::string headers;
    std::string replies;
    std::string columns;
    char buf[256];
    while (std::fgets(buf, sizeof buf, p) != nullptr) {
        const std::string line(buf);
        const auto count = std::count(line.begin(), line.end(), ',') + 1;
        if (line[0] == 't') {
            headers += std::to_string(rows.size()) + ":" + std::to_string(count) + " ";
            columns = std::to_string(count);
        } else if (line[0] == '#') {
            replies += line;
        } else if (line[0] != '@') {
            EXPECT_EQ(std::to_string(count), columns) << line;
            rows.push_back(line);
        } else {
            /* 選んだ変数の行 */
        }
    }
    EXPECT_EQ(SIM_PCLOSE(p), 0);

    EXPECT_EQ(headers, "0:5 5:8 140:5 ");
    EXPECT_NE(replies.find("# ok set control_mode 1 0.05"), std::string::npos);
    EXPECT_NE(replies.find("# error set control_mode STOP のときだけ変えられます（今は RUN）"),
              std::string::npos);
    EXPECT_NE(replies.find("# error set control_mode 整数で"), std::string::npos);
    EXPECT_NE(replies.find("# ok set control_mode 0 1.40"), std::string::npos);
    ASSERT_EQ(rows.size(), 201U);
    for (size_t k = 0; k < rows.size(); ++k) {
        EXPECT_NEAR(std::atof(rows[k].c_str()), static_cast<double>(k) * 0.01, 0.001);
    }
    double value[8] = {};
    char state[8] = {};
    ASSERT_EQ(std::sscanf(rows[80].c_str(), "%lf,%7[A-Z],%lf,%lf,%lf,%lf", &value[0], state,
                          &value[1], &value[2], &value[3], &value[4]),
              6);
    EXPECT_NEAR(value[4], 20.0, 0.5);
    EXPECT_EQ(rows[195].rfind("1.95,RUN,20.00,80.00,", 0), 0U) << rows[195];
}

}  // namespace
