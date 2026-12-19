/**
 * @file link_check.c
 * @brief Application 層と実機の HAL を Cortex-M4F 向けにリンクできることの確認（AT-03）
 *
 * ビルドの確認だけに使う。クロック・ピン・割り込みベクタを設定していないので、マイコンに書き込んでも動かない。
 * 割り込み禁止・カウンタ・割り込みの優先度の書き方は、ボード側のコードの見本になる。
 */
#include "control_task.h"
#include "inverter_io.h"
#include "stm32_inverter.h"

#define CORE_CLOCK_HZ 170000000U /**< CPU のクロック [Hz] */
#define CONTROL_HZ 100U          /**< 制御周期の割り込みの周波数 [Hz]（0.01 s） */

static Stm32Inverter g_inv; /**< 実機の HAL（制御周期と PWM の更新の割り込みで共有） */
static ControlTask g_task;  /**< 制御周期の処理 */

/** @brief 待ち関数の代わり（何もしない） @param us 待ち時間 [µs] */
static void delay_us(uint32_t us)
{
    (void)us;
}

/** @brief 割り込みを禁止する @return 禁止する前の PRIMASK */
static unsigned int irq_lock(void)
{
    const unsigned int saved = __get_PRIMASK();

    __disable_irq();
    return saved;
}

/** @brief 割り込みの状態を戻す @param saved irq_lock の戻り値 */
static void irq_unlock(unsigned int saved)
{
    __set_PRIMASK(saved);
}

/** @brief CPU のサイクルカウンタを読む @return 32 ビットのカウンタの値 */
static unsigned int cycle_count(void)
{
    return DWT->CYCCNT;
}

/** @brief 制御周期の割り込み（優先度は最も低くし、PWM の更新を待たせない） */
void SysTick_Handler(void);
void SysTick_Handler(void)
{
    control_task_on_timer(&g_task);
}

/** @brief PWM の更新割り込み（指令の電圧と周波数を組で読むため、割り込み禁止区間で処理する） */
void TIM1_UP_TIM16_IRQHandler(void);
void TIM1_UP_TIM16_IRQHandler(void)
{
    const unsigned int saved = irq_lock();

    stm32_inverter_on_pwm_update(&g_inv);
    irq_unlock(saved);
}

/**
 * @brief 実機の HAL を Middleware 層の入出力につなぎ、HAL の関数がすべて使われる形にする
 * @return 常に 0
 * @verifies SPEC-HW-001
 */
int main(void)
{
    static const Stm32InverterConfig cfg = {CORE_CLOCK_HZ, 10000U, 1000U, 320.0f, 0.95f,
                                            0.02f,         2048.0f, 1U,   2U};
    static const VfConfig vf = {4.0f, 200.0f, 50.0f, 15.0f, OC_TRIP_COUNT};
    static const ControlPort control_port = {irq_lock, irq_unlock, cycle_count};
    const Stm32InverterPort port = {TIM1, ADC1, ADC12_COMMON, delay_us};
    static HalInverter hal;
    InverterIo io;
    ControlTiming timing;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    if (stm32_inverter_init(&g_inv, &port, &cfg)) {
        hal = stm32_inverter_as_hal(&g_inv);
        inverter_io_init(&io, &hal);
        control_task_init(&g_task, &control_port, &io, &vf, 1.0f / (float)CONTROL_HZ,
                          CORE_CLOCK_HZ / CONTROL_HZ);
        NVIC_SetPriority(TIM1_UP_TIM16_IRQn, 1U);
        NVIC_EnableIRQ(TIM1_UP_TIM16_IRQn);
        (void)SysTick_Config(CORE_CLOCK_HZ / CONTROL_HZ); /* 優先度は最低になる */
        control_task_start(&g_task, 50.0f);
        while (control_task_get_status(&g_task).state != INV_STATE_FAULT) {
            (void)control_task_get_timing(&g_task, &timing);
        }
    }
    return 0;
}
