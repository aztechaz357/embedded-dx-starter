/**
 * @file test_stm32_inverter.cpp
 * @brief HAL 層の実機の実装（STM32）の単体テスト（UT-STM-01〜17）
 *
 * @par テスト対象
 * stm32_pwm_calc.h の計算と、stm32_inverter.h のレジスタ操作。
 *
 * @par テストダブル
 * TIM1・ADC のレジスタを、メモリ上の構造体（ST 公式ヘッダの TIM_TypeDef / ADC_TypeDef）で置き換える。
 * ハードウェアが自分で変えるビット（ADC の校正終了・準備完了・変換終了）は、待ち関数 FakeDelay が代わりに変える。
 * レジスタに書いた値は確かめられるが、その値で実機が期待どおり動くことは確かめられない（#43 の実機テストで行う）。
 *
 * @par 共通の前提条件
 * タイマ 170 MHz、キャリア 10 kHz（周期 8500 カウント）、デッドタイム 1 µs、直流電圧 320 V、
 * デューティ比の上限 0.95、電流の換算 0.02 A/カウント、0 A で 2048 カウント、ADC チャネル 1・12
 *
 * @see docs/design/test-design.md
 */
#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <vector>

#include "app_state.h"
#include "inverter_io.h"
#include "stm32_inverter.h"
#include "stm32_pwm_calc.h"

