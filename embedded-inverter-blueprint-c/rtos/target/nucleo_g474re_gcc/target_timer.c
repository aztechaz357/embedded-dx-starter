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
 *  高分解能タイマ（NUCLEO-G474RE 用。TIM2 を使う）
 */
#include "kernel_impl.h"
#include "time_event.h"
#include "target_timer.h"
#include <sil.h>

/*
 *  タイマの起動処理
 */
void
target_hrt_initialize(EXINF exinf)
{
	sil_orw((void *) RCC_APB1ENR1_ADDR, RCC_APB1ENR1_TIM2);
	(void) sil_rew_mem((void *) RCC_APB1ENR1_ADDR); /* クロックが届くまで待つ */

	/* デバッガで止めたときは時刻も止め、再開したときに周期処理がたまらないようにする */
	sil_orw((void *) DBGMCU_APB1FZ1_ADDR, DBGMCU_APB1FZ1_TIM2);

	sil_wrw_mem((void *) TIM2_CR1, TIM_CR1_URS);
	sil_wrw_mem((void *) TIM2_PSC, (CPU_CLOCK_HZ / 1000000U) - 1U);
	sil_wrw_mem((void *) TIM2_ARR, 0xFFFFFFFFU);
	sil_wrw_mem((void *) TIM2_EGR, TIM_EGR_UG); /* PSC を反映し、カウンタを 0 にする */
	sil_wrw_mem((void *) TIM2_CCR1, 0xFFFFFFFFU);
	sil_wrw_mem((void *) TIM2_SR, 0U);
	sil_wrw_mem((void *) TIM2_DIER, TIM_CC1);
	sil_wrw_mem((void *) TIM2_CR1, TIM_CR1_URS | TIM_CR1_CEN);
}

/*
 *  タイマの停止処理
 */
void
target_hrt_terminate(EXINF exinf)
{
	sil_wrw_mem((void *) TIM2_CR1, 0U);
	sil_wrw_mem((void *) TIM2_DIER, 0U);
	sil_wrw_mem((void *) TIM2_SR, 0U);
}

/*
 *  タイマ割込みハンドラ
 */
void
target_hrt_handler(void)
{
	sil_wrw_mem((void *) TIM2_SR, ~TIM_CC1);
	(void) sil_rew_mem((void *) TIM2_SR); /* 要求が消えてから先に進む */
	signal_time();
}
