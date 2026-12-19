/**
 * @file periodic_tasks.h
 * @brief TOPPERS/ASP3 で動かす 1 ms・5 ms・10 ms のタスク（周期の確認用。モータの制御はしない）
 *
 * 周期の短いタスクほど優先度を高くする。コンフィギュレーションファイル（periodic_tasks.cfg）と
 * ASP3 の設定ツールもこのヘッダを読む。
 */
#ifndef PERIODIC_TASKS_H
#define PERIODIC_TASKS_H

#include <kernel.h>

/* タスクの優先度（小さいほど高い） */
#define PRI_1MS     5
#define PRI_5MS     6
#define PRI_10MS    7
#define PRI_COMMAND 10 /* UART の指令と表示。制御の周期を妨げないよう、いちばん低くする */

/* 周期 [us] */
#define PERIOD_1MS_US  1000U
#define PERIOD_5MS_US  5000U
#define PERIOD_10MS_US 10000U

/* 周期タスクの番号（タスクに渡す値と、計測結果の配列の添字） */
#define INDEX_1MS      0
#define INDEX_5MS      1
#define INDEX_10MS     2
#define PERIODIC_COUNT 3

/* スタックの大きさ [byte] */
#define STACK_PERIODIC 1024
#define STACK_COMMAND  2048

/* UART の受信割り込みの優先度（NVIC の 14。タイマの割り込みより低い） */
#define INTPRI_LPUART1 (-2)

#ifndef TOPPERS_MACRO_ONLY

/** @brief 前の周期の処理が終わらず、起動できなかった回数（周期タスクごと。ASP3 が数える） */
extern intptr_t g_lost[PERIODIC_COUNT];

/**
 * @brief 周期タスクの本体（起動の間隔と処理時間を計測する）
 * @param exinf 周期タスクの番号
 */
extern void periodic_task(EXINF exinf);

/**
 * @brief UART の指令を受け付けるタスクの本体
 *
 * - `timing`: 周期タスクごとの計測結果を表示する
 * - `timing reset`: 計測をやり直す
 * - `load <ms> <回数>`: 10 ms のタスクに、次から指定した回数だけ、1 回に <ms> の処理をさせる
 *   （ms は 1〜20、回数は 1〜100）
 *
 * 回数を限るのは、10 ms 以上の負荷を掛けている間は、優先度の低いこのタスクが動けず、
 * 指令で負荷を止められないため。
 *
 * @param exinf 使わない
 */
extern void command_task(EXINF exinf);

/** @brief UART の受信割り込みの処理（HAL 層の board.c にある） */
extern void LPUART1_IRQHandler(void);

#endif /* TOPPERS_MACRO_ONLY */
#endif /* PERIODIC_TASKS_H */
