/**
 * @file stm32_inverter.c
 * @brief [HAL 層] STM32G4 の TIM1・ADC による三相インバータの実装
 */
#include "stm32_inverter.h"

#include <float.h>
#include <math.h>

#include "lib_math.h"
#include "stm32_pwm_calc.h"

/** @brief ADC 電圧レギュレータの起動時間 [µs]（データシートの最大値 20 µs） */
#define ADC_REGULATOR_STARTUP_US 20U
/** @brief ADC の応答を待つ上限 [µs]（最初の計測はキャリア 1 周期後に終わる） */
#define ADC_TIMEOUT_US 1000U
/** @brief キャリア周波数の下限 [Hz] */
#define CARRIER_MIN_HZ 2000U
/** @brief タイマの周期の下限 [カウント]（デューティ比の分解能 1% を確保する） */
#define PERIOD_MIN_COUNT 100U
/** @brief ADC のサンプリング時間の設定値（47.5 クロック） */
#define ADC_SAMPLE_47_5 ((uint32_t)4U)
/** @brief ブレーキ入力のフィルタ（タイマのクロックで 8 回続けて同じ値なら受け付ける。170 MHz で約 50 ns） */
#define BREAK_FILTER_8_CLOCKS ((uint32_t)3U)

/**
 * @brief レジスタのビットを 0 にする（ほかのビットは変えない）
 * @param reg  レジスタ
 * @param mask 0 にするビット
 */
static void clear_bits(volatile uint32_t *reg, uint32_t mask)
{
    *reg &= ~mask;
}

/**
 * @brief 0 を書いたビットだけが消えるステータスレジスタで、指定したビットだけを消す
 * @param reg  ステータスレジスタ
 * @param mask 消すビット
 */
static void clear_flags(volatile uint32_t *reg, uint32_t mask)
{
    *reg = ~mask;
}

/**
 * @brief レジスタのビットが目的の値になるまで待つ
 * @param inv      実機インバータ
 * @param reg      レジスタ
 * @param mask     見るビット
 * @param expected 目的の値
 * @return 時間内に目的の値になれば true
 * @trace SPEC-HW-010
 */
static bool wait_bits(const Stm32Inverter *inv, const volatile uint32_t *reg, uint32_t mask,
                      uint32_t expected)
{
    uint32_t us;

    for (us = 0U; us < ADC_TIMEOUT_US; us++) {
        if ((*reg & mask) == expected) {
            return true;
        }
        inv->port.delay_us(1U);
    }
    return false;
}

/**
 * @brief 設定からタイマの周期（中央揃えなので、キャリア 1 周期の半分）を求める
 * @param cfg 設定
 * @return 周期 [カウント]。carrier_hz が 0 のときは 0
 * @trace SPEC-HW-003
 */
static uint32_t calc_period(const Stm32InverterConfig *cfg)
{
    return (cfg->carrier_hz == 0U) ? 0U : (cfg->timer_clock_hz / cfg->carrier_hz / 2U);
}

/**
 * @brief 設定が使える範囲にあるか確かめる（NaN は範囲外とする）
 * @param cfg 設定
 * @return 範囲内なら true
 * @trace SPEC-HW-010
 */
static bool is_valid_config(const Stm32InverterConfig *cfg)
{
    const uint32_t period = calc_period(cfg);

    return (cfg->carrier_hz >= CARRIER_MIN_HZ) && (period >= PERIOD_MIN_COUNT) &&
           (period <= 0xFFFFU) && (cfg->vdc_v > 0.0f) && (cfg->vdc_v <= FLT_MAX) &&
           (cfg->max_duty > 0.5f) && (cfg->max_duty <= 1.0f) &&
           (cfg->current_a_per_count != 0.0f) && (cfg->current_a_per_count >= -FLT_MAX) &&
           (cfg->current_a_per_count <= FLT_MAX) && (cfg->current_offset_count >= 0.0f) &&
           (cfg->current_offset_count <= 4095.0f) && (cfg->adc_channel_u >= 1U) &&
           (cfg->adc_channel_u <= 18U) && (cfg->adc_channel_v >= 1U) &&
           (cfg->adc_channel_v <= 18U) && (cfg->adc_channel_u != cfg->adc_channel_v);
}

