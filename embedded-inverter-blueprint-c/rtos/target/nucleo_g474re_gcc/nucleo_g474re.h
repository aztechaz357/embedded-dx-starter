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
 *  NUCLEO-G474RE（STM32G474RE）のハードウェア資源の定義
 *
 *  アセンブリ言語からも読み込むので、マクロだけを書く。番地とビットは RM0440 による。
 */
#ifndef TOPPERS_NUCLEO_G474RE_H
#define TOPPERS_NUCLEO_G474RE_H

#define CPU_CLOCK_HZ 170000000 /* CPU と TIM2 のクロック [Hz]（board.h の BOARD_CLOCK_HZ と同じ） */

/*
 *  割込み番号（NVIC の番号 + 16）
 */
#define TMAX_INTNO    (101 + 16) /* 最大値 */
#define INTNO_TIM1_UP (25 + 16)
#define INTNO_TIM2    (28 + 16)
#define INTNO_LPUART1 (91 + 16)

/*
 *  微少時間待ち（sil_dly_nse）の調整値 [ns]（目安。実機では未計測）
 */
#define SIL_DLY_TIM1 30
#define SIL_DLY_TIM2 18

/*
 *  TIM2（32 ビットのタイマ）と、それを使うためのレジスタ
 */
#define RCC_APB1ENR1_ADDR 0x40021058U
#define RCC_APB1ENR1_TIM2 (1U << 0)
#define DBGMCU_APB1FZ1_ADDR 0xE0042008U
#define DBGMCU_APB1FZ1_TIM2 (1U << 0)

#define TIM2_CR1   0x40000000U
#define TIM2_DIER  0x4000000CU
#define TIM2_SR    0x40000010U
#define TIM2_EGR   0x40000014U
#define TIM2_CNT   0x40000024U
#define TIM2_PSC   0x40000028U
#define TIM2_ARR   0x4000002CU
#define TIM2_CCR1  0x40000034U

#define TIM_CR1_CEN   (1U << 0)
#define TIM_CR1_URS   (1U << 2)
#define TIM_EGR_UG    (1U << 0)
#define TIM_CC1       (1U << 1) /* DIER の CC1IE と SR の CC1IF は同じ位置 */

/*
 *  NVIC の割込み要求の保留レジスタ（TIM2 は 28 番なので、最初のレジスタ）
 */
#define NVIC_ISPR_TIM2_ADDR 0xE000E200U
#define NVIC_ISPR_TIM2_BIT  (1U << 28)

#endif /* TOPPERS_NUCLEO_G474RE_H */
