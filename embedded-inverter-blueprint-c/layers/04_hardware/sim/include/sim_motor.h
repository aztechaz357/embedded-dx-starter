/**
 * @file sim_motor.h
 * @brief [Hardware 層] PC 用模擬モータ（RL 一次遅れ回路）
 *
 * 回路方程式 \f$ V = R i + L \frac{di}{dt} \f$ を前進オイラー法で積分する。
 * インバータのゲートの状態も持つ。使うのは HAL 層の模擬インバータ（sim_inverter）だけにする。
 */
#ifndef SIM_MOTOR_H
#define SIM_MOTOR_H

#include <stdbool.h>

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
 * @brief インダクタンスを変更する（電流は変えない）
 * @param m   模擬モータ
 * @param l_h 新しいインダクタンス [H]
 * @trace SPEC-PARAM-004
 */
void sim_motor_set_inductance(SimMotor *m, float l_h);

/**
 * @brief 計算が振動も発散もしない、最大の抵抗を返す
 *
 * 前進オイラー法では、1 ステップごとに目標との差が (1 − R dt / L) 倍になる。R dt / L が 1 を超えると、
 * 実際のモータにない振動が出て、2 を超えると発散する。
 *
 * @param m    模擬モータ
 * @param dt_s 積分刻み [s]
 * @return 今のインダクタンスで使える最大の抵抗 L / dt [Ω]
 * @trace SPEC-PARAM-005
 */
float sim_motor_max_resistance(const SimMotor *m, float dt_s);

/**
 * @brief 計算が振動も発散もしない、最小のインダクタンスを返す
 * @param m    模擬モータ
 * @param dt_s 積分刻み [s]
 * @return 今の抵抗で使える最小のインダクタンス R dt [H]
 * @trace SPEC-PARAM-005
 */
float sim_motor_min_inductance(const SimMotor *m, float dt_s);

/**
 * @brief 回路を 1 ステップ積分する（ゲート遮断中は印加電圧 0 V）
 * @param m    模擬モータ
 * @param dt_s 積分刻み [s]
 * @trace SPEC-SIM-001
 */
void sim_motor_step(SimMotor *m, float dt_s);

/**
 * @brief 電圧を掛け、ゲートを有効にする
 *
 * 模擬モータは周波数で応答が変わらない（RL 回路の直流近似）ため、freq_hz は記録だけする。
 *
 * @param m         模擬モータ
 * @param voltage_v 電圧 [V]
 * @param freq_hz   周波数 [Hz]
 * @trace SPEC-SIM-001
 */
void sim_motor_apply_voltage(SimMotor *m, float voltage_v, float freq_hz);

/**
 * @brief ゲートを遮断し、印加電圧を 0 V にする
 * @param m 模擬モータ
 * @trace SPEC-SIM-001
 */
void sim_motor_open_gate(SimMotor *m);

/**
 * @brief 現在の電流を取得する
 * @param m 模擬モータ
 * @return 電流 [A]
 * @trace SPEC-SIM-001
 */
float sim_motor_get_current_a(const SimMotor *m);

/**
 * @brief ゲートが有効かを取得する
 * @param m 模擬モータ
 * @return true: 有効 / false: 遮断
 * @trace SPEC-PARAM-006
 */
bool sim_motor_is_gate_on(const SimMotor *m);

#ifdef __cplusplus
}
#endif

#endif /* SIM_MOTOR_H */