/**
 * @brief デューティ比を、比較レジスタの値に変換する（四捨五入）
 * @param duty   デューティ比（0 以上 1 以下）
 * @param period タイマの周期 [カウント]
 * @return 比較レジスタの値 [カウント]
 * @trace SPEC-HW-002
 */
static uint32_t duty_to_count(float duty, uint32_t period)
{
    const float count = (duty * (float)period) + 0.5f;

    return (uint32_t)count;
}

/**
 * @brief 三相のデューティ比をそろえる（線間電圧 0 V）
 * @param inv 実機インバータ
 * @trace SPEC-HW-002
 */
static void write_zero_voltage(const Stm32Inverter *inv)
{
    TIM_TypeDef *tim = inv->port.tim;

    tim->CCR1 = tim->ARR / 2U;
    tim->CCR2 = tim->ARR / 2U;
    tim->CCR3 = tim->ARR / 2U;
}

/**
 * @brief タイマを中央揃えの相補 PWM に設定して動かす（出力は遮断のまま）
 * @param inv 実機インバータ
 * @param dtg デッドタイムの設定値
 * @trace SPEC-HW-003 SPEC-HW-004 SPEC-HW-006 SPEC-HW-009 SPEC-HW-015
 */
static void start_timer(const Stm32Inverter *inv, uint8_t dtg)
{
    TIM_TypeDef *tim = inv->port.tim;

    /* ブレーキ入力（BKIN 端子）が Low の間、ハードウェアが MOE を 0 にする（BKP = 0、AOE = 0） */
    tim->AF1 = TIM1_AF1_BKINE;
    /* OSSI / OSSR: 出力停止中も端子をオフのレベルに保ち、ハイインピーダンスにしない */
    tim->BDTR = TIM_BDTR_OSSI | TIM_BDTR_OSSR | TIM_BDTR_BKE |
                (BREAK_FILTER_8_CLOCKS << TIM_BDTR_BKF_Pos) | ((uint32_t)dtg << TIM_BDTR_DTG_Pos);
    tim->CR1 = TIM_CR1_ARPE | TIM_CR1_CMS_0;
    tim->CR2 = TIM_CR2_MMS_1; /* 更新イベントを TRGO に出す → ADC の変換開始 */
    tim->PSC = 0U;
    tim->ARR = calc_period(&inv->cfg);
    /* 中央揃えでは山と谷で更新が起きるので、1 回おきにしてキャリア 1 周期に 1 回とする */
    tim->RCR = 1U;
    tim->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE | TIM_CCMR1_OC2M_2 |
                 TIM_CCMR1_OC2M_1 | TIM_CCMR1_OC2PE;
    tim->CCMR2 = TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3M_1 | TIM_CCMR2_OC3PE;
    tim->CCER = TIM_CCER_CC1E | TIM_CCER_CC1NE | TIM_CCER_CC2E | TIM_CCER_CC2NE | TIM_CCER_CC3E |
                TIM_CCER_CC3NE;
    write_zero_voltage(inv);
    tim->EGR = TIM_EGR_UG; /* プリロードした値を反映する */
    tim->SR = 0U;
    tim->DIER = TIM_DIER_UIE;
    tim->CR1 |= TIM_CR1_CEN;
}

/**
 * @brief ADC を校正し、タイマに同期した二相の電流計測を始める
 * @param inv 実機インバータ
 * @return 最初の計測が終われば true。応答がなければ false
 * @trace SPEC-HW-006 SPEC-HW-010
 */
