/**
 * @file sim_inverter.c
 * @brief [HAL 層] PC 用の模擬インバータの実装
 */
#include "sim_inverter.h"

/**
 * @brief HalInverter::set_pwm_voltage の実装（模擬モータに電圧を掛ける）
 * @param ctx       SimInverter へのポインタ
 * @param voltage_v 電圧指令 [V]
 * @param freq_hz   周波数指令 [Hz]
 * @trace SPEC-SIM-001
 */
static void sim_set_pwm_voltage(void *ctx, float voltage_v, float freq_hz)
{
    SimInverter *inv = (SimInverter *)ctx;
    sim_motor_apply_voltage(&inv->motor, voltage_v, freq_hz);
}

/**
 * @brief HalInverter::read_current_a の実装（模擬モータの現在の電流を返す）
 *
 * HAL のコールバック型 float (*)(void *) に合わせるため、ctx は読むだけでも非 const のまま受け取る。
 *
 * @param ctx SimInverter へのポインタ
 * @return 電流 [A]
 */
/* cppcheck-suppress constParameterCallback */
static float sim_read_current_a(void *ctx)
{
    const SimInverter *inv = (const SimInverter *)ctx;
    return sim_motor_get_current_a(&inv->motor);
}

/**
 * @brief HalInverter::gate_shutdown の実装（ゲートを遮断し、印加電圧を 0 V にする）
 * @param ctx SimInverter へのポインタ
 * @trace SPEC-SIM-001
 */
static void sim_gate_shutdown(void *ctx)
{
    SimInverter *inv = (SimInverter *)ctx;
    sim_motor_open_gate(&inv->motor);
}

/**
 * @brief HalInverter::poll_hw_trip の実装（模擬モータにはハードウェアの遮断がないので、常に false を返す）
 * @param ctx 使わない
 * @return false
 */
static bool sim_poll_hw_trip(void *ctx)
{
    (void)ctx;
    return false;
}

void sim_inverter_init(SimInverter *inv, float r_ohm, float l_h)
{
    sim_motor_init(&inv->motor, r_ohm, l_h);
}

void sim_inverter_set_load_ohm(SimInverter *inv, float r_ohm)
{
    sim_motor_set_resistance(&inv->motor, r_ohm);
}

float sim_inverter_get_load_ohm(const SimInverter *inv)
{
    return inv->motor.r_ohm;
}

float sim_inverter_get_max_load_ohm(const SimInverter *inv, float dt_s)
{
    return sim_motor_max_resistance(&inv->motor, dt_s);
}

void sim_inverter_set_inductance_h(SimInverter *inv, float l_h)
{
    sim_motor_set_inductance(&inv->motor, l_h);
}

float sim_inverter_get_inductance_h(const SimInverter *inv)
{
    return inv->motor.l_h;
}

float sim_inverter_get_min_inductance_h(const SimInverter *inv, float dt_s)
{
    return sim_motor_min_inductance(&inv->motor, dt_s);
}

bool sim_inverter_is_gate_on(const SimInverter *inv)
{
    return sim_motor_is_gate_on(&inv->motor);
}

void sim_inverter_step(SimInverter *inv, float dt_s)
{
    sim_motor_step(&inv->motor, dt_s);
}

HalInverter sim_inverter_as_hal(SimInverter *inv)
{
    HalInverter hal;
    hal.set_pwm_voltage = sim_set_pwm_voltage;
    hal.read_current_a = sim_read_current_a;
    hal.gate_shutdown = sim_gate_shutdown;
    hal.poll_hw_trip = sim_poll_hw_trip;
    hal.ctx = inv;
    return hal;
}
