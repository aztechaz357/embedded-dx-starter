/**
 * @file link_check.c
 * @brief app 層と実機ドライバを Cortex-M4F 向けにリンクできることの確認（AT-03）
 *
 * ビルドの確認だけに使う。クロック・ピン・割り込みベクタを設定していないので、マイコンに書き込んでも動かない。
 */
#include "app_state.h"
#include "stm32_inverter.h"

/** @brief 待ち関数の代わり（何もしない） @param us 待ち時間 [µs] */
static void delay_us(uint32_t us)
{
    (void)us;
}

/**
 * @brief 実機ドライバを app 層に注入し、HAL の関数がすべて使われる形にする
 * @return 常に 0
 * @verifies SPEC-HW-001
 */
int main(void)
{
    static const Stm32InverterConfig cfg = {170000000U, 10000U, 1000U, 320.0f, 0.95f,
                                            0.02f,      2048.0f, 1U,   2U};
    static const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f};
    const Stm32InverterPort port = {TIM1, ADC1, ADC12_COMMON, delay_us};
    static Stm32Inverter inv;
    static AppContext app;
    HalInverter hal;

    if (stm32_inverter_init(&inv, &port, &cfg)) {
        hal = stm32_inverter_as_hal(&inv);
        app_init(&app, &hal, &vf);
        app_start(&app, 50.0f);
        stm32_inverter_on_pwm_update(&inv);
        app_tick(&app, 0.01f);
    }
    return 0;
}
