/**
 * @file sim_pmsm.h
 * @brief [ドライバ層] PC 用の仮想 PMSM（表面磁石形の永久磁石同期モータ）
 *
 * dq 軸の電圧方程式と運動方程式を、前進オイラー法で積分する。
 * - 電圧: \f$ v_d = R i_d + L \frac{di_d}{dt} - \omega_e L i_q \f$、
 *   \f$ v_q = R i_q + L \frac{di_q}{dt} + \omega_e (L i_d + \psi) \f$
 * - トルク: \f$ T_e = \frac{3}{2} p \psi i_q \f$
 * - 運動: \f$ J \frac{d\omega_m}{dt} = T_e - B \omega_m - T_L \f$、\f$ \frac{d\theta_m}{dt} = \omega_m \f$
 *
 * ここで \f$ \omega_e = p \omega_m \f$（p は極対数）。d 軸と q 軸のインダクタンスは同じ L とする。
 * `sim_pmsm_as_hal()` で HAL インタフェース（HalVectorInverter）を生成し、main から App 層へ注入する。
 */
#ifndef SIM_PMSM_H
#define SIM_PMSM_H

#include <stdbool.h>

#include "hal_inverter.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 仮想 PMSM のパラメータ */
typedef struct SimPmsmConfig {
    float r_ohm;        /**< 巻線抵抗（1 相）[Ω] */
    float l_h;          /**< d 軸・q 軸のインダクタンス [H] */
    float flux_wb;      /**< 磁石による鎖交磁束 [Wb] */
    float inertia_kgm2; /**< 回転子と負荷の慣性モーメント [kg·m²] */
    float friction_nms; /**< 粘性摩擦の係数 [N·m·s/rad] */
    float pole_pairs;   /**< 極対数 */
} SimPmsmConfig;

/** @brief 仮想 PMSM の状態 */
typedef struct SimPmsm {
    SimPmsmConfig cfg; /**< パラメータ */
    float id_a;        /**< d 軸電流 [A] */
    float iq_a;        /**< q 軸電流 [A] */
    float speed_rad_s; /**< 機械角速度 [rad/s] */
    float angle_rad;   /**< 機械角 [rad]（0〜2π） */
    float vu_v;        /**< U 相の電圧指令 [V] */
    float vv_v;        /**< V 相の電圧指令 [V] */
    float vw_v;        /**< W 相の電圧指令 [V] */
    float load_nm; /**< 負荷トルク [N·m]（正の向きに回っている間だけ働く） */
    bool gate_on;  /**< ゲートが有効か */
} SimPmsm;

/**
 * @brief 仮想 PMSM を初期化する（停止・電流 0 A・機械角 0 rad・負荷 0 N·m・ゲート遮断）
 * @param m   仮想 PMSM
 * @param cfg パラメータ（コピーして保持する）
 * @trace SPEC-VEC-018
 */
void sim_pmsm_init(SimPmsm *m, const SimPmsmConfig *cfg);

/**
 * @brief 負荷トルクを変える
 * @param m       仮想 PMSM
 * @param load_nm 負荷トルク [N·m]。正の向き（機械角速度 > 0）に回っている間だけ、回転を妨げる向きに働く
 * @trace SPEC-VEC-020
 */
void sim_pmsm_set_load_torque(SimPmsm *m, float load_nm);

/**
 * @brief モータを 1 ステップ積分する
 *
 * 三相の電圧指令を機械角から dq 軸に変換し、電流・速度・角度を前進オイラー法で進める。
 * ゲート遮断中は電流を 0 A とし、摩擦と負荷だけで減速させる。
 *
 * @param m    仮想 PMSM
 * @param dt_s 積分刻み [s]
 * @trace SPEC-VEC-018, SPEC-VEC-019, SPEC-VEC-020
 */
void sim_pmsm_step(SimPmsm *m, float dt_s);

/**
 * @brief 発生トルク \f$ \frac{3}{2} p \psi i_q \f$ [N·m]
 * @param m 仮想 PMSM
 * @return 発生トルク [N·m]
 * @trace SPEC-VEC-018
 */
float sim_pmsm_torque_nm(const SimPmsm *m);

/**
 * @brief 仮想 PMSM を HAL インタフェースとして公開する
 * @param m 仮想 PMSM（HAL の ctx として保持される）
 * @return HalVectorInverter（関数ポインタテーブル）
 * @trace SPEC-ARCH-001, SPEC-VEC-018
 */
HalVectorInverter sim_pmsm_as_hal(SimPmsm *m);

#ifdef __cplusplus
}
#endif

#endif /* SIM_PMSM_H */
