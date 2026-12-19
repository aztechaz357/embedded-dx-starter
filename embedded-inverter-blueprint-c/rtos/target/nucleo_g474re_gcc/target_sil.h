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
 *  sil.h のターゲット依存部（NUCLEO-G474RE 用）
 */
#ifndef TOPPERS_TARGET_SIL_H
#define TOPPERS_TARGET_SIL_H

#define SIL_ENDIAN_LITTLE /* リトルエンディアン */

/*
 *  割込み優先度のビット幅（STM32G4 の NVIC は 4 ビット）
 */
#define TBITW_IPRI 4

#include "nucleo_g474re.h"
#include <core_sil.h>

#ifndef TOPPERS_MACRO_ONLY
#include <core_insn.h>

/*
 *  レジスタのビット操作（コア依存部が使う）。呼び出す側で排他すること
 */
#define sil_orw(mem, val)  sil_wrw_mem((mem), (uint32_t)(sil_rew_mem(mem) | (val)))
#define sil_andw(mem, val) sil_wrw_mem((mem), (uint32_t)(sil_rew_mem(mem) & (val)))
#endif /* TOPPERS_MACRO_ONLY */

/*
 *  スピンロック（CPU が 1 つなので、割込みロックと同じ）
 */
#define SIL_LOC_SPN() SIL_LOC_INT()
#define SIL_UNL_SPN() SIL_UNL_INT()

#endif /* TOPPERS_TARGET_SIL_H */