static bool start_adc(const Stm32Inverter *inv)
{
    ADC_TypeDef *adc = inv->port.adc;
    const uint32_t channels[2] = {inv->cfg.adc_channel_u, inv->cfg.adc_channel_v};
    uint32_t i;

    inv->port.adc_common->CCR = (uint32_t)3U << ADC_CCR_CKMODE_Pos; /* HCLK / 4 */

    adc->CR = 0U; /* ディープパワーダウンを解除してから、電圧レギュレータを入れる */
    adc->CR = ADC_CR_ADVREGEN;
    inv->port.delay_us(ADC_REGULATOR_STARTUP_US);

    adc->CR = ADC_CR_ADVREGEN | ADC_CR_ADCAL;
    if (!wait_bits(inv, &adc->CR, ADC_CR_ADCAL, 0U)) {
        return false;
    }
    inv->port.delay_us(1U); /* 校正の終了から ADEN までに 4 クロック以上あける */

    adc->CR = ADC_CR_ADVREGEN | ADC_CR_ADEN;
    if (!wait_bits(inv, &adc->ISR, ADC_ISR_ADRDY, ADC_ISR_ADRDY)) {
        return false;
    }

    for (i = 0U; i < 2U; i++) {
        if (channels[i] < 10U) {
            adc->SMPR1 |= ADC_SAMPLE_47_5 << (3U * channels[i]);
        } else {
            adc->SMPR2 |= ADC_SAMPLE_47_5 << (3U * (channels[i] - 10U));
        }
    }
    adc->CFGR |= ADC_CFGR_JQDIS;
    /* 変換 2 回（U → V）、TIM1_TRGO（JEXTSEL = 0）の立ち上がりで開始 */
    adc->JSQR = ((uint32_t)1U << ADC_JSQR_JL_Pos) | ADC_JSQR_JEXTEN_0 |
                (channels[0] << ADC_JSQR_JSQ1_Pos) | (channels[1] << ADC_JSQR_JSQ2_Pos);
    adc->CR = ADC_CR_ADVREGEN | ADC_CR_JADSTART;

    /* 計測前の 0 カウントを大電流と読み違えないよう、最初の計測を待つ */
    return wait_bits(inv, &adc->ISR, ADC_ISR_JEOS, ADC_ISR_JEOS);
}

/**
 * @brief HalInverter::set_pwm_voltage の実装（指令を記録し、遮断中ならゲートを有効にする）
 * @param ctx       実機インバータ（Stm32Inverter）
 * @param voltage_v 線間電圧の指令（実効値）[V]
 * @param freq_hz   出力周波数の指令 [Hz]
 * @trace SPEC-HW-002 SPEC-HW-008 SPEC-HW-011 SPEC-HW-016
 */
static void hal_set_pwm_voltage(void *ctx, float voltage_v, float freq_hz)
{
    Stm32Inverter *inv = (Stm32Inverter *)ctx;
    const float freq_max_hz = (float)inv->cfg.carrier_hz / 2.0f;

    /* 比較が偽になる NaN も、範囲外として 0 V・0 Hz にする */
    if ((voltage_v >= 0.0f) && (voltage_v <= FLT_MAX) && (freq_hz >= 0.0f) &&
        (freq_hz <= freq_max_hz)) {
        inv->voltage_v = voltage_v;
        inv->freq_hz = freq_hz;
    } else {
        inv->voltage_v = 0.0f;
        inv->freq_hz = 0.0f;
    }
    /* 運転中は MOE を書き直さない（ハードウェアが遮断した直後に、有効に戻してしまわないため）。
     * 遮断の記録が残っている間も有効にしない */
    if (!inv->gate_on && ((inv->port.tim->SR & TIM_SR_BIF) == 0U)) {
        inv->gate_on = true;
        inv->port.tim->BDTR |= TIM_BDTR_MOE;
    }
}

/**
 * @brief HalInverter::read_current_a の実装（直近のキャリア周期の計測値を返す）
 *
 * キャリア周期ごとに変換するので、前回読んだ後に 1 回も変換が終わっていなければ、故障とみなす。
 *
 * @param ctx 実機インバータ（Stm32Inverter）
 * @return 三相のうち絶対値が最大の相の電流 [A]（符号付き）。変換が止まっていれば無限大（過電流保護が働く）
 * @trace SPEC-HW-007 SPEC-HW-014
 */
static float hal_read_current_a(void *ctx)
{
    Stm32Inverter *inv = (Stm32Inverter *)ctx;
    const float offset = inv->cfg.current_offset_count;
    const float gain = inv->cfg.current_a_per_count;
    ADC_TypeDef *adc = inv->port.adc;

    if ((adc->ISR & ADC_ISR_JEOS) == 0U) {
        inv->iu_a = INFINITY;
        inv->iv_a = INFINITY;
        return INFINITY;
    }
    adc->ISR = ADC_ISR_JEOS; /* 1 を書いたビットだけが消える */
    inv->iu_a = ((float)adc->JDR1 - offset) * gain;
    inv->iv_a = ((float)adc->JDR2 - offset) * gain;
    return stm32_pwm_calc_peak_current(inv->iu_a, inv->iv_a);
}

/**
 * @brief HalInverter::gate_shutdown の実装（上下アームをすべてオフにする）
 * @param ctx 実機インバータ（Stm32Inverter）
 * @trace SPEC-HW-008
 */
