/**
 * @file sim_motor.c
 * @brief [Hardware 層] PC 用模擬モータ（RL 一次遅れ回路）の実装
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

void sim_motor_set_inductance(SimMotor *m, float l_h)
{
    m->l_h = l_h;
}

float sim_motor_max_resistance(const SimMotor *m, float dt_s)
{
    return m->l_h / dt_s;
}

float sim_motor_min_inductance(const SimMotor *m, float dt_s)
{
    return m->r_ohm * dt_s;
}

void sim_motor_step(SimMotor *m, float dt_s)
{
    const float v = m->gate_on ? m->voltage_v : 0.0f;
    /* L di/dt = V - R i  →  i[k+1] = i[k] + dt * (V - R i[k]) / L */
    const float di_dt = (v - (m->r_ohm * m->current_a)) / m->l_h;
    m->current_a += di_dt * dt_s;
}

void sim_motor_apply_voltage(SimMotor *m, float voltage_v, float freq_hz)
{
    m->voltage_v = voltage_v;
    m->freq_hz = freq_hz;
    m->gate_on = true;
}

void sim_motor_open_gate(SimMotor *m)
{
    m->gate_on = false;
    m->voltage_v = 0.0f;
}

float sim_motor_get_current_a(const SimMotor *m)
{
    return m->current_a;
}

bool sim_motor_is_gate_on(const SimMotor *m)
{
    return m->gate_on;
}
