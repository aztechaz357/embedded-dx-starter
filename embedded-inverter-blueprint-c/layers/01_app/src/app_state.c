/**
 * @file app_state.c
 * @brief [Application 層] V/f 制御のインバータの実装（状態遷移と保護は inverter_core）
 */
#include "app_state.h"

/**
 * @brief 出力を停止し、ゲートを遮断する
 *
 * 電圧の記録を 0 V にしてからゲートを遮断する（STOP への遷移と過電流トリップで共用）。
 *
 * @param app Application 層のコンテキスト（io が設定済みであること）
 * @trace SPEC-CMD-006 SPEC-PROT-003
 */
static void app_shutdown_output(AppContext *app)
{
    app->voltage_v = 0.0f;
    inverter_io_shutdown(&app->io);
}

/**
 * @brief 今の周波数に比例した電圧を計算して指令する
 * @param app Application 層のコンテキスト
 * @trace SPEC-CMD-003 SPEC-VF-004
 */
static void app_output(AppContext *app)
{
    const float freq_hz = vf_get_freq_hz(&app->core.ramp);

    app->voltage_v = vf_calc_voltage(&app->core.ramp.cfg, freq_hz);
    inverter_io_output(&app->io, app->voltage_v, freq_hz);
}

void app_init(AppContext *app, const InverterIo *io, const VfConfig *cfg)
{
    app->io = *io;
    inv_core_init(&app->core, cfg);
    app->current_a = 0.0f;
    app->voltage_v = 0.0f;
}

void app_start(AppContext *app, float target_hz)
{
    inv_core_start(&app->core, target_hz);
}

void app_stop(AppContext *app)
{
    inv_core_stop(&app->core);
}

void app_reset_fault(AppContext *app)
{
    /* 電圧の記録は、FAULT になったときに 0 V にしてある */
    inv_core_reset_fault(&app->core);
}

ParamResult app_set_param(AppContext *app, VfParam id, float value)
{
    return vf_set_param(&app->core.ramp, id, value, inv_core_is_stopped(&app->core));
}

float app_get_param(const AppContext *app, VfParam id)
{
    return vf_get_param(&app->core.ramp, id);
}

ParamRange app_get_param_range(const AppContext *app, VfParam id)
{
    return vf_get_param_range(&app->core.ramp, id);
}

void app_protect(AppContext *app)
{
    /* FAULT 中も毎回計測し、ハードウェア遮断の古い記録がリセット後に残らないようにする */
    const InverterInput in = inverter_io_measure(&app->io);

    app->current_a = in.current_a;

    if (inv_core_protect(&app->core, vf_is_overcurrent(&app->core.ramp.cfg, in.current_a),
                         in.hw_tripped)) {
        app_shutdown_output(app);
    }
}

void app_control(AppContext *app, float dt_s)
{
    switch (inv_core_step(&app->core, dt_s)) {
    case INV_STEP_START:
    case INV_STEP_OUTPUT:
        app_output(app);
        break;
    case INV_STEP_SHUTDOWN:
        app_shutdown_output(app);
        break;
    case INV_STEP_IDLE:
    default:
        /* STOP か FAULT。ゲート遮断を維持する */
        break;
    }
}

void app_tick(AppContext *app, float dt_s)
{
    /* 過電流保護は全状態に優先する。トリップした周期は FAULT なので、app_control は出力しない */
    app_protect(app);
    app_control(app, dt_s);
}

InvState app_get_state(const AppContext *app)
{
    return app->core.state;
}

float app_get_freq_hz(const AppContext *app)
{
    return vf_get_freq_hz(&app->core.ramp);
}

float app_get_voltage_v(const AppContext *app)
{
    return app->voltage_v;
}

float app_get_current_a(const AppContext *app)
{
    return app->current_a;
}

float app_get_target_hz(const AppContext *app)
{
    return vf_get_target_hz(&app->core.ramp);
}

bool app_get_run_cmd(const AppContext *app)
{
    return app->core.run_cmd;
}

unsigned int app_get_oc_count(const AppContext *app)
{
    return oc_filter_get_count(&app->core.oc_filter);
}
