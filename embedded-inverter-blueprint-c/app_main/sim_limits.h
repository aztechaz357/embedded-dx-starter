/**
 * @file sim_limits.h
 * @brief 模擬モータの計算が発散しない範囲を求めるための定数
 *
 * sim_command.c はファームウェアにも入るので、使わない定数を読み込まないように sim_options.h から分けている
 * （MISRA C:2012 ルール 2.5）。
 */
#ifndef SIM_LIMITS_H
#define SIM_LIMITS_H

#define SIM_DT_S 0.01 /**< 制御周期 [s] */

/** @brief 計算で決まる範囲の端に足す余裕（端の値が、丸めの誤差で範囲の外にならないようにする） */
#define SIM_PARAM_TOLERANCE 1.00001

#endif /* SIM_LIMITS_H */
