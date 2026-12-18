/**
 * @file stm32_fake_board.hpp
 * @brief 模擬レジスタで実機の HAL を動かすテストフィクスチャ（コンポーネントテストと統合テストで共用）
 *
 * @par テストダブル
 * TIM1・ADC のレジスタを、メモリ上の構造体（ST 公式ヘッダの TIM_TypeDef / ADC_TypeDef）で置き換える。
 */
#ifndef STM32_FAKE_BOARD_HPP
#define STM32_FAKE_BOARD_HPP

#include <gtest/gtest.h>

#include <cmath>

#include "stm32_inverter.h"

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

} // namespace

#endif // STM32_FAKE_BOARD_HPP
