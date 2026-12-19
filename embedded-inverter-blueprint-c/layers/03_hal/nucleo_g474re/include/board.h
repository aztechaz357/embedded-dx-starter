/**
 * @file board.h
 * @brief [HAL 層] NUCLEO-G474RE のボード（クロック・ピン・UART・割り込み・カウンタ・実機インバータの接続）
 *
 * | 端子 | 用途 |
 * |---|---|
 * | PA8 / PA9 / PA10 | TIM1 の上アーム（U・V・W 相） |
 * | PB13 / PB14 / PB15 | TIM1 の下アーム（U・V・W 相） |
 * | PB12 | TIM1 のブレーキ入力（Low で PWM を遮断。過電流検出回路の出力をつなぐ） |
 * | PA0 / PA1 | U・V 相の電流（ADC1 のチャネル 1・2） |
 * | PA2 / PA3 | LPUART1（ST-LINK の仮想 COM ポート、115200 bps） |
 * | PA5 | 緑の LED（LD2） |
 *
 * main（firmware/）は、レジスタと割り込みコントローラをこのヘッダの関数だけで操作する（SPEC-ARCH-002）。
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "stm32_inverter.h"

#define BOARD_CLOCK_HZ 170000000U /**< CPU・TIM1・ADC のバスのクロック [Hz] */
#define BOARD_UART_BPS 115200U    /**< UART の通信速度 [bps] */

/** @brief クロックを 170 MHz にし、ピン・UART・カウンタを使えるようにする @trace SPEC-FW-001 SPEC-FW-007 */
void board_init(void);

/**
 * @brief TIM1 と ADC1 につないだ実機インバータを初期化する（board_init の後に呼ぶ）
 * @param inv 実機インバータ
 * @param cfg 設定
 * @return 成功なら true（stm32_inverter_init を参照）
 * @trace SPEC-FW-001
 */
bool board_inverter_init(Stm32Inverter *inv, const Stm32InverterConfig *cfg);

/**
 * @brief PWM の更新割り込み（TIM1）と制御周期の割り込み（SysTick）を始める
 *
 * 優先度は、PWM の更新 → UART の受信 → 制御周期 の順に高い。
 * 割り込みの処理（TIM1_UP_TIM16_IRQHandler・SysTick_Handler）は main が用意する。
 *
 * @param control_hz 制御周期の割り込みの周波数 [Hz]
 * @trace SPEC-FW-001
 */
void board_start_interrupts(uint32_t control_hz);

/** @brief 次の割り込みまで CPU を止める */
void board_wait_for_interrupt(void);

/**
 * @brief CPU の異常のときに、ほかの状態に頼らず TIM1 の PWM の出力を止める
 * @trace SPEC-FW-004
 */
void board_force_pwm_off(void);

/** @brief 割り込みを禁止する @return 禁止する前の PRIMASK */
unsigned int board_irq_lock(void);

/** @brief 割り込みの状態を戻す @param saved board_irq_lock の戻り値 */
void board_irq_unlock(unsigned int saved);

/** @brief CPU のサイクルカウンタを読む @return 32 ビットのカウンタの値 */
unsigned int board_cycle_count(void);

/** @brief 指定した時間以上待つ @param us 待ち時間 [µs] */
void board_delay_us(uint32_t us);

/** @brief LED を点灯・消灯する @param on true なら点灯 */
void board_led_set(bool on);

/** @brief UART に文字列を送り終わるまで待つ @param text 送る文字列 */
void board_uart_write(const char *text);

/**
 * @brief UART で受け取った 1 行を取り出す（待たない）
 *
 * 大きさを超える行は、最後まで読み捨ててから、空でない 1 文字の行 "?" として返す。
 *
 * @param[out] line 行（改行は含まない）
 * @param size      line の大きさ [byte]（2 以上）
 * @return 1 行そろっていれば true
 */
bool board_uart_read_line(char *line, size_t size);

/** @brief UART の受信割り込みの処理（受信した文字をバッファにためる） */
void LPUART1_IRQHandler(void);

#endif /* BOARD_H */
