/**
 * @file app_vec.c
 * @brief [Application 層] ベクトル制御のインバータの実装
 *
 * Rust 版（inv_app::vector）と同じ順序で計算し、結果をビット単位で一致させる。
 */
#include "app_vec.h"

#include "lib_math.h"

/**
 * @brief 出力を停止し、ゲートを遮断する（STOP への遷移と過電流トリップで共用）
 * @param app アプリケーションコンテキスト
 * @trace SPEC-CMD-006 SPEC-PROT-003
 */
static void vec_app_shutdown_output(VecAppContext *app)
{
    app->voltage_v = 0.0f;
    app->ref_dq.d = 0.0f;
    app->ref_dq.q = 0.0f;
    app->voltage_dq = app->ref_dq;
    vec_inverter_io_shutdown(&app->io);
}

/**
 * @brief RUN 状態の処理（速度の目標のランプ → 速度制御 → 電流制御 → 三相の電圧指令）
 * @param app  アプリケーションコンテキスト
 * @param sc   今の電気角の正弦・余弦
 * @param dt_s 制御周期 [s]
 * @trace SPEC-CMD-003 SPEC-CMD-006 SPEC-VEC-009 SPEC-VEC-010 SPEC-VEC-012 SPEC-VEC-014
 */
static void vec_app_handle_run(VecAppContext *app, const VecSinCos *sc, float dt_s)
{
    const float ref_hz = vf_ramp_step(&app->ramp, dt_s);
    VecDq ref;
    VecDq v_dq;
    VecAlphaBeta v_ab;
    VecAbc v_abc;

    if (!app->run_cmd && (ref_hz <= 0.0f)) {
        app->state = INV_STATE_STOP;
        vec_app_shutdown_output(app);
        return;
    }

    ref.d = 0.0f;
    ref.q = vec_speed_pi(&app->vec, ref_hz, app->speed_hz, dt_s);
    v_dq = vec_current_pi(&app->vec, &ref, &app->current_dq, LIB_TWO_PI * app->speed_hz, dt_s);
    app->ref_dq = ref;
    app->voltage_dq = v_dq;
    app->voltage_v = vec_magnitude(&v_dq);
    v_ab = vec_inv_park(&v_dq, sc);
    v_abc = vec_inv_clarke(&v_ab);
    vec_inverter_io_output(&app->io, &v_abc);
}

void vec_app_init(VecAppContext *app, const VecInverterIo *io, const VfConfig *ramp_cfg,
                  const VecConfig *vec_cfg)
{
    app->io = *io;
    vf_init(&app->ramp, ramp_cfg);
    vec_init(&app->vec, vec_cfg);
    oc_filter_reset(&app->oc_filter);
    app->state = INV_STATE_STOP;
    app->run_cmd = false;
    app->speed_hz = 0.0f;
    app->elec_angle_rad = 0.0f;
    app->current_dq.d = 0.0f;
    app->current_dq.q = 0.0f;
    app->ref_dq = app->current_dq;
    app->voltage_dq = app->current_dq;
    app->current_a = 0.0f;
    app->voltage_v = 0.0f;
}

void vec_app_start(VecAppContext *app, float target_hz)
{
    if (app->state == INV_STATE_FAULT) {
        return;
    }
    app->run_cmd = true;
    vf_set_target(&app->ramp, target_hz);
}

void vec_app_stop(VecAppContext *app)
{
    app->run_cmd = false;
    vf_set_target(&app->ramp, 0.0f);
}

void vec_app_reset_fault(VecAppContext *app)
{
    if (app->state != INV_STATE_FAULT) {
        return;
    }
    vf_reset(&app->ramp);
    app->run_cmd = false;
    app->voltage_v = 0.0f;
    app->state = INV_STATE_STOP;
}

