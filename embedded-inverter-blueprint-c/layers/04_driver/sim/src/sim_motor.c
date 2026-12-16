/**
 * @file sim_motor.c
 * @brief [ドライバ層] PC 用模擬モータ（RL 一次遅れ回路）の実装
 */
#include "sim_motor.h"

void sim_motor_init(SimMotor *m, float r_ohm, float l_h)
{
    m->r_ohm = r_ohm;
    m->l_h = l_h;
    m->current_a = 0.0f;
    m->voltage_v = 0.0f;
    m->freq_hz = 0.0f;
    m->gate_on = false;
}

void sim_motor_set_resistance(SimMotor *m, float r_ohm)
{
    m->r_ohm = r_ohm;
}

void sim_motor_step(SimMotor *m, float dt_s)
{
    const float v = m->gate_on ? m->voltage_v : 0.0f;
    /* L di/dt = V - R i  →  i[k+1] = i[k] + dt * (V - R i[k]) / L */
    const float di_dt = (v - (m->r_ohm * m->current_a)) / m->l_h;
    m->current_a += di_dt * dt_s;
}

/* ---- HAL アダプタ ---- */

/**
 * @brief HAL の set_pwm_voltage：電圧指令を記録し、ゲートを ON にする
 *
 * 模擬モータは周波数で応答が変わらない（RL 回路の直流近似）ため、freq_hz は記録だけする。
 *
 * @param ctx       SimMotor へのポインタ
 * @param voltage_v 電圧指令 [V]
 * @param freq_hz   周波数指令 [Hz]
 * @trace SPEC-SIM-001
 */
static void sim_set_pwm_voltage(void *ctx, float voltage_v, float freq_hz)
{
    SimMotor *m = (SimMotor *)ctx;
    m->voltage_v = voltage_v;
    m->freq_hz = freq_hz;
    m->gate_on = true;
}

/**
 * @brief HAL の read_current_a：模擬モータの現在の電流を返す
 *
 * HAL のコールバック型 float (*)(void *) に合わせるため、ctx は読むだけでも非 const のまま受け取る。
 *
 * @param ctx SimMotor へのポインタ
 * @return 電流 [A]
 */
/* cppcheck-suppress constParameterCallback */
static float sim_read_current_a(void *ctx)
{
    const SimMotor *m = (const SimMotor *)ctx;
    return m->current_a;
}

/**
 * @brief HAL の gate_shutdown：ゲートを遮断し、印加電圧を 0 V にする
 * @param ctx SimMotor へのポインタ
 * @trace SPEC-SIM-001
 */
static void sim_gate_shutdown(void *ctx)
{
    SimMotor *m = (SimMotor *)ctx;
    m->gate_on = false;
    m->voltage_v = 0.0f;
}

/**
 * @brief HAL の poll_hw_trip：模擬モータにはハードウェアの遮断がないので、常に false を返す
 * @param ctx 使わない
 * @return false
 */
static bool sim_poll_hw_trip(void *ctx)
{
    (void)ctx;
    return false;
}

HalInverter sim_motor_as_hal(SimMotor *m)
{
    HalInverter hal;
    hal.set_pwm_voltage = sim_set_pwm_voltage;
    hal.read_current_a = sim_read_current_a;
    hal.gate_shutdown = sim_gate_shutdown;
    hal.poll_hw_trip = sim_poll_hw_trip;
    hal.ctx = m;
    return hal;
}
