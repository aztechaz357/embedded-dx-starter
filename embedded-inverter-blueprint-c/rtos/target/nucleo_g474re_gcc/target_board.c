/**
 * @file target_board.c
 * @brief ASP3 のターゲット依存部から、HAL 層のボード（board.h）を使うための関数の実装
 */
#include "target_board.h"

#include "board.h"

void target_board_initialize(void)
{
    board_init();
}

void target_board_pwm_off(void)
{
    board_force_pwm_off();
}

void target_fput_log(char c)
{
    const char text[2] = {c, '\0'};

    board_uart_write(text);
}
