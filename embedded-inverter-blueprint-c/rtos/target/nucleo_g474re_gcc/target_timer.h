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
 *
 *  TIM2 は 32 ビットのカウンタを止めずに 1 us ずつ進め、比較レジスタ（CCR1）と一致
 *  したときに割込みを起こす。カウンタを設定し直さないので、時刻のずれがたまらない。
 *  TIM2 は TIM1（PWM）と同じクロックで動くので、両者の時間の比も変わらない。
 */
#ifndef TOPPERS_TARGET_TIMER_H
#define TOPPERS_TARGET_TIMER_H

#include <sil.h>

#define INTNO_TIMER  INTNO_TIM2 /* 割込み番号 */
#define INHNO_TIMER  INTNO_TIM2 /* 割込みハンドラ番号 */
#define INTPRI_TIMER (-3)       /* 割込み優先度（NVIC の 13。UART の受信より高い） */
#define INTATR_TIMER TA_NULL    /* 割込み属性 */

/*
 *  割込みタイミングに指定する最大値 [us]
 */
#define HRTCNT_BOUND 4000000002U

#ifndef TOPPERS_MACRO_ONLY

extern void target_hrt_initialize(EXINF exinf);
extern void target_hrt_terminate(EXINF exinf);
extern void target_hrt_handler(void);

/*
 *  現在のカウント値の読出し
 */
Inline HRTCNT
target_hrt_get_current(void)
{
	return((HRTCNT) sil_rew_mem((void *) TIM2_CNT));
}

/*
 *  割込みの要求
 */
Inline void
target_hrt_raise_event(void)
{
	sil_wrw_mem((void *) NVIC_ISPR_TIM2_ADDR, NVIC_ISPR_TIM2_BIT);
}

/*
 *  割込みタイミングの設定（hrtcnt [us] 後に割込みを起こす）
 *
 *  CCR1 を書く前にカウンタが通り過ぎると、一致が約 71 分後になる。書いた後にもう一度
 *  カウンタを読み、通り過ぎていれば割込みを要求する。
 */
Inline void
target_hrt_set_event(HRTCNT hrtcnt)
{
	const uint32_t start = sil_rew_mem((void *) TIM2_CNT);

	sil_wrw_mem((void *) TIM2_SR, ~TIM_CC1);
	sil_wrw_mem((void *) TIM2_CCR1, start + hrtcnt);
	if ((sil_rew_mem((void *) TIM2_CNT) - start) >= hrtcnt) {
		target_hrt_raise_event();
	}
}

#endif /* TOPPERS_MACRO_ONLY */
#endif /* TOPPERS_TARGET_TIMER_H */
