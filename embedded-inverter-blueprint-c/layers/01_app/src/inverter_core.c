/**
 * @file inverter_core.c
 * @brief [Application 層] 制御方式に共通の本体（状態遷移・保護・運転指令）の実装
 */
#include "inverter_core.h"

void inv_core_init(InverterCore *core, const VfConfig *cfg)
{
    vf_init(&core->ramp, cfg);
    oc_filter_reset(&core->oc_filter);
    core->state = INV_STATE_STOP;
    core->run_cmd = false;
}

void inv_core_start(InverterCore *core, float target_hz)
{
    if (core->state == INV_STATE_FAULT) {
        return;
    }
    core->run_cmd = true;
    vf_set_target(&core->ramp, target_hz);
}

void inv_core_stop(InverterCore *core)
{
    core->run_cmd = false;
    vf_set_target(&core->ramp, 0.0f);
}

void inv_core_reset_fault(InverterCore *core)
{
    if (core->state != INV_STATE_FAULT) {
        return;
    }
    vf_reset(&core->ramp);
    core->run_cmd = false;
    core->state = INV_STATE_STOP;
}

bool inv_core_protect(InverterCore *core, bool overcurrent, bool hw_tripped)
{
    bool tripped = false;

    /* FAULT 中は判定を繰り返さない */
    if (core->state != INV_STATE_FAULT) {
        /* 過電流が oc_trip_count 回続いたときだけトリップし、ノイズでの誤トリップを防ぐ */
        const bool oc_tripped =
            oc_filter_update(&core->oc_filter, core->ramp.cfg.oc_trip_count, overcurrent);
        if (hw_tripped || oc_tripped) {
            core->state = INV_STATE_FAULT;
            core->run_cmd = false;
            vf_reset(&core->ramp);
            oc_filter_reset(&core->oc_filter);
            tripped = true;
        }
    }
    return tripped;
}

InvStep inv_core_step(InverterCore *core, float dt_s)
{
    InvStep step = INV_STEP_IDLE;

    switch (core->state) {
    case INV_STATE_STOP:
        if (core->run_cmd) {
            core->state = INV_STATE_RUN;
            (void)vf_ramp_step(&core->ramp, dt_s);
            step = INV_STEP_START;
        }
        break;
    case INV_STATE_RUN: {
        const float freq_hz = vf_ramp_step(&core->ramp, dt_s);
        if (!core->run_cmd && (freq_hz <= 0.0f)) {
            core->state = INV_STATE_STOP;
            step = INV_STEP_SHUTDOWN;
        } else {
            step = INV_STEP_OUTPUT;
        }
        break;
    }
    case INV_STATE_FAULT:
    default:
        /* ゲート遮断を維持し、inv_core_reset_fault() を待つ */
        break;
    }
    return step;
}

bool inv_core_is_stopped(const InverterCore *core)
{
    return core->state == INV_STATE_STOP;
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
