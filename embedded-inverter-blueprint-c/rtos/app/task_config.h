/**
 * @file task_config.h
 * @brief タスクと割り込みの優先度・周期・スタックの大きさ（periodic_tasks.cfg だけが読む）
 */
#ifndef TASK_CONFIG_H
#define TASK_CONFIG_H

/* タスクの優先度（小さいほど高い） */
#define PRI_COMMAND 4 /* 指令の実行。停止を待たせないよう、いちばん高くする（処理は短い） */
#define PRI_1MS     5
#define PRI_5MS     6
#define PRI_10MS    7
#define PRI_REPORT  10 /* UART への表示。送り終わるまで待つので、いちばん低くする */

/* 周期 [us] */
#define PERIOD_1MS_US  1000U
#define PERIOD_5MS_US  5000U
#define PERIOD_10MS_US 10000U /* 制御周期（INVERTER_CONTROL_HZ と同じ） */

/* 周期タスクの番号（タスクに渡す値と、計測結果の配列の添字） */
#define INDEX_1MS  0
#define INDEX_5MS  1
#define INDEX_10MS 2

/* スタックの大きさ [byte] */
#define STACK_PERIODIC 1024
#define STACK_CONTROL  2048
#define STACK_COMMAND  2048
#define STACK_REPORT   2048

/* 割り込みの優先度（NVIC の優先度 - 16） */
#define INTPRI_TIM1_UP (-15) /* PWM の更新。カーネル管理外なので、ASP3 の処理に待たされない */
#define INTPRI_LPUART1 (-2) /* UART の受信。タイマの割り込みより低い */

#endif /* TASK_CONFIG_H */
