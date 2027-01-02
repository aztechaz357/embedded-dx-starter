/**
 * @file stm32_pwm_calc.c
 * @brief [HAL 層] PWM の計算の実装
 */
#include "stm32_pwm_calc.h"

#include <math.h>

#include "lib_math.h"

/** @brief 線間電圧の実効値 → 相電圧の振幅（√2 / √3） */
#define LINE_RMS_TO_PHASE_PEAK 0.81649658f
/** @brief 1 秒あたりのナノ秒 */
#define NS_PER_S 1000000000ULL

bool stm32_pwm_calc_dead_time(uint32_t timer_clock_hz, uint32_t dead_time_ns, uint8_t *dtg)
{
    uint64_t ticks = (((uint64_t)timer_clock_hz * dead_time_ns) + NS_PER_S - 1U) / NS_PER_S;

    if ((ticks == 0U) || (ticks > 1008U)) {
        return false;
    }
    if (ticks <= 127U) {
        *dtg = (uint8_t)ticks; /* 0xxxxxxx: DTG × 1 */
    } else if (ticks <= 254U) {
        *dtg = (uint8_t)(0x80U | (((ticks + 1U) / 2U) - 64U)); /* 10xxxxxx: (64 + x) × 2 */
    } else if (ticks <= 504U) {
        *dtg = (uint8_t)(0xC0U | (((ticks + 7U) / 8U) - 32U)); /* 110xxxxx: (32 + x) × 8 */
    } else {
        *dtg = (uint8_t)(0xE0U | (((ticks + 15U) / 16U) - 32U)); /* 111xxxxx: (32 + x) × 16 */
    }
    return true;
}

/**
 * @brief デューティ比を [1 - max_duty, max_duty] に制限する
 * @param duty     デューティ比（NaN のときは下限にする）
 * @param max_duty 上限
 * @return 制限したデューティ比
 * @trace SPEC-HW-005
 */
static float clamp_duty(float duty, float max_duty)
{
    if (duty > max_duty) {
        return max_duty;
    }
    return (duty >= (1.0f - max_duty)) ? duty : (1.0f - max_duty);
}

void stm32_pwm_calc_duty(float voltage_v, float vdc_v, float phase_turns, float max_duty,
                         float duty[STM32_PWM_PHASES])
{
    const float amplitude = voltage_v * LINE_RMS_TO_PHASE_PEAK / vdc_v;
    const float u = amplitude * sinf(LIB_TWO_PI * phase_turns);
    const float v = amplitude * sinf(LIB_TWO_PI * (phase_turns - (1.0f / 3.0f)));
    const float w = -u - v;
    const float center = 0.5f - ((fmaxf(u, fmaxf(v, w)) + fminf(u, fminf(v, w))) / 2.0f);

    duty[0] = clamp_duty(center + u, max_duty);
    duty[1] = clamp_duty(center + v, max_duty);
    duty[2] = clamp_duty(center + w, max_duty);
}

void stm32_pwm_calc_phase_voltage(const float duty[STM32_PWM_PHASES], float vdc_v,
                                  float voltage_v[STM32_PWM_PHASES])
{
    const float neutral = (duty[0] + duty[1] + duty[2]) / (float)STM32_PWM_PHASES;
    int i;

    for (i = 0; i < STM32_PWM_PHASES; i++) {
        voltage_v[i] = (duty[i] - neutral) * vdc_v;
    }
}

float stm32_pwm_calc_peak_current(float iu_a, float iv_a)
{
    const float iw_a = -iu_a - iv_a;
    float peak = iu_a;

    if (fabsf(iv_a) > fabsf(peak)) {
        peak = iv_a;
    }
    if (fabsf(iw_a) > fabsf(peak)) {
        peak = iw_a;
    }
    return peak;
}