static void hal_gate_shutdown(void *ctx)
{
    Stm32Inverter *inv = (Stm32Inverter *)ctx;

    clear_bits(&inv->port.tim->BDTR, TIM_BDTR_MOE); /* 何よりも先に出力を止める */
    inv->gate_on = false;
    inv->voltage_v = 0.0f;
    inv->freq_hz = 0.0f;
}

/**
 * @brief HalInverter::poll_hw_trip の実装（ブレーキ入力の記録 BIF を読んで消す）
 *
 * ブレーキ入力が Low の間は、書いても BIF は消えない。
 *
 * @param ctx 実機インバータ（Stm32Inverter）
 * @return ブレーキ入力による遮断があれば true
 * @trace SPEC-HW-016
 */
/* 引数の型は HalInverter で決まっているため const にできない */
/* cppcheck-suppress constParameterCallback */
static bool hal_poll_hw_trip(void *ctx)
{
    const Stm32Inverter *inv = (const Stm32Inverter *)ctx;
    TIM_TypeDef *tim = inv->port.tim;

    if ((tim->SR & TIM_SR_BIF) == 0U) {
        return false;
    }
    clear_flags(&tim->SR, TIM_SR_BIF);
    return true;
}

bool stm32_inverter_init(Stm32Inverter *inv, const Stm32InverterPort *port,
                         const Stm32InverterConfig *cfg)
{
    uint8_t dtg = 0U;

    inv->port = *port;
    inv->cfg = *cfg;
    inv->phase_turns = 0.0f;
    inv->iu_a = 0.0f;
    inv->iv_a = 0.0f;
    hal_gate_shutdown(inv);

    if (!is_valid_config(cfg) ||
        !stm32_pwm_calc_dead_time(cfg->timer_clock_hz, cfg->dead_time_ns, &dtg)) {
        return false;
    }
    start_timer(inv, dtg);
    if (!start_adc(inv)) {
        clear_bits(&inv->port.tim->CR1, TIM_CR1_CEN);
        return false;
    }
    return true;
}

void stm32_inverter_on_pwm_update(Stm32Inverter *inv)
{
    TIM_TypeDef *tim = inv->port.tim;
    float duty[STM32_PWM_PHASES];

    clear_flags(&tim->SR, TIM_SR_UIF);

    if (!inv->gate_on) {
        inv->phase_turns = 0.0f;
        write_zero_voltage(inv);
        return;
    }

    stm32_pwm_calc_duty(inv->voltage_v, inv->cfg.vdc_v, inv->phase_turns, inv->cfg.max_duty, duty);
    tim->CCR1 = duty_to_count(duty[0], tim->ARR);
    tim->CCR2 = duty_to_count(duty[1], tim->ARR);
    tim->CCR3 = duty_to_count(duty[2], tim->ARR);

    inv->phase_turns += inv->freq_hz / (float)inv->cfg.carrier_hz;
    if (inv->phase_turns >= 1.0f) {
        inv->phase_turns -= 1.0f;
    }
}

void stm32_inverter_measure(const Stm32Inverter *inv, Stm32Measure *measure)
{
    const TIM_TypeDef *tim = inv->port.tim;
    const float period = (float)tim->ARR;

    measure->gate_on = (tim->BDTR & TIM_BDTR_MOE) != 0U;
    measure->current_a[0] = inv->iu_a;
    measure->current_a[1] = inv->iv_a;
    measure->current_a[2] = -inv->iu_a - inv->iv_a;
    measure->duty[0] = (float)tim->CCR1 / period;
    measure->duty[1] = (float)tim->CCR2 / period;
    measure->duty[2] = (float)tim->CCR3 / period;
    /* 遮断中は、デューティ比が残っていても電圧は出ない */
    stm32_pwm_calc_phase_voltage(measure->duty, measure->gate_on ? inv->cfg.vdc_v : 0.0f,
                                 measure->voltage_v);
    measure->phase_rad = inv->phase_turns * LIB_TWO_PI;
}

HalInverter stm32_inverter_as_hal(Stm32Inverter *inv)
{
    HalInverter hal;

    hal.set_pwm_voltage = hal_set_pwm_voltage;
    hal.read_current_a = hal_read_current_a;
    hal.gate_shutdown = hal_gate_shutdown;
    hal.poll_hw_trip = hal_poll_hw_trip;
    hal.ctx = inv;
    return hal;
}