namespace
{

TIM_TypeDef g_tim;               ///< 模擬の TIM1
ADC_TypeDef g_adc;               ///< 模擬の ADC1
ADC_Common_TypeDef g_adc_common; ///< 模擬の ADC 共通レジスタ
uint32_t g_waited_us;            ///< 待ち時間の合計 [µs]
uint32_t g_adc_stuck_bit; ///< 応答させないビット（ADCAL / ADEN / JADSTART。0 なら正常）
bool g_gate_was_on;       ///< 初期化中に一度でもゲートが有効になったか

/**
 * @brief 待ち関数の代わり。待つ間に ADC が進んだことにして、ビットを変える
 * @param us 待ち時間 [µs]
 */
void FakeDelay(uint32_t us)
{
    g_waited_us += us;
    g_gate_was_on = g_gate_was_on || (g_tim.BDTR & TIM_BDTR_MOE) != 0U;
    const uint32_t cr = g_adc.CR & ~g_adc_stuck_bit;
    if (cr & ADC_CR_ADCAL) {
        g_adc.CR = g_adc.CR & ~ADC_CR_ADCAL;
    }
    if (cr & ADC_CR_ADEN) {
        g_adc.ISR = g_adc.ISR | ADC_ISR_ADRDY;
    }
    if (cr & ADC_CR_JADSTART) {
        g_adc.ISR = g_adc.ISR | ADC_ISR_JEOS;
    }
}

/// 初期化の後の BDTR（1 µs のデッドタイム、ブレーキ入力は Low で遮断）
constexpr uint32_t kBdtrGateOff =
    TIM_BDTR_OSSI | TIM_BDTR_OSSR | TIM_BDTR_BKE | (3U << TIM_BDTR_BKF_Pos) | 0x95U;

/** @brief 実機の HALのテストフィクスチャ（レジスタをリセット値に戻してから始める） */
class Stm32Test : public ::testing::Test
{
  protected:
    /** @brief レジスタと模擬の待ちを初期状態にし、標準の設定を用意する */
    void SetUp() override
    {
        g_tim = TIM_TypeDef{};
        g_adc = ADC_TypeDef{};
        g_adc_common = ADC_Common_TypeDef{};
        g_adc.CR = ADC_CR_DEEPPWD;
        g_waited_us = 0U;
        g_adc_stuck_bit = 0U;
        g_gate_was_on = false;
        port_ = {&g_tim, &g_adc, &g_adc_common, FakeDelay};
        cfg_ = {170000000U, 10000U, 1000U, 320.0f, 0.95f, 0.02f, 2048.0f, 1U, 12U};
        SetCurrent(0.0f, 0.0f);
    }
    /**
     * @brief 実機インバータを初期化し、HAL を取り出す（失敗したらテストも失敗させる）
     */
    void Init()
    {
        ASSERT_TRUE(stm32_inverter_init(&inv_, &port_, &cfg_));
        hal_ = stm32_inverter_as_hal(&inv_);
    }
    /**
     * @brief 二相の電流を ADC の計測値として設定する
     * @param iu U 相の電流 [A]
     * @param iv V 相の電流 [A]
     */
    void SetCurrent(float iu, float iv)
    {
        g_adc.JDR1 = static_cast<uint32_t>(std::lround(2048.0f + iu / 0.02f));
        g_adc.JDR2 = static_cast<uint32_t>(std::lround(2048.0f + iv / 0.02f));
    }
    /**
     * @brief ゲートが有効か（MOE ビット）
     * @return 有効なら true
     */
    static bool GateOn()
    {
        return (g_tim.BDTR & TIM_BDTR_MOE) != 0U;
    }
    /**
     * @brief 更新割り込みの処理を行う。実機の SR は 0 だけを書けるので、1 を書いたビットは元の値に戻す
     */
    void PwmUpdate()
    {
        const uint32_t before = g_tim.SR;
        stm32_inverter_on_pwm_update(&inv_);
        g_tim.SR = g_tim.SR & before;
    }
    /** @brief ブレーキ入力が Low になったときに、ハードウェアが行うこと（MOE = 0、BIF = 1）を起こす */
    static void HardwareBreak()
    {
        g_tim.BDTR = g_tim.BDTR & ~TIM_BDTR_MOE;
        g_tim.SR = g_tim.SR | TIM_SR_BIF;
    }
    Stm32InverterPort port_{};  ///< 模擬の周辺回路
    Stm32InverterConfig cfg_{}; ///< 標準の設定
    Stm32Inverter inv_{};       ///< テスト対象の実機インバータ
    HalInverter hal_{};         ///< テスト対象の HAL
};

/**
 * @test UT-STM-01 線間電圧の実効値と相順が指令どおりになる
 * @par 目的
 * 電圧指令（線間の実効値）が、デューティ比の差として正しい大きさ・順番で出ることを確認する。
 * @verifies SPEC-HW-002
 * @par 技法
 * 計算式との一致（1 周期を 360 等分）
 * @par 手順
 * -# 直流 300 V、指令 200 V で、位相を 1 度ずつ変えてデューティ比を計算する
 * @par 期待値
 * - U-V・V-W・W-U 間の電圧の実効値 = 200 V（誤差 0.1 V 以内）
 * - U-V 間の電圧 = 200√2 × sin(位相 + 30°)、V-W 間はその 120° 遅れ（誤差 0.1 V 以内）
 */
TEST(Stm32PwmCalc, DutyMakesCommandedLineVoltage)
{
    const double kPi = std::acos(-1.0);
    double sum_uv = 0.0;
    double sum_vw = 0.0;
    double sum_wu = 0.0;
    for (int deg = 0; deg < 360; deg++) {
        float d[3];
        stm32_pwm_calc_duty(200.0f, 300.0f, static_cast<float>(deg) / 360.0f, 1.0f, d);
        const double uv = 300.0 * (d[0] - d[1]);
        const double vw = 300.0 * (d[1] - d[2]);
        const double wu = 300.0 * (d[2] - d[0]);
        EXPECT_NEAR(uv, 200.0 * std::sqrt(2.0) * std::sin((deg + 30) * kPi / 180.0), 0.1) << deg;
        EXPECT_NEAR(vw, 200.0 * std::sqrt(2.0) * std::sin((deg - 90) * kPi / 180.0), 0.1) << deg;
        sum_uv += uv * uv;
        sum_vw += vw * vw;
        sum_wu += wu * wu;
    }
    EXPECT_NEAR(std::sqrt(sum_uv / 360.0), 200.0, 0.1);
    EXPECT_NEAR(std::sqrt(sum_vw / 360.0), 200.0, 0.1);
    EXPECT_NEAR(std::sqrt(sum_wu / 360.0), 200.0, 0.1);
}

/**
 * @test UT-STM-02 デューティ比は上限・下限を超えない
 * @par 目的
 * 直流電圧で出せない大きな電圧を指令しても、上アームの駆動電源を充電する時間が残ることを確認する。
 * @verifies SPEC-HW-005
 * @par 技法
 * 境界値分析（上限と下限に張り付く入力）
 * @par 手順
 * -# 直流 300 V、上限 0.95、指令 1000 V で、位相を 1 度ずつ変えてデューティ比を計算する
 * @par 期待値
 * - 全相が 0.05 以上 0.95 以下で、上限と下限の両方に達する
 */
TEST(Stm32PwmCalc, DutyIsLimited)
{
    float lowest = 1.0f;
    float highest = 0.0f;
    for (int deg = 0; deg < 360; deg++) {
        float d[3];
        stm32_pwm_calc_duty(1000.0f, 300.0f, static_cast<float>(deg) / 360.0f, 0.95f, d);
        for (float x : d) {
            lowest = std::fmin(lowest, x);
            highest = std::fmax(highest, x);
        }
    }
    EXPECT_FLOAT_EQ(lowest, 0.05f);
    EXPECT_FLOAT_EQ(highest, 0.95f);
}

/**
 * @test UT-STM-03 デッドタイムは指定より短くならない
 * @par 目的
 * DTG の刻みが変わる境界を含む全範囲で、上下アームの短絡につながる「短すぎるデッドタイム」にならないことを確認する。
 * @verifies SPEC-HW-004
 * @par 技法
 * 全数テスト（1〜1008 クロック）・境界値分析（0 / 1 / 1008 / 1009 クロック）
 * @pre タイマ 1 GHz（1 ns = 1 クロック）。期待値は、リファレンスマニュアルの DTG の式で逆算する
 * @par 手順
 * -# 1〜1008 ns を DTG に変換し、クロック数に戻す
 * -# 0 ns と 1009 ns を変換する
 * -# 170 MHz で 1000 ns を変換する
 * @par 期待値
 * - 手順 1: 戻した値は指定以上で、差は 16 クロック未満
 * - 手順 2: false
 * - 手順 3: 170 クロック（DTG = 0x95）
 */
TEST(Stm32PwmCalc, DeadTimeIsNeverShorterThanRequested)
{
    uint8_t dtg = 0U;
    for (uint32_t ns = 1U; ns <= 1008U; ns++) {
        ASSERT_TRUE(stm32_pwm_calc_dead_time(1000000000U, ns, &dtg)) << ns;
        uint32_t ticks = 0U;
        if (dtg < 0x80U) {
            ticks = dtg;
        } else if (dtg < 0xC0U) {
            ticks = (64U + (dtg & 0x3FU)) * 2U;
        } else if (dtg < 0xE0U) {
            ticks = (32U + (dtg & 0x1FU)) * 8U;
        } else {
            ticks = (32U + (dtg & 0x1FU)) * 16U;
        }
        EXPECT_GE(ticks, ns);
        EXPECT_LT(ticks, ns + 16U);
    }
    EXPECT_FALSE(stm32_pwm_calc_dead_time(1000000000U, 0U, &dtg));
    EXPECT_FALSE(stm32_pwm_calc_dead_time(1000000000U, 1009U, &dtg));
    ASSERT_TRUE(stm32_pwm_calc_dead_time(170000000U, 1000U, &dtg));
    EXPECT_EQ(dtg, 0x95U);
}

/**
 * @test UT-STM-04 どの瞬間に測っても、電流の計測値は振幅の 86.6% 以上になる
 * @par 目的
 * 交流の 0 A の瞬間に当たって過電流を見落とさないことを確認する。
 * @verifies SPEC-HW-007
 * @par 技法
 * 計算式との一致（1 周期を 360 等分）
 * @par 手順
 * -# 振幅 10 A の三相電流の U・V 相を、位相を 1 度ずつ変えて渡す
 * @par 期待値
 * - 絶対値が 8.66 A 以上 10 A 以下（誤差 0.001 A 以内）
 * - 三相のうち絶対値が最大の相の値と、符号も含めて一致する
 */
TEST(Stm32PwmCalc, PeakCurrentCoversAllPhases)
{
    const double kPi = std::acos(-1.0);
    for (int deg = 0; deg < 360; deg++) {
        const double rad = deg * kPi / 180.0;
        const double i[3] = {10.0 * std::sin(rad), 10.0 * std::sin(rad - 2.0 * kPi / 3.0),
                             10.0 * std::sin(rad + 2.0 * kPi / 3.0)};
        const float peak =
            stm32_pwm_calc_peak_current(static_cast<float>(i[0]), static_cast<float>(i[1]));
        double largest = 0.0;
        double nearest = 1e9;
        for (double x : i) {
            largest = std::fmax(largest, std::fabs(x));
            nearest = std::fmin(nearest, std::fabs(x - peak));
        }
        EXPECT_NEAR(std::fabs(peak), largest, 0.001) << deg;
        EXPECT_LT(nearest, 0.001) << deg;
        EXPECT_GE(std::fabs(peak), 8.66f - 0.001f) << deg;
    }
}

/**
 * @test UT-STM-05 初期化でタイマが中央揃えの相補 PWM になる
 * @par 目的
 * キャリア周波数・デッドタイム・相補出力・更新の間隔が、設定どおりのレジスタ値になることを確認する。
 * @verifies SPEC-HW-003 SPEC-HW-004 SPEC-HW-015
 * @par 技法
 * レジスタ値の確認
 * @par 期待値
 * - ARR = 170 MHz ÷ 10 kHz ÷ 2 = 8500、PSC = 0、中央揃え、カウンタ動作中
 * - RCR = 1（山と谷のうち 1 回おき = キャリア 1 周期に 1 回更新）、更新割り込みが有効
 * - CH1〜3 と CH1N〜3N の 6 出力が有効で、PWM モード 1・プリロードあり
 * - DTG = 0x95（1 µs）、OSSI・OSSR = 1（停止中も端子をオフのレベルに保つ）
 * - ブレーキ入力（BKIN 端子）が有効で、Low で遮断し、自動では復帰しない（BKP = 0、AOE = 0）
 */
TEST_F(Stm32Test, InitConfiguresComplementaryPwm)
{
    Init();
    EXPECT_EQ(g_tim.ARR, 8500U);
    EXPECT_EQ(g_tim.PSC, 0U);
    EXPECT_EQ(g_tim.CR1 & TIM_CR1_CMS, TIM_CR1_CMS_0);
    EXPECT_NE(g_tim.CR1 & TIM_CR1_CEN, 0U);
    EXPECT_EQ(g_tim.RCR, 1U);
    EXPECT_EQ(g_tim.DIER, TIM_DIER_UIE);
    EXPECT_EQ(g_tim.CCER, 0x555U);
    EXPECT_EQ(g_tim.CCMR1, 0x6868U);
    EXPECT_EQ(g_tim.CCMR2, 0x0068U);
    EXPECT_EQ(g_tim.AF1, TIM1_AF1_BKINE);
    EXPECT_EQ(g_tim.BDTR, kBdtrGateOff);
}

/**
 * @test UT-STM-06 ADC が PWM に同期して U・V 相を測る設定になる
 * @par 目的
 * 電流の計測がキャリアに同期し、正しい順番・チャネルで行われることを確認する。
 * @verifies SPEC-HW-006
 * @par 技法
 * レジスタ値の確認
 * @par 期待値
 * - TIM1 は更新イベントを TRGO に出す
 * - インジェクト変換は 2 回、TIM1_TRGO の立ち上がりで開始し、1 番目がチャネル 1、2 番目がチャネル 12
 * - 両チャネルのサンプリング時間が設定され、変換を受け付けている
 * - 電圧レギュレータの起動を 20 µs 以上待っている
 */
TEST_F(Stm32Test, InitStartsSynchronizedCurrentSampling)
{
    Init();
    EXPECT_EQ(g_tim.CR2 & TIM_CR2_MMS, TIM_CR2_MMS_1);
    EXPECT_EQ((g_adc.JSQR & ADC_JSQR_JL) >> ADC_JSQR_JL_Pos, 1U);
    EXPECT_EQ(g_adc.JSQR & ADC_JSQR_JEXTSEL, 0U);
    EXPECT_EQ(g_adc.JSQR & ADC_JSQR_JEXTEN, ADC_JSQR_JEXTEN_0);
    EXPECT_EQ((g_adc.JSQR & ADC_JSQR_JSQ1) >> ADC_JSQR_JSQ1_Pos, 1U);
    EXPECT_EQ((g_adc.JSQR & ADC_JSQR_JSQ2) >> ADC_JSQR_JSQ2_Pos, 12U);
    EXPECT_EQ((g_adc.SMPR1 & ADC_SMPR1_SMP1) >> ADC_SMPR1_SMP1_Pos, 4U);
    EXPECT_EQ((g_adc.SMPR2 & ADC_SMPR2_SMP12) >> ADC_SMPR2_SMP12_Pos, 4U);
    EXPECT_EQ(g_adc.CR, ADC_CR_ADVREGEN | ADC_CR_JADSTART);
    EXPECT_EQ((g_adc_common.CCR & ADC_CCR_CKMODE) >> ADC_CCR_CKMODE_Pos, 3U);
    EXPECT_GE(g_waited_us, 20U);
}

/**
 * @test UT-STM-07 最初の電圧指令まではゲートが遮断されている
 * @par 目的
 * 電源投入から運転指令までの間に、モータへ通電しないことを確認する。
 * @verifies SPEC-HW-009
 * @par 技法
 * 初期状態の確認
 * @par 手順
 * -# 初期化し、更新割り込みの処理を 1 回行う
 * -# 電圧指令を出す
 * @par 期待値
 * - 初期化の途中も含めて手順 1 ではゲートが遮断され、三相のデューティ比は等しい
 * - 手順 2 でゲートが有効になる
 */
TEST_F(Stm32Test, GateStaysOffUntilFirstCommand)
{
    Init();
    PwmUpdate();
    EXPECT_FALSE(g_gate_was_on);
    EXPECT_FALSE(GateOn());
    EXPECT_EQ(g_tim.CCR1, g_tim.ARR / 2U);
    EXPECT_EQ(g_tim.CCR2, g_tim.CCR1);
    EXPECT_EQ(g_tim.CCR3, g_tim.CCR1);
    hal_.set_pwm_voltage(hal_.ctx, 10.0f, 1.0f);
    EXPECT_TRUE(GateOn());
}

/**
 * @test UT-STM-08 指令した周波数で位相が進み、デューティ比がレジスタに出る
 * @par 目的
 * 更新割り込みごとに位相が進み、出力周波数が指令と一致することを確認する。
 * @verifies SPEC-HW-002 SPEC-HW-003
 * @par 技法
 * 計算式との一致
 * @par 手順
 * -# 200 V・50 Hz を指令し、0.1 秒分（1000 回）更新割り込みの処理を行う
 * @par 期待値
 * - U-V 間の電圧が負から正に変わる回数が 5 回（50 Hz × 0.1 s）
 * - U-V 間の電圧の最大が 200√2 V（誤差 0.5 V 以内）
 * - 割り込みの要因（UIF）が消されている
 */
TEST_F(Stm32Test, PwmUpdateAdvancesPhase)
{
    Init();
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    int rising = 0;
    double previous = 1.0;
    double highest = 0.0;
    for (int i = 0; i < 1000; i++) {
        g_tim.SR = TIM_SR_UIF;
        PwmUpdate();
        EXPECT_EQ(g_tim.SR & TIM_SR_UIF, 0U);
        const double uv =
            320.0 * (static_cast<double>(g_tim.CCR1) - static_cast<double>(g_tim.CCR2)) / 8500.0;
        rising += (previous < 0.0 && uv >= 0.0) ? 1 : 0;
        highest = std::fmax(highest, uv);
        previous = uv;
    }
    EXPECT_EQ(rising, 5);
    EXPECT_NEAR(highest, 200.0 * std::sqrt(2.0), 0.5);
}

/**
 * @test UT-STM-09 ゲート遮断はその場で効き、次の指令まで続く
 * @par 目的
 * 遮断の指示から出力停止までに、割り込みや次の制御周期を待たないことを確認する。
 * @verifies SPEC-HW-008
 * @par 技法
 * 状態遷移テスト（有効 → 遮断 → 有効）
 * @par 手順
 * -# 200 V・50 Hz で 100 回更新してから、ゲートを遮断する
 * -# 更新割り込みの処理を行う
 * -# もう一度 200 V・50 Hz を指令し、更新割り込みの処理を行う
 * @par 期待値
 * - 手順 1 の直後に MOE = 0 になり、デッドタイムと OSSI・OSSR の設定は残る
 * - 手順 2 の後も遮断のままで、三相のデューティ比が等しくなる
 * - 手順 3 でゲートが有効になり、位相 0 から出力を始める
 */
TEST_F(Stm32Test, GateShutdownIsImmediateAndHeld)
{
    Init();
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    PwmUpdate();
    const uint32_t ccr1_at_zero = g_tim.CCR1;
    const uint32_t ccr2_at_zero = g_tim.CCR2;
    for (int i = 0; i < 100; i++) {
        PwmUpdate();
    }
    ASSERT_NE(g_tim.CCR2, ccr2_at_zero);

    hal_.gate_shutdown(hal_.ctx);
    EXPECT_FALSE(GateOn());
    EXPECT_EQ(g_tim.BDTR, kBdtrGateOff);

    PwmUpdate();
    EXPECT_FALSE(GateOn());
    EXPECT_EQ(g_tim.CCR1, g_tim.CCR2);
    EXPECT_EQ(g_tim.CCR1, g_tim.CCR3);

    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    PwmUpdate();
    EXPECT_TRUE(GateOn());
    EXPECT_EQ(g_tim.CCR1, ccr1_at_zero);
    EXPECT_EQ(g_tim.CCR2, ccr2_at_zero);
}

/**
 * @test UT-STM-10 ADC の値を電流に換算する
 * @par 目的
 * オフセットと係数、符号が正しく、計算で求める W 相も対象になることを確認する。
 * @verifies SPEC-HW-007
 * @par 技法
 * 同値分割（最大の相が U / V / W、0 A）
 * @par 手順
 * -# (U, V) = (0, 0)、(12, -6)、(3, -14)、(8, 8) A にあたる ADC 値を設定し、電流を読む
 * @par 期待値
 * - 0、12、-14、-16 A（誤差 0.001 A 以内）
 */
TEST_F(Stm32Test, ReadCurrentConvertsAdcCounts)
{
    Init();
    const float cases[4][3] = {
        {0.0f, 0.0f, 0.0f}, {12.0f, -6.0f, 12.0f}, {3.0f, -14.0f, -14.0f}, {8.0f, 8.0f, -16.0f}};
    for (const auto &c : cases) {
        SetCurrent(c[0], c[1]);
        EXPECT_NEAR(hal_.read_current_a(hal_.ctx), c[2], 0.001f);
    }
}

/**
 * @test UT-STM-11 設定が範囲外なら初期化に失敗し、ゲートは遮断のまま
 * @par 目的
 * 誤った設定のまま運転を始めないことを確認する。
 * @verifies SPEC-HW-010
 * @par 技法
 * 同値分割（項目ごとに範囲外の値を 1 つずつ）
 * @pre 直前までゲートが有効だった状態（MOE = 1）から始める
 * @par 手順
 * -# 標準の設定から 1 項目だけを範囲外の値に変えて初期化する
 * @par 期待値
 * - すべて false を返し、ゲートは遮断、カウンタは停止のまま
 */
TEST_F(Stm32Test, InitRejectsInvalidConfig)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const Stm32InverterConfig ok = cfg_;
    std::vector<Stm32InverterConfig> bad(23, ok);
    bad[0].timer_clock_hz = 0U;
    bad[1].carrier_hz = 0U;
    bad[2].carrier_hz = 1999U;
    bad[3].carrier_hz = 1000000U; // 周期 85 カウント: 分解能が足りない
    bad[4].timer_clock_hz = 400000000U;
    bad[4].carrier_hz = 2000U; // 周期 100000 カウント: 16 ビットに入らない
    bad[5].dead_time_ns = 0U;
    bad[6].dead_time_ns = 10000U;
    bad[7].vdc_v = 0.0f;
    bad[8].vdc_v = nan;
    bad[9].vdc_v = inf;
    bad[10].max_duty = 0.5f;
    bad[11].max_duty = 1.01f;
    bad[12].current_a_per_count = 0.0f;
    bad[13].current_a_per_count = nan;
    bad[14].current_offset_count = -1.0f;
    bad[15].current_offset_count = 4096.0f;
    bad[16].adc_channel_u = 0U;
    bad[17].adc_channel_v = 19U;
    bad[18].adc_channel_v = ok.adc_channel_u;
    bad[19].adc_channel_u = 19U;
    bad[20].adc_channel_v = 0U;
    bad[21].current_a_per_count = inf;
    bad[22].current_a_per_count = -inf;
    for (size_t i = 0; i < bad.size(); i++) {
        g_tim.BDTR = TIM_BDTR_MOE;
        EXPECT_FALSE(stm32_inverter_init(&inv_, &port_, &bad[i])) << i;
        EXPECT_FALSE(GateOn()) << i;
        EXPECT_EQ(g_tim.CR1 & TIM_CR1_CEN, 0U) << i;
    }
}

