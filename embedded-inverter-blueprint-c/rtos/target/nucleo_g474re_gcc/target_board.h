/**
 * @file target_board.h
 * @brief ASP3 のターゲット依存部から、HAL 層のボード（board.h）を使うための関数
 *
 * board.h が読み込む CMSIS のヘッダと、ASP3 のヘッダは、同じ名前のマクロを持つ。
 * 両方を 1 つのファイルで読み込まないように、間にこのヘッダを置く。
 */
#ifndef TARGET_BOARD_H
#define TARGET_BOARD_H

/** @brief クロック・端子・UART・カウンタを使えるようにする */
void target_board_initialize(void);

/** @brief PWM の出力を止める */
void target_board_pwm_off(void);

/**
 * @brief カーネルのログを 1 文字、UART に送る（ASP3 のシステムログが呼ぶ）
 * @param c 文字
 */
void target_fput_log(char c);

#endif /* TARGET_BOARD_H */
