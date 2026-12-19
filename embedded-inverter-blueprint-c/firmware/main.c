/**
 * @file firmware/main.c
 * @brief NUCLEO-G474RE で動くファームウェア（リアルタイム OS を使わない版）
 *
 * 本体は inverter_app.c にあり、ここでは割り込みとメイン処理から呼ぶだけにする。
 * 優先度は、PWM の更新割り込み → UART の受信 → 制御周期（SysTick）の順に高い。
 */
#include "board.h"
#include "control_vf.h"
#include "inverter_app.h"

/** @brief 制御周期の割り込み @trace SPEC-FW-001 */
void SysTick_Handler(void);
void SysTick_Handler(void)
{
    inverter_app_on_control_period();
}

/** @brief PWM の更新割り込み */
void TIM1_UP_TIM16_IRQHandler(void);
void TIM1_UP_TIM16_IRQHandler(void)
{
    inverter_app_on_pwm_update();
}

/** @brief CPU の異常 @trace SPEC-FW-004 */
void HardFault_Handler(void);
void HardFault_Handler(void)
{
    inverter_app_on_cpu_fault();
}

/**
 * @brief 組み立てて制御周期を始め、以後は記録の送信と指令の受け付けを続ける
 * @return 戻らない
 * @trace SPEC-FW-001 SPEC-FW-002
 */
int main(void)
{
    char line[INVERTER_LINE_SIZE];
    InverterReply reply;

    inverter_app_init(INVERTER_CONTROL_HZ, OC_TRIP_COUNT);
    board_start_interrupts(INVERTER_CONTROL_HZ);

    for (;;) {
        inverter_app_report();
        while (board_uart_read_line(line, sizeof line)) {
            inverter_app_execute(line, &reply);
            inverter_app_send_reply(&reply);
        }
        board_wait_for_interrupt();
    }
}
