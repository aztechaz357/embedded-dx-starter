/**
 * @file kernel.h
 * @brief rtos/app を MISRA C・SEI CERT C で検査するための、ASP3 の宣言の抜き書き（ビルドには使わない）
 *
 * 検査は PC のビルドの後に行い、ASP3 のソースは取ってこないので、使う宣言だけをここに書く。
 * 本物の宣言と合っているかは、`just asp3` のビルドで rtos/app をコンパイルして確かめている。
 */
#ifndef KERNEL_H
#define KERNEL_H

#include <stdint.h>

typedef intptr_t EXINF; /**< タスクに渡す値 */
typedef int ER;         /**< エラーコード */
typedef int ID;         /**< タスクの番号 */
typedef uint64_t SYSTIM; /**< 起動してからの時間 [us] */

extern ER slp_tsk(void);            /**< 起こされるまで待つ */
extern ER wup_tsk(ID tskid);        /**< タスクを起こす */
extern ER get_tim(SYSTIM *p_systim); /**< 起動してからの時間 [us] を読む */

#endif /* KERNEL_H */