/**
 * @test UT-STM-12 ADC が応答しなければ初期化に失敗し、ゲートは遮断のまま
 * @par 目的
 * 電流を測れないまま運転を始めないこと、応答を待ち続けて止まらないことを確認する。
 * @verifies SPEC-HW-010
 * @par 技法
 * エラー推測（校正・準備・変換のそれぞれで応答しない）
 * @par 手順
 * -# 校正（ADCAL）・有効化（ADEN）・変換（JADSTART）のどれか 1 つに応答しない ADC で初期化する
 * @par 期待値
 * - どれも false を返し、ゲートは遮断、カウンタは停止する
 * - 待ち時間の合計は 1.1 ms 以内
 */
TEST_F(Stm32Test, InitFailsWhenAdcDoesNotRespond)
{
    for (uint32_t stuck : {ADC_CR_ADCAL, ADC_CR_ADEN, ADC_CR_JADSTART}) {
        SetUp();
        g_adc_stuck_bit = stuck;
        EXPECT_FALSE(stm32_inverter_init(&inv_, &port_, &cfg_)) << stuck;
        EXPECT_FALSE(g_gate_was_on) << stuck;
        EXPECT_FALSE(GateOn()) << stuck;
        EXPECT_EQ(g_tim.CR1 & TIM_CR1_CEN, 0U) << stuck;
        EXPECT_LE(g_waited_us, 1100U) << stuck;
    }
}

