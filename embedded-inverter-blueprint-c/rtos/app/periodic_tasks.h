/**
 * @file periodic_tasks.h
 * @brief TOPPERS/ASP3 で動かすタスクと割り込み（モータの制御は 10 ms のタスクで行う）
 *
 * 制御・指令・記録の中身は firmware/inverter_app.c にあり、ASP3 を使わないファームウェアと同じものを使う。
 * ここでは、それをどのタスクと割り込みから呼ぶかを決める。優先度・周期・スタックの大きさは
 * task_config.h にある。
 */
#ifndef PERIODIC_TASKS_H
#define PERIODIC_TASKS_H

#include <kernel.h>

#define PERIODIC_COUNT 3 /**< 周期タスクの数（番号は task_config.h の INDEX_*） */

#ifndef TOPPERS_MACRO_ONLY

#include <stdint.h>

/** @brief 前の周期の処理が終わらず、起動できなかった回数（周期タスクごと。ASP3 が数える） */
extern intptr_t g_lost[PERIODIC_COUNT];

/**
 * @name 10 ms のタスクの処理を、わざと長くするための値
 *
 * 処理が間に合わないときの動作を確かめるため、仮想評価ボードのテストがメモリに直接書く。
 * モータを回すファームウェアなので、UART の指令では変えられないようにしている。
 */
/** @{ */
extern volatile uint32_t g_test_load_us;   /**< 1 回に足す時間 [us] */
extern volatile uint32_t g_test_load_runs; /**< 足す残りの回数（0 なら足さない） */
/** @} */

/** @brief カーネルが動き始める前の初期化 @param exinf 使わない */
extern void init_routine(EXINF exinf);

/** @brief 1 ms と 5 ms のタスクの本体（今は周期の計測だけ） @param exinf 周期タスクの番号 */
extern void periodic_task(EXINF exinf);

/** @brief 10 ms のタスクの本体（モータの制御） @param exinf 周期タスクの番号 */
extern void control_period_task(EXINF exinf);

/**
 * @brief UART の指令を実行するタスクの本体
 *
 * 返事は表示のタスクに渡し、ここでは UART に送らない。
 *
 * @param exinf 使わない
 */
extern void command_task(EXINF exinf);

/** @brief 記録と、指令への返事を UART に送るタスクの本体 @param exinf 使わない */
extern void report_task(EXINF exinf);

/** @brief PWM の更新割り込み（カーネル管理外。ASP3 の機能は使えない） */
extern void pwm_update_handler(void);

/** @brief UART の受信割り込み */
extern void uart_receive_handler(void);

/** @brief CPU の異常。ASP3 を通さず、すぐに PWM の出力を止める @param excinf 使わない */
extern void cpu_fault_handler(void *excinf);

#endif /* TOPPERS_MACRO_ONLY */
#endif /* PERIODIC_TASKS_H */
