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
 *  システムサービスのターゲット依存部（NUCLEO-G474RE 用）
 *
 *  UART はボードの関数（board.h）で使うので、ASP3 のシリアルドライバは組み込まない。
 */
#ifndef TOPPERS_TARGET_SYSSVC_H
#define TOPPERS_TARGET_SYSSVC_H

#ifdef TOPPERS_OMIT_TECS
#define TARGET_NAME "NUCLEO-G474RE"
#endif /* TOPPERS_OMIT_TECS */

#ifndef TOPPERS_MACRO_ONLY
#include "target_board.h" /* target_fput_log */
#endif /* TOPPERS_MACRO_ONLY */

#include "core_syssvc.h"

#endif /* TOPPERS_TARGET_SYSSVC_H */
