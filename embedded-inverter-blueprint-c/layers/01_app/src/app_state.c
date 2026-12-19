/**
 * @file app_state.c
 * @brief [Application 層] インバータ状態遷移・制御ループ統括の実装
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
 * @brief RUN 状態の処理（ランプ → V/f 出力 → 0 Hz 到達で STOP）
 *
 * 停止指令中に周波数が 0 Hz まで下がったら STOP に遷移してゲートを遮断し、この周期は PWM を出さない。
 *
 * @param app  Application 層のコンテキスト
 * @param dt_s 制御周期 [s]
 * @trace SPEC-CMD-003 SPEC-CMD-006 SPEC-VF-004
 */
static void app_handle_run(AppContext *app, float dt_s)
{
    float freq_hz;

    freq_hz = vf_ramp_step(&app->vf, dt_s);

    if (!app->run_cmd && (freq_hz <= 0.0f)) {
        app->state = INV_STATE_STOP;
        app_shutdown_output(app);
        return;
    }

    app->voltage_v = vf_calc_voltage(&app->vf.cfg, freq_hz);
    inverter_io_output(&app->io, app->voltage_v, freq_hz);
}

void app_init(AppContext *app, const InverterIo *io, const VfConfig *cfg)
{
    app->io = *io;
    vf_init(&app->vf, cfg);
    oc_filter_reset(&app->oc_filter);
    app->state = INV_STATE_STOP;
    app->run_cmd = false;
    app->current_a = 0.0f;
    app->voltage_v = 0.0f;
}

void app_start(AppContext *app, float target_hz)
{
    if (app->state == INV_STATE_FAULT) {
        return;
    }
    app->run_cmd = true;
    vf_set_target(&app->vf, target_hz);
}

void app_stop(AppContext *app)
{
    app->run_cmd = false;
    vf_set_target(&app->vf, 0.0f);
}

void app_reset_fault(AppContext *app)
{
    if (app->state != INV_STATE_FAULT) {
        return;
    }
    vf_reset(&app->vf);
    app->run_cmd = false;
    app->voltage_v = 0.0f;
    app->state = INV_STATE_STOP;
}

ParamResult app_set_param(AppContext *app, VfParam id, float value)
{
    return vf_set_param(&app->vf, id, value, app->state == INV_STATE_STOP);
}

float app_get_param(const AppContext *app, VfParam id)
{
    return vf_get_param(&app->vf, id);
}

ParamRange app_get_param_range(const AppContext *app, VfParam id)
{
    return vf_get_param_range(&app->vf, id);
}

void app_protect(AppContext *app)
{
    /* FAULT 中も毎回計測し、ハードウェア遮断の古い記録がリセット後に残らないようにする */
    const InverterInput in = inverter_io_measure(&app->io);

    app->current_a = in.current_a;

    /* FAULT 中は判定を繰り返さない */
    if (app->state != INV_STATE_FAULT) {
        /* 過電流が oc_trip_count 回続いたときだけトリップし、ノイズでの誤トリップを防ぐ */
        const bool oc_tripped = oc_filter_update(&app->oc_filter, app->vf.cfg.oc_trip_count,
                                                 vf_is_overcurrent(&app->vf.cfg, app->current_a));
        if (in.hw_tripped || oc_tripped) {
            app->state = INV_STATE_FAULT;
            app->run_cmd = false;
            vf_reset(&app->vf);
            oc_filter_reset(&app->oc_filter);
            app_shutdown_output(app);
        }
    }
}

void app_control(AppContext *app, float dt_s)
{
    switch (app->state) {
    case INV_STATE_STOP:
        if (app->run_cmd) {
            app->state = INV_STATE_RUN;
            app_handle_run(app, dt_s);
        }
        break;
    case INV_STATE_RUN:
        app_handle_run(app, dt_s);
        break;
    case INV_STATE_FAULT:
    default:
        /* ゲート遮断を維持し、app_reset_fault() を待つ */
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
    return app->state;
}

float app_get_freq_hz(const AppContext *app)
{
    return vf_get_freq_hz(&app->vf);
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
    return vf_get_target_hz(&app->vf);
}

bool app_get_run_cmd(const AppContext *app)
{
    return app->run_cmd;
}

unsigned int app_get_oc_count(const AppContext *app)
{
    return oc_filter_get_count(&app->oc_filter);
}

const char *app_state_name(InvState state)
{
    switch (state) {
    case INV_STATE_STOP:
        return "STOP";
    case INV_STATE_RUN:
        return "RUN";
    case INV_STATE_FAULT:
        return "FAULT";
    default:
        return "UNKNOWN";
    }
}
