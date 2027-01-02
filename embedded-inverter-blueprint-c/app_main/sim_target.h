/**
 * @file sim_target.h
 * @brief sim_inv の指令を反映する先（制御方式ごとの、制御ソフトと模擬モータ）
 */
#ifndef SIM_TARGET_H
#define SIM_TARGET_H

#include "app_state.h"
#include "app_vec.h"
#include "sim_inverter.h"
#include "sim_options.h"
#include "sim_vec_inverter.h"

/** @brief 制御方式ごとの、指令を反映する先 */
typedef struct {
    SimControl control;   /**< 制御方式（STOP のとき、sim_debug_execute で変わる） */
    AppContext *app;      /**< V/f 制御のソフト（SIM_CONTROL_VF のとき） */
    SimInverter *motor;   /**< RL 一次遅れの模擬モータ（SIM_CONTROL_VF のとき） */
    VecAppContext *vapp;  /**< ベクトル制御のソフト（SIM_CONTROL_VECTOR のとき） */
    SimVecInverter *pmsm; /**< 仮想 PMSM（SIM_CONTROL_VECTOR のとき） */
    const SimVecInverterConfig *pmsm_base; /**< 仮想 PMSM の標準の定数（変えてよい範囲の基準） */
} SimTarget;

#endif /* SIM_TARGET_H */
