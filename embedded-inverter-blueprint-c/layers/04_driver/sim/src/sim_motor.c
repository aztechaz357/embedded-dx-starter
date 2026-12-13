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
    const float di_dt = (v - m->r_ohm * m->current_a) / m->l_h;
    m->current_a += di_dt * dt_s;
}

/* ---- HAL アダプタ ---- */

static void sim_set_pwm_voltage(void *ctx, float voltage_v, float freq_hz)
{
    SimMotor *m = (SimMotor *)ctx;
    m->voltage_v = voltage_v;
    m->freq_hz = freq_hz;
    m->gate_on = true;
}

/* HAL のコールバック型 float (*)(void *) に合わせるため ctx は非 const のまま */
/* cppcheck-suppress constParameterCallback */
static float sim_read_current_a(void *ctx)
{
    const SimMotor *m = (const SimMotor *)ctx;
    return m->current_a;
}

/**
 * @brief HAL の gate_shutdown：ゲートを遮断し、印加電圧を 0 V にする
 * @trace SPEC-SIM-001
 */
static void sim_gate_shutdown(void *ctx)
{
    SimMotor *m = (SimMotor *)ctx;
    m->gate_on = false;
    m->voltage_v = 0.0f;
}

HalInverter sim_motor_as_hal(SimMotor *m)
{
    HalInverter hal;
    hal.set_pwm_voltage = sim_set_pwm_voltage;
    hal.read_current_a = sim_read_current_a;
    hal.gate_shutdown = sim_gate_shutdown;
    hal.ctx = m;
    return hal;
}