/**
 * @test UT-STM-13 異常な指令では 0 V になる
 * @par 目的
 * 計算の誤りで NaN などが来ても、意図しない電圧を出さないことを確認する。
 * @verifies SPEC-HW-011
 * @par 技法
 * 同値分割・境界値分析（周波数の上限 = キャリアの半分）
 * @par 手順
 * -# 200 V・50 Hz で 30 回更新してから、異常な電圧または周波数を指令して 1 回更新する
 * -# 200 V・5000 Hz（上限ちょうど）を指令して 1 回更新する
 * @par 期待値
 * - 手順 1: 三相のデューティ比が等しい（線間電圧 0 V）
 * - 手順 2: 三相のデューティ比が異なる（指令として受け付ける）
 */
TEST_F(Stm32Test, InvalidCommandOutputsZeroVoltage)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const float bad[7][2] = {{nan, 50.0f},  {-1.0f, 50.0f},  {inf, 50.0f},     {200.0f, nan},
                             {200.0f, inf}, {200.0f, -1.0f}, {200.0f, 5001.0f}};
    Init();
    for (const auto &b : bad) {
        hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
        for (int i = 0; i < 30; i++) {
            PwmUpdate();
        }
        ASSERT_NE(g_tim.CCR1, g_tim.CCR2);
        hal_.set_pwm_voltage(hal_.ctx, b[0], b[1]);
        PwmUpdate();
        EXPECT_EQ(g_tim.CCR1, g_tim.CCR2) << b[0] << " V, " << b[1] << " Hz";
        EXPECT_EQ(g_tim.CCR1, g_tim.CCR3) << b[0] << " V, " << b[1] << " Hz";
    }
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 5000.0f);
    PwmUpdate();
    EXPECT_NE(g_tim.CCR1, g_tim.CCR2);
}

