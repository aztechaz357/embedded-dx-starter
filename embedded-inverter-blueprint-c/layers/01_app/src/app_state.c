/**
 * @file app_state.c
 * @brief [アプリ層] インバータ状態遷移・制御ループ統括の実装
 */
#include "app_state.h"

/**
 * @brief 出力を停止し、ゲートを遮断する
 *
 * 電圧の記録を 0 V にしてから HAL の gate_shutdown を呼ぶ（STOP への遷移と過電流トリップで共用）。
 *
 * @param app アプリ層のコンテキスト（hal が設定済みであること）
 * @trace SPEC-CMD-006 SPEC-PROT-003
 */
static void app_shutdown_output(AppContext *app)
{
    app->voltage_v = 0.0f;
    app->hal->gate_shutdown(app->hal->ctx);
}

/**
 * @brief RUN 状態の処理（ランプ → V/f 出力 → 0 Hz 到達で STOP）
 *
 * 停止指令中に周波数が 0 Hz まで下がったら STOP に遷移してゲートを遮断し、この周期は PWM を出さない。
 *
 * @param app  アプリ層のコンテキスト
 * @param dt_s 制御周期 [s]
 * @trace SPEC-CMD-003 SPEC-CMD-006 SPEC-VF-004
 */
static void app_handle_run(AppContext *app, float dt_s)
{
    float freq_hz;

    freq_hz = vf_ramp_step(&app->vf, dt_s);

    if (!app->run_cmd && freq_hz <= 0.0f) {
        app->state = INV_STATE_STOP;
        app_shutdown_output(app);
        return;
    }

    app->voltage_v = vf_calc_voltage(&app->vf.cfg, freq_hz);
    app->hal->set_pwm_voltage(app->hal->ctx, app->voltage_v, freq_hz);
}

void app_init(AppContext *app, const HalInverter *hal, const VfConfig *cfg)
{
    app->hal = hal;
    vf_init(&app->vf, cfg);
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

/**
 * @brief 制御周期処理
 *
 * ### シーケンス図
 * @mermaid
 * sequenceDiagram
 *     participant Main as main (10ms周期)
 *     participant App as App層 app_tick
 *     participant VF as Middleware層 control_vf
 *     participant HAL as HAL (注入された Driver)
 *     Main->>App: app_tick(dt)
 *     App->>HAL: read_current_a()
 *     HAL-->>App: current_a
 *     App->>VF: vf_is_overcurrent(current_a)
 *     alt 過電流 (最優先)
 *         App->>HAL: gate_shutdown()
 *         Note over App: state = FAULT
 *     else RUN 状態
 *         App->>VF: vf_ramp_step(dt)
 *         VF-->>App: freq_hz
 *         alt 停止指令かつ 0 Hz 到達
 *             App->>HAL: gate_shutdown()
 *             Note over App: state = STOP
 *         else 運転継続
 *             App->>VF: vf_calc_voltage(freq_hz)
 *             VF-->>App: voltage_v
 *             App->>HAL: set_pwm_voltage(voltage_v, freq_hz)
 *         end
 *     end
 * @endmermaid
 */
void app_tick(AppContext *app, float dt_s)
{
    app->current_a = app->hal->read_current_a(app->hal->ctx);

    /* 過電流保護は全状態に優先する */
    if (app->state != INV_STATE_FAULT && vf_is_overcurrent(&app->vf.cfg, app->current_a)) {
        app->state = INV_STATE_FAULT;
        app->run_cmd = false;
        vf_reset(&app->vf);
        app_shutdown_output(app);
        return;
    }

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
