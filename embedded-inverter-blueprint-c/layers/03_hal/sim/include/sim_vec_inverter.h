/**
 * @file sim_vec_inverter.h
 * @brief [HAL 層] PC 用の模擬インバータ（ベクトル制御用の HalVectorInverter の実装）
 *
 * Hardware 層の仮想 PMSM（sim_pmsm）を HalVectorInverter として使えるようにする。
 * main は、HAL にない操作（時間を進める・負荷を変える）もこのヘッダの関数で行い、Hardware 層を直接使わない。
 */
#ifndef SIM_VEC_INVERTER_H
#define SIM_VEC_INVERTER_H

#include "hal_inverter.h"
#include "sim_pmsm.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief つなぐ仮想 PMSM のパラメータ */
typedef SimPmsmConfig SimVecInverterConfig;

/** @brief 模擬インバータ（メンバーを直接触らないこと） */
typedef struct SimVecInverter {
    SimPmsm pmsm; /**< つながっている仮想 PMSM */
} SimVecInverter;

/**
 * @brief 模擬インバータと仮想 PMSM を初期化する（停止・電流 0 A・機械角 0 rad・負荷 0 N·m・ゲート遮断）
 * @param inv 模擬インバータ
 * @param cfg 仮想 PMSM のパラメータ（コピーして保持する）
 * @trace SPEC-VEC-018
 */
void sim_vec_inverter_init(SimVecInverter *inv, const SimVecInverterConfig *cfg);

/**
 * @brief 負荷トルクを変える（正の向きに回っている間だけ働く）
 * @param inv     模擬インバータ
 * @param load_nm 負荷トルク [N·m]
 * @trace SPEC-VEC-020
 */
void sim_vec_inverter_set_load_torque(SimVecInverter *inv, float load_nm);

/**
 * @brief 負荷トルクを返す
 * @param inv 模擬インバータ
 * @return 負荷トルク [N·m]
 * @trace SPEC-PARAM-009
 */
float sim_vec_inverter_get_load_torque(const SimVecInverter *inv);

/**
 * @brief 動作中に仮想 PMSM の定数を変える（極対数は変わらない。sim_pmsm_set_config を参照）
 * @param inv 模擬インバータ
 * @param cfg 新しい定数
 * @trace SPEC-PARAM-010
 */
void sim_vec_inverter_set_config(SimVecInverter *inv, const SimVecInverterConfig *cfg);

/**
 * @brief 仮想 PMSM の今の定数を返す
 * @param inv 模擬インバータ
 * @return 定数
 * @trace SPEC-PARAM-010
 */
SimVecInverterConfig sim_vec_inverter_get_config(const SimVecInverter *inv);

/**
 * @brief 仮想 PMSM のゲートが有効かを返す
 * @param inv 模擬インバータ
 * @return true: 有効 / false: 遮断
 * @trace SPEC-PARAM-009
 */
bool sim_vec_inverter_is_gate_on(const SimVecInverter *inv);

/**
 * @brief 仮想 PMSM の時間を 1 ステップ進める
 * @param inv  模擬インバータ
 * @param dt_s 積分刻み [s]
 * @trace SPEC-VEC-018
 */
void sim_vec_inverter_step(SimVecInverter *inv, float dt_s);

/**
 * @brief 模擬インバータを HAL インタフェースとして公開する
 * @param inv 模擬インバータ（HAL の ctx として保持される）
 * @return HalVectorInverter（関数ポインタテーブル）
 * @trace SPEC-ARCH-001, SPEC-VEC-018
 */
HalVectorInverter sim_vec_inverter_as_hal(SimVecInverter *inv);

/** @brief 仮想 PMSM の、今の物理量（波形で観測するため。制御には使わない） */
typedef struct SimVecMeasure {
    float iu_a;        /**< U 相の電流 [A] */
    float iv_a;        /**< V 相の電流 [A] */
    float iw_a;        /**< W 相の電流 [A] */
    float vu_v;        /**< U 相の電圧 [V]（ゲート遮断中は 0） */
    float vv_v;        /**< V 相の電圧 [V]（ゲート遮断中は 0） */
    float vw_v;        /**< W 相の電圧 [V]（ゲート遮断中は 0） */
    float angle_rad;   /**< 回転子の機械角 [rad]（0〜2π） */
    float speed_rad_s; /**< 回転子の機械角速度 [rad/s] */
    float torque_nm;   /**< 発生トルク [N·m] */
} SimVecMeasure;

/**
 * @brief 仮想 PMSM の今の物理量を読む
 * @param inv 模擬インバータ
 * @return 今の物理量
 * @trace SPEC-PARAM-009
 */
SimVecMeasure sim_vec_inverter_measure(const SimVecInverter *inv);

#ifdef __cplusplus
}
#endif

#endif /* SIM_VEC_INVERTER_H */