/* 制御周期処理（Doxygen コメントは app_vec.h の宣言に書く） */
void vec_app_tick(VecAppContext *app, float dt_s)
{
    /* FAULT 中も毎周期計測し、ハードウェア遮断の古い記録がリセット後に残らないようにする */
    const VecInverterInput in = vec_inverter_io_measure(&app->io);
    VecAlphaBeta i_ab;
    VecSinCos sc;
    bool overcurrent;

    app->speed_hz = vec_update_speed(&app->vec, in.mech_angle_rad, dt_s);
    app->elec_angle_rad = app->vec.cfg.pole_pairs * in.mech_angle_rad;
    sc = vec_sincos(app->elec_angle_rad);
    i_ab = vec_clarke(&in.current_a);
    app->current_dq = vec_park(&i_ab, &sc);
    app->current_a = vec_magnitude(&app->current_dq);

    /* 三相のどれか 1 つでも過電流なら、絶対値が最大の相も過電流 */
    overcurrent = vf_is_overcurrent(&app->ramp.cfg, in.current_a.u) ||
                  vf_is_overcurrent(&app->ramp.cfg, in.current_a.v) ||
                  vf_is_overcurrent(&app->ramp.cfg, in.current_a.w);

    /* 過電流保護は全状態に優先する（FAULT 中は判定を繰り返さない） */
    if (app->state != INV_STATE_FAULT) {
        /* 過電流が oc_trip_count 周期続いたときだけトリップし、ノイズでの誤トリップを防ぐ */
        const bool oc_tripped =
            oc_filter_update(&app->oc_filter, app->ramp.cfg.oc_trip_count, overcurrent);
        if (in.hw_tripped || oc_tripped) {
            app->state = INV_STATE_FAULT;
            app->run_cmd = false;
            vf_reset(&app->ramp);
            oc_filter_reset(&app->oc_filter);
            vec_app_shutdown_output(app);
            return;
        }
    }

    switch (app->state) {
    case INV_STATE_STOP:
        if (app->run_cmd) {
            /* 前の運転の積分項を消してから始める */
            vec_reset(&app->vec);
            app->state = INV_STATE_RUN;
            vec_app_handle_run(app, &sc, dt_s);
        }
        break;
    case INV_STATE_RUN:
        vec_app_handle_run(app, &sc, dt_s);
        break;
    case INV_STATE_FAULT:
    default:
        /* ゲート遮断を維持し、vec_app_reset_fault() を待つ */
        break;
    }
}

InvState vec_app_get_state(const VecAppContext *app)
{
    return app->state;
}

float vec_app_get_freq_hz(const VecAppContext *app)
{
    return vf_get_freq_hz(&app->ramp);
}

float vec_app_get_speed_hz(const VecAppContext *app)
{
    return app->speed_hz;
}

float vec_app_get_voltage_v(const VecAppContext *app)
{
    return app->voltage_v;
}

float vec_app_get_current_a(const VecAppContext *app)
{
    return app->current_a;
}

VecDq vec_app_get_current_dq(const VecAppContext *app)
{
    return app->current_dq;
}

VecDq vec_app_get_current_ref_dq(const VecAppContext *app)
{
    return app->ref_dq;
}

VecDq vec_app_get_voltage_dq(const VecAppContext *app)
{
    return app->voltage_dq;
}

float vec_app_get_elec_angle_rad(const VecAppContext *app)
{
    float angle = 0.0f;

    /* 範囲外と NaN は 0（lib_wrap_pi の商を int に収めるため） */
    if (lib_absf(app->elec_angle_rad) <= LIB_ANGLE_LIMIT_RAD) {
        angle = lib_wrap_pi(app->elec_angle_rad);
        if (angle < 0.0f) {
            angle += LIB_TWO_PI;
        }
    }
    return angle;
}

bool vec_app_get_run_cmd(const VecAppContext *app)
{
    return app->run_cmd;
}

unsigned int vec_app_get_oc_count(const VecAppContext *app)
{
    return oc_filter_get_count(&app->oc_filter);
}

const VecController *vec_app_get_controller(const VecAppContext *app)
{
    return &app->vec;
}

const VfController *vec_app_get_ramp(const VecAppContext *app)
{
    return &app->ramp;
}

ParamRange vec_app_get_param_range(const VecAppContext *app, VecParam id)
{
    return vec_get_param_range(&app->vec, id);
}

ParamResult vec_app_set_param(VecAppContext *app, VecParam id, float value)
{
    return vec_set_param(&app->vec, id, value, app->state == INV_STATE_STOP);
}

ParamResult vec_app_set_ramp_param(VecAppContext *app, VfParam id, float value)
{
    return vf_set_param(&app->ramp, id, value, app->state == INV_STATE_STOP);
}
