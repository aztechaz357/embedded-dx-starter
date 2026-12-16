/**
 * @file board.h
 * @brief NUCLEO-G474RE のボード初期化（クロック・ピン・UART・割り込み禁止・カウンタ）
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
 * 層の外（組み立て側）の部品なので、マイコンのヘッダと標準ライブラリを使ってよい。
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOARD_CLOCK_HZ 170000000U /**< CPU・TIM1・ADC のバスのクロック [Hz] */
#define BOARD_UART_BPS 115200U    /**< UART の通信速度 [bps] */

/** @brief クロックを 170 MHz にし、ピン・UART・カウンタを使えるようにする @trace SPEC-FW-001 SPEC-FW-007 */
void board_init(void);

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

#endif /* BOARD_H */
