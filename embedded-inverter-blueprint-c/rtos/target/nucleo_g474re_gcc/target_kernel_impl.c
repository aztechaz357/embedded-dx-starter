/*
 *  TOPPERS/ASP Kernel
 *      Toyohashi Open Platform for Embedded Real-Time Systems/
 *      Advanced Standard Profile Kernel
 *
 *  Copyright (C) 2026 by Embedded and Real-Time Systems Laboratory
 *              Graduate School of Information Science, Nagoya Univ., JAPAN
 *
 *  上記著作権者は，本ソフトウェアを TOPPERS ライセンス（条件は他のソー
 *  スファイルの先頭コメントを参照）の下で利用することを許諾する．本ソフ
 *  トウェアは無保証で提供される．
 *
 *  【改変】asp3_core の target/mps2_an386_gcc を、NUCLEO-G474RE 用に書き換えた。
 */

/*
 *  カーネルのターゲット依存部（NUCLEO-G474RE 用）
 */
#include "kernel_impl.h"
#include <sil.h>

#include "target_board.h"

/*
 *  起動直後（カーネルの初期化の前）に呼ばれる処理。浮動小数点の演算回路を使えるようにする
 */
void hardware_init_hook(void);
void
hardware_init_hook(void)
{
	*((volatile uint32_t *) CPACR_BASE) |= CPACR_FPU_ENABLE;
	__asm__ volatile ("dsb 0xf" ::: "memory");
	__asm__ volatile ("isb 0xf" ::: "memory");
}

/*
 *  ターゲット依存部 初期化処理
 */
void
target_initialize(void)
{
	core_initialize();
	target_board_initialize();
}

/*
 *  ターゲット依存部 終了処理（登録していない例外・割込みが起きたときも呼ばれる）
 *
 *  ほかの処理の前に PWM の出力を止める。
 */
void
target_exit(void)
{
	target_board_pwm_off();
	core_terminate();
	while (1) ;
}

/*
 *  デフォルトの software_term_hook（弱い定義）
 */
__attribute__((weak)) void
software_term_hook(void)
{
}
