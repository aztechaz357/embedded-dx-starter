/**
 * @file sim_inverter.h
 * @brief [HAL 層] PC 用の模擬インバータ（V/f 制御用の HalInverter の実装）
 *
 * Hardware 層の模擬モータ（sim_motor）を HalInverter として使えるようにする。
 * main は、HAL にない操作（時間を進める・負荷を変える）もこのヘッダの関数で行い、Hardware 層を直接使わない。
 */
#ifndef SIM_INVERTER_H
#define SIM_INVERTER_H

#include "hal_inverter.h"
#include "sim_motor.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 模擬インバータ（メンバーを直接触らないこと） */
typedef struct SimInverter {
    SimMotor motor; /**< つながっている模擬モータ */
} SimInverter;

/**
 * @brief 模擬インバータと模擬モータを初期化する（電流 0 A・ゲート遮断）
 * @param inv   模擬インバータ
 * @param r_ohm モータの抵抗（負荷相当）[Ω]
 * @param l_h   モータのインダクタンス [H]
 */
void sim_inverter_init(SimInverter *inv, float r_ohm, float l_h);

/**
 * @brief 負荷抵抗を変える（負荷急変の模擬）
 * @param inv   模擬インバータ
 * @param r_ohm 新しい抵抗 [Ω]
 * @trace SPEC-SIM-002
 */
void sim_inverter_set_load_ohm(SimInverter *inv, float r_ohm);

/**
 * @brief 模擬モータの時間を 1 ステップ進める
 * @param inv  模擬インバータ
 * @param dt_s 積分刻み [s]
 * @trace SPEC-SIM-001
 */
void sim_inverter_step(SimInverter *inv, float dt_s);

/**
 * @brief 模擬インバータを HAL インタフェースとして公開する
 * @param inv 模擬インバータ（HAL の ctx として保持される）
 * @return HalInverter（関数ポインタテーブル）
 * @trace SPEC-ARCH-001
 */
HalInverter sim_inverter_as_hal(SimInverter *inv);

#ifdef __cplusplus
}
#endif

#endif /* SIM_INVERTER_H */
