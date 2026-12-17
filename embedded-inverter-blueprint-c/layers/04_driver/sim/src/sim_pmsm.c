/**
 * @file sim_pmsm.c
 * @brief [ドライバ層] PC 用の仮想 PMSM の実装
 *
 * Rust 版（inv_driver_sim::pmsm）と同じ順序で計算し、結果をビット単位で一致させる。
 */
#include "sim_pmsm.h"

#include <math.h>

/** @brief 2π（float で表せる最も近い値） */
#define PMSM_TWO_PI 6.2831855f
/** @brief 1/√3 */
#define PMSM_INV_SQRT3 0.57735026f
/** @brief √3/2 */
#define PMSM_SQRT3_HALF 0.8660254f

/**
 * @brief 発生トルク \f$ \frac{3}{2} p \psi i_q \f$ [N·m]
 * @param m 仮想 PMSM
 * @return 発生トルク [N·m]
 */
static float pmsm_torque(const SimPmsm *m)
{
    return 1.5f * m->cfg.pole_pairs * m->cfg.flux_wb * m->iq_a;
}

void sim_pmsm_init(SimPmsm *m, const SimPmsmConfig *cfg)
{
    m->cfg = *cfg;
    m->id_a = 0.0f;
    m->iq_a = 0.0f;
    m->speed_rad_s = 0.0f;
    m->angle_rad = 0.0f;
    m->vu_v = 0.0f;
    m->vv_v = 0.0f;
    m->vw_v = 0.0f;
    m->load_nm = 0.0f;
    m->gate_on = false;
}

void sim_pmsm_set_load_torque(SimPmsm *m, float load_nm)
{
    m->load_nm = load_nm;
}

void sim_pmsm_step(SimPmsm *m, float dt_s)
{
    const float pole_pairs = m->cfg.pole_pairs;
    const float l_h = m->cfg.l_h;
    const float omega_e = pole_pairs * m->speed_rad_s;
    float load = 0.0f;
    float torque;

    if (!m->gate_on) {
        /* 還流ダイオードを通る電流は扱わず、ゲート遮断中は 0 A とする */
        m->id_a = 0.0f;
        m->iq_a = 0.0f;
    }
    torque = pmsm_torque(m);
    if (m->speed_rad_s > 0.0f) {
        load = m->load_nm;
    }

    if (m->gate_on) {
        const float theta_e = pole_pairs * m->angle_rad;
        const float s = sinf(theta_e);
        const float c = cosf(theta_e);
        const float alpha = ((2.0f * m->vu_v) - m->vv_v - m->vw_v) / 3.0f;
        const float beta = (m->vv_v - m->vw_v) * PMSM_INV_SQRT3;
        const float vd = (alpha * c) + (beta * s);
        const float vq = (beta * c) - (alpha * s);
        const float did_dt = ((vd - (m->cfg.r_ohm * m->id_a)) + (omega_e * l_h * m->iq_a)) / l_h;
        const float diq_dt =
            ((vq - (m->cfg.r_ohm * m->iq_a)) - (omega_e * ((l_h * m->id_a) + m->cfg.flux_wb))) /
            l_h;
        m->id_a += did_dt * dt_s;
        m->iq_a += diq_dt * dt_s;
    }

    m->angle_rad += m->speed_rad_s * dt_s;
    if (m->angle_rad >= PMSM_TWO_PI) {
        m->angle_rad -= PMSM_TWO_PI;
    } else if (m->angle_rad < 0.0f) {
        m->angle_rad += PMSM_TWO_PI;
    } else {
        /* 0〜2π の中なので、そのまま */
    }
    m->speed_rad_s +=
        ((torque - (m->cfg.friction_nms * m->speed_rad_s)) - load) / m->cfg.inertia_kgm2 * dt_s;
}

float sim_pmsm_torque_nm(const SimPmsm *m)
{
    return pmsm_torque(m);
}

/* ---- HAL アダプタ ---- */

/**
 * @brief HAL の set_phase_voltages：三相の電圧指令を記録し、ゲートを ON にする
 * @param ctx  SimPmsm へのポインタ
 * @param vu_v U 相の電圧指令 [V]
 * @param vv_v V 相の電圧指令 [V]
 * @param vw_v W 相の電圧指令 [V]
 * @trace SPEC-VEC-018
 */
static void pmsm_set_phase_voltages(void *ctx, float vu_v, float vv_v, float vw_v)
{
    SimPmsm *m = (SimPmsm *)ctx;
    m->vu_v = vu_v;
    m->vv_v = vv_v;
    m->vw_v = vw_v;
    m->gate_on = true;
}

/**
 * @brief HAL の read_phase_currents：dq 軸の電流を、機械角から三相の電流に戻して返す
 * @param ctx       SimPmsm へのポインタ
 * @param[out] iu_a U 相の電流 [A]
 * @param[out] iv_a V 相の電流 [A]
 * @param[out] iw_a W 相の電流 [A]
 * @trace SPEC-VEC-018
 */
/* cppcheck-suppress constParameterCallback */
static void pmsm_read_phase_currents(void *ctx, float *iu_a, float *iv_a, float *iw_a)
{
    const SimPmsm *m = (const SimPmsm *)ctx;
    const float theta_e = m->cfg.pole_pairs * m->angle_rad;
    const float s = sinf(theta_e);
    const float c = cosf(theta_e);
    const float alpha = (m->id_a * c) - (m->iq_a * s);
    const float beta = (m->id_a * s) + (m->iq_a * c);
    const float half_alpha = 0.5f * alpha;
    const float beta_part = PMSM_SQRT3_HALF * beta;
    *iu_a = alpha;
    *iv_a = -half_alpha + beta_part;
    *iw_a = -half_alpha - beta_part;
}

/**
 * @brief HAL の read_rotor_angle_rad：機械角を返す（位置センサの代わり）
 * @param ctx SimPmsm へのポインタ
 * @return 機械角 [rad]（0〜2π）
 * @trace SPEC-VEC-018
 */
/* cppcheck-suppress constParameterCallback */
static float pmsm_read_rotor_angle_rad(void *ctx)
{
    const SimPmsm *m = (const SimPmsm *)ctx;
    return m->angle_rad;
}

/**
 * @brief HAL の gate_shutdown：ゲートを遮断し、電圧指令を 0 V にする
 * @param ctx SimPmsm へのポインタ
 * @trace SPEC-VEC-019
 */
static void pmsm_gate_shutdown(void *ctx)
{
    SimPmsm *m = (SimPmsm *)ctx;
    m->gate_on = false;
    m->vu_v = 0.0f;
    m->vv_v = 0.0f;
    m->vw_v = 0.0f;
}

/**
 * @brief HAL の poll_hw_trip：仮想 PMSM にはハードウェアの遮断がないので、常に false を返す
 * @param ctx 使わない
 * @return false
 */
static bool pmsm_poll_hw_trip(void *ctx)
{
    (void)ctx;
    return false;
}

HalVectorInverter sim_pmsm_as_hal(SimPmsm *m)
{
    HalVectorInverter hal;
    hal.set_phase_voltages = pmsm_set_phase_voltages;
    hal.read_phase_currents = pmsm_read_phase_currents;
    hal.read_rotor_angle_rad = pmsm_read_rotor_angle_rad;
    hal.gate_shutdown = pmsm_gate_shutdown;
    hal.poll_hw_trip = pmsm_poll_hw_trip;
    hal.ctx = m;
    return hal;
}