/**
 * @test UT-STM-14 Application 層と組み合わせて、運転・過電流トリップ・遮断ができる
 * @par 目的
 * Application 層を変えずに実機の HAL を差し込め、過電流のときに PWM の出力段が止まることを確認する。
 * @verifies SPEC-HW-001 SPEC-HW-008
 * @par 技法
 * 結合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 手順
 * -# app_start(50 Hz) の後、app_tick を 10 回行う
 * -# 電流を U = 16 A（しきい値 15 A）にして app_tick を OC_TRIP_COUNT（3）回行う
 * @par 期待値
 * - 手順 1: RUN になり、ゲートが有効
 * - 手順 2: FAULT になり、ゲートが遮断
 */
TEST_F(Stm32Test, WorksWithAppLayer)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
    SetCurrent(16.0f, -8.0f);
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_FALSE(GateOn());
}

/**
 * @test UT-STM-15 ハードウェアが遮断した後は、電圧を指令してもゲートを有効にしない
 * @par 目的
 * 運転中の電圧指令が、ハードウェアの遮断を打ち消してしまわないことを確認する。
 * @verifies SPEC-HW-016
 * @par 技法
 * 状態遷移テスト（ブレーキ入力によるビットの変化は模擬する）
 * @par 手順
 * -# 200 V・50 Hz で運転中に、ハードウェアの遮断を起こす
 * -# 電圧指令を続けて 2 回出す
 * -# ゲート遮断を指示し、記録が残ったまま電圧を指令する
 * -# 記録を 2 回読んでから、ゲート遮断の指示と電圧指令を出す
 * @par 期待値
 * - 手順 2・3: ゲートは遮断のまま
 * - 手順 4: 記録は 1 回目が true、2 回目が false で、電圧指令でゲートが有効になる
 */
