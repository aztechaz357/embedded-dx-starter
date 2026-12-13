/**
 * @file sim_motor.h
 * @brief [ドライバ層] PC 用模擬モータ（RL 一次遅れ回路）
 *
 * 回路方程式 \f$ V = R i + L \frac{di}{dt} \f$ を前進オイラー法で積分する。
 * `sim_motor_as_hal()` で HAL インタフェース（HalInverter）を生成し、
 * main から App 層へ注入する。
 */
#ifndef SIM_MOTOR_H
#define SIM_MOTOR_H

#include <stdbool.h>

#include "hal_inverter.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 模擬モータの状態 */
typedef struct SimMotor {
    float r_ohm;     /**< 巻線抵抗（負荷相当）[Ω] */
    float l_h;       /**< インダクタンス [H] */
    float current_a; /**< 電流 [A] */
    float voltage_v; /**< 印加電圧 [V] */
    float freq_hz;   /**< 出力周波数 [Hz]（記録用） */
    bool gate_on;    /**< ゲート有効フラグ */
} SimMotor;

/**
 * @brief 模擬モータを初期化する
 * @param m     模擬モータ
 * @param r_ohm 抵抗 [Ω]
 * @param l_h   インダクタンス [H]
 */
void sim_motor_init(SimMotor *m, float r_ohm, float l_h);

/**
 * @brief 抵抗値を変更する（負荷急変の模擬）
 * @param m     模擬モータ
 * @param r_ohm 新しい抵抗 [Ω]
 * @trace SPEC-SIM-002
 */
void sim_motor_set_resistance(SimMotor *m, float r_ohm);

/**
 * @brief 回路を 1 ステップ積分する（ゲート遮断中は印加電圧 0 V）
 * @param m    模擬モータ
 * @param dt_s 積分刻み [s]
 * @trace SPEC-SIM-001
 */
void sim_motor_step(SimMotor *m, float dt_s);

/**
 * @brief 模擬モータを HAL インタフェースとして公開する
 * @param m 模擬モータ（HAL の ctx として保持される）
 * @return HalInverter（関数ポインタテーブル）
 * @trace SPEC-ARCH-001
 */
HalInverter sim_motor_as_hal(SimMotor *m);

#ifdef __cplusplus
}
#endif

#endif /* SIM_MOTOR_H */
