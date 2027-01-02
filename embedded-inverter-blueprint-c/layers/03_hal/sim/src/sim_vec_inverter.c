/**
 * @file sim_vec_inverter.c
 * @brief [HAL 層] PC 用の模擬インバータ（ベクトル制御用）の実装
 */
#include "sim_vec_inverter.h"

/**
 * @brief HalVectorInverter::set_phase_voltages の実装（仮想 PMSM に三相の電圧を掛ける）
 * @param ctx  SimVecInverter へのポインタ
 * @param vu_v U 相の電圧指令 [V]
 * @param vv_v V 相の電圧指令 [V]
 * @param vw_v W 相の電圧指令 [V]
 * @trace SPEC-VEC-018
 */
static void vec_set_phase_voltages(void *ctx, float vu_v, float vv_v, float vw_v)
{
    SimVecInverter *inv = (SimVecInverter *)ctx;
    sim_pmsm_apply_voltages(&inv->pmsm, vu_v, vv_v, vw_v);
}

/**
 * @brief HalVectorInverter::read_phase_currents の実装（仮想 PMSM の三相の電流を返す）
 * @param ctx       SimVecInverter へのポインタ
 * @param[out] iu_a U 相の電流 [A]
 * @param[out] iv_a V 相の電流 [A]
 * @param[out] iw_a W 相の電流 [A]
 * @trace SPEC-VEC-018
 */
/* cppcheck-suppress constParameterCallback */
static void vec_read_phase_currents(void *ctx, float *iu_a, float *iv_a, float *iw_a)
{
    const SimVecInverter *inv = (const SimVecInverter *)ctx;
    sim_pmsm_get_currents(&inv->pmsm, iu_a, iv_a, iw_a);
}

/**
 * @brief HalVectorInverter::read_rotor_angle_rad の実装（機械角を返す。位置センサの代わり）
 * @param ctx SimVecInverter へのポインタ
 * @return 機械角 [rad]（0〜2π）
 * @trace SPEC-VEC-018
 */
/* cppcheck-suppress constParameterCallback */
static float vec_read_rotor_angle_rad(void *ctx)
{
    const SimVecInverter *inv = (const SimVecInverter *)ctx;
    return sim_pmsm_get_angle_rad(&inv->pmsm);
}

/**
 * @brief HalVectorInverter::gate_shutdown の実装（ゲートを遮断し、電圧指令を 0 V にする）
 * @param ctx SimVecInverter へのポインタ
 * @trace SPEC-VEC-019
 */
static void vec_gate_shutdown(void *ctx)
{
    SimVecInverter *inv = (SimVecInverter *)ctx;
    sim_pmsm_open_gate(&inv->pmsm);
}

/**
 * @brief HalVectorInverter::poll_hw_trip の実装（仮想 PMSM にはハードウェアの遮断がないので、常に false を返す）
 * @param ctx 使わない
 * @return false
 */
static bool vec_poll_hw_trip(void *ctx)
{
    (void)ctx;
    return false;
}

void sim_vec_inverter_init(SimVecInverter *inv, const SimVecInverterConfig *cfg)
{
    sim_pmsm_init(&inv->pmsm, cfg);
}

void sim_vec_inverter_set_load_torque(SimVecInverter *inv, float load_nm)
{
    sim_pmsm_set_load_torque(&inv->pmsm, load_nm);
}

float sim_vec_inverter_get_load_torque(const SimVecInverter *inv)
{
    return inv->pmsm.load_nm;
}

void sim_vec_inverter_set_config(SimVecInverter *inv, const SimVecInverterConfig *cfg)
{
    sim_pmsm_set_config(&inv->pmsm, cfg);
}

SimVecInverterConfig sim_vec_inverter_get_config(const SimVecInverter *inv)
{
    return inv->pmsm.cfg;
}

bool sim_vec_inverter_is_gate_on(const SimVecInverter *inv)
{
    return inv->pmsm.gate_on;
}

SimVecMeasure sim_vec_inverter_measure(const SimVecInverter *inv)
{
    SimVecMeasure out;

    sim_pmsm_get_currents(&inv->pmsm, &out.iu_a, &out.iv_a, &out.iw_a);
    out.vu_v = inv->pmsm.vu_v;
    out.vv_v = inv->pmsm.vv_v;
    out.vw_v = inv->pmsm.vw_v;
    out.angle_rad = sim_pmsm_get_angle_rad(&inv->pmsm);
    out.speed_rad_s = inv->pmsm.speed_rad_s;
    out.torque_nm = sim_pmsm_torque_nm(&inv->pmsm);
    return out;
}

void sim_vec_inverter_step(SimVecInverter *inv, float dt_s)
{
    sim_pmsm_step(&inv->pmsm, dt_s);
}

HalVectorInverter sim_vec_inverter_as_hal(SimVecInverter *inv)
{
    HalVectorInverter hal;
    hal.set_phase_voltages = vec_set_phase_voltages;
    hal.read_phase_currents = vec_read_phase_currents;
    hal.read_rotor_angle_rad = vec_read_rotor_angle_rad;
    hal.gate_shutdown = vec_gate_shutdown;
    hal.poll_hw_trip = vec_poll_hw_trip;
    hal.ctx = inv;
    return hal;
}