TEST_F(Stm32Test, CommandDoesNotOverrideHardwareBreak)
{
    Init();
    EXPECT_FALSE(hal_.poll_hw_trip(hal_.ctx));
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    ASSERT_TRUE(GateOn());
    HardwareBreak();
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    EXPECT_FALSE(GateOn());

    hal_.gate_shutdown(hal_.ctx);
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    EXPECT_FALSE(GateOn());

    EXPECT_TRUE(hal_.poll_hw_trip(hal_.ctx));
    EXPECT_EQ(g_tim.SR,
              ~static_cast<uint32_t>(TIM_SR_BIF)); /* BIF のほかは 1 を書く（UIF を消さない） */
    EXPECT_FALSE(hal_.poll_hw_trip(hal_.ctx));
    hal_.gate_shutdown(hal_.ctx);
    hal_.set_pwm_voltage(hal_.ctx, 200.0f, 50.0f);
    EXPECT_TRUE(GateOn());
}

/**
 * @test UT-STM-16 Application 層と組み合わせて、ハードウェアの遮断から FAULT・復帰までできる
 * @par 目的
 * 電流の計測値が正常でも、ハードウェアの遮断を次の制御周期で FAULT にし、リセットすれば運転できることを確認する。
 * @verifies SPEC-HW-016 SPEC-PROT-009
 * @par 技法
 * 結合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 手順
 * -# 50 Hz の運転中（電流 0 A）に、ハードウェアの遮断を起こして app_tick を 1 回行う
 * -# 異常リセットと運転指令を出して app_tick を 1 回行う
 * @par 期待値
 * - 手順 1: FAULT になり、ゲートが遮断
 * - 手順 2: RUN になり、ゲートが有効
 */
