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
 *  kernel.h のターゲット依存部（NUCLEO-G474RE 用）
 */
#ifndef TOPPERS_TARGET_KERNEL_H
#define TOPPERS_TARGET_KERNEL_H

/*
 *  カーネル管理の割込み優先度の範囲
 *
 *  割込み優先度 n（負の値）は、NVIC の優先度 16 + n になる。これより高い優先度
 *  （NVIC の 0〜7）の割込みは、カーネルの処理中も待たされない代わりに、
 *  カーネルの機能を呼び出せない。PWM の更新割込み（NVIC の 1）がこれに当たる。
 */
#define TMIN_INTPRI (-8)

/*
 *  高分解能タイマの設定（TIM2 は 32 ビットなので、周期は 2^32 [us]）
 */
#undef TCYC_HRTCNT
#define TSTEP_HRTCNT 1U /* カウント値の進み幅 [us] */

#include "core_kernel.h"

#endif /* TOPPERS_TARGET_KERNEL_H */
