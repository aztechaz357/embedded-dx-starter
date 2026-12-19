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
#ifndef TOPPERS_TARGET_KERNEL_IMPL_H
#define TOPPERS_TARGET_KERNEL_IMPL_H

#include <sil.h>

/*
 *  デフォルトの非タスクコンテキスト用のスタック領域の大きさ [byte]
 */
#define DEFAULT_ISTKSZ (0x1000)

#ifndef TOPPERS_MACRO_ONLY

extern void target_initialize(void);
extern void target_exit(void) NoReturn;

#endif /* TOPPERS_MACRO_ONLY */

#include <core_kernel_impl.h>

#endif /* TOPPERS_TARGET_KERNEL_IMPL_H */