TEST_F(Stm32Test, HardwareBreakCausesFaultAndCanRecover)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    ASSERT_TRUE(GateOn());
    HardwareBreak();
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_FALSE(GateOn());

    app_reset_fault(&app);
    app_start(&app, 50.0f);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
}

/**
 * @test UT-STM-17 運転中に AD 変換が止まったら、Application 層が FAULT で止まる
 * @par 目的
 * 変換が止まったときに最後の電流値を使い続けず、過電流保護で停止し、直れば運転できることを確認する。
 * @verifies SPEC-HW-014
 * @par 技法
 * 故障の注入・結合テスト（Application 層 ＋ 実機の HAL ＋ 模擬レジスタ）
 * @par 前提条件
 * ISR の JEOS は、変換が終わると 1 になり、1 を書くと消える。メモリでは消えないので、止まったことはテストが 0 にして表す
 * @par 手順
 * -# 50 Hz の運転中に、JEOS と ADRDY を 1 にして app_tick を 1 回行う
 * -# JEOS を 0 にして（電流の値は 0 A のまま）、app_tick を OC_TRIP_COUNT（3）回行う
 * -# JEOS を 1 に戻し、異常リセットと運転指令を出して app_tick を 1 回行う
 * @par 期待値
 * - 手順 1: RUN のまま。ISR には JEOS だけを書く（ほかのフラグを消さない）
 * - 手順 2: 電流が無限大で FAULT になり、ゲートが遮断
 * - 手順 3: RUN になり、ゲートが有効
 */
TEST_F(Stm32Test, StoppedAdcCausesFaultAndCanRecover)
{
    Init();
    const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f};
    AppContext app;
    InverterIo io;
    inverter_io_init(&io, &hal_);
    app_init(&app, &io, &vf);
    app_start(&app, 50.0f);
    for (int i = 0; i < 10; i++) {
        app_tick(&app, 0.01f);
    }
    g_adc.ISR = ADC_ISR_JEOS | ADC_ISR_ADRDY;
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_EQ(g_adc.ISR, ADC_ISR_JEOS);

    g_adc.ISR = 0U;
    for (unsigned int k = 0U; k < OC_TRIP_COUNT; ++k) {
        app_tick(&app, 0.01f);
    }
    EXPECT_EQ(app_get_state(&app), INV_STATE_FAULT);
    EXPECT_TRUE(std::isinf(app_get_current_a(&app)));
    EXPECT_FALSE(GateOn());

    g_adc.ISR = ADC_ISR_JEOS;
    app_reset_fault(&app);
    app_start(&app, 50.0f);
    app_tick(&app, 0.01f);
    EXPECT_EQ(app_get_state(&app), INV_STATE_RUN);
    EXPECT_TRUE(GateOn());
}

} // namespace
