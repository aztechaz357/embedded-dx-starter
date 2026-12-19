/**
 * @file control_task.c
 * @brief [Application 層] タイマ割り込みによる制御周期と、共有データの保護の実装
 */
#include "control_task.h"

/**
 * @brief 計測結果を、まだ計測していない状態に戻す
 * @param task 制御周期の処理
 * @trace SPEC-TASK-002
 */
static void clear_timing(ControlTask *task)
{
    task->last_count = 0U;
    task->has_last = false;
    task->has_interval = false;
    task->timing.interval_min = ~0U;
    task->timing.interval_max = 0U;
    task->timing.deviation_max = 0U;
    task->timing.exec_max = 0U;
}

/**
 * @brief 前回の割り込みからの間隔と、設定した周期とのずれを更新する
 * @param task 制御周期の処理
 * @param now  今回の割り込みに入った時刻 [カウント]
 * @trace SPEC-TASK-002
 */
static void update_interval(ControlTask *task, unsigned int now)
{
    ControlTiming *timing = &task->timing;

    if (task->has_last) {
        /* 符号なしの引き算なので、カウンタが一周しても正しい */
        const unsigned int interval = now - task->last_count;
        const unsigned int deviation = (interval > task->period_count)
                                           ? (interval - task->period_count)
                                           : (task->period_count - interval);

        if (interval < timing->interval_min) {
            timing->interval_min = interval;
        }
        if (interval > timing->interval_max) {
            timing->interval_max = interval;
        }
        if (deviation > timing->deviation_max) {
            timing->deviation_max = deviation;
        }
        task->has_interval = true;
    }
    task->last_count = now;
    task->has_last = true;
}

/**
 * @brief 処理時間の最大を更新する
 * @param task    制御周期の処理
 * @param entered 処理を始めた時刻 [カウント]
 * @trace SPEC-TASK-002
 */
static void update_exec(ControlTask *task, unsigned int entered)
{
    const unsigned int exec = task->port.now() - entered;

    if (exec > task->timing.exec_max) {
        task->timing.exec_max = exec;
    }
}

void control_task_init(ControlTask *task, const ControlPort *port, const InverterIo *io,
                       const VfConfig *cfg, float dt_s, unsigned int period_count)
{
    task->port = *port;
    app_init(&task->app, io, cfg);
    task->dt_s = dt_s;
    task->period_count = period_count;
    clear_timing(task);
}

void control_task_on_timer(ControlTask *task)
{
    const unsigned int entered = task->port.now();
    const unsigned int saved = task->port.lock();

    update_interval(task, entered);
    app_tick(&task->app, task->dt_s);
    update_exec(task, entered);
    task->port.unlock(saved);
}

void control_task_on_protect(ControlTask *task)
{
    const unsigned int saved = task->port.lock();

    app_protect(&task->app);
    task->port.unlock(saved);
}

void control_task_on_control(ControlTask *task)
{
    const unsigned int entered = task->port.now();
    const unsigned int saved = task->port.lock();

    update_interval(task, entered);
    app_control(&task->app, task->dt_s);
    update_exec(task, entered);
    task->port.unlock(saved);
}

void control_task_start(ControlTask *task, float target_hz)
{
    const unsigned int saved = task->port.lock();

    app_start(&task->app, target_hz);
    task->port.unlock(saved);
}

void control_task_stop(ControlTask *task)
{
    const unsigned int saved = task->port.lock();

    app_stop(&task->app);
    task->port.unlock(saved);
}

void control_task_reset_fault(ControlTask *task)
{
    const unsigned int saved = task->port.lock();

    app_reset_fault(&task->app);
    task->port.unlock(saved);
}

ParamResult control_task_set_param(ControlTask *task, VfParam id, float value)
{
    const unsigned int saved = task->port.lock();
    const ParamResult result = app_set_param(&task->app, id, value);

    task->port.unlock(saved);
    return result;
}

float control_task_get_param(const ControlTask *task, VfParam id)
{
    const unsigned int saved = task->port.lock();
    const float value = app_get_param(&task->app, id);

    task->port.unlock(saved);
    return value;
}

ParamRange control_task_get_param_range(const ControlTask *task, VfParam id)
{
    const unsigned int saved = task->port.lock();
    const ParamRange range = app_get_param_range(&task->app, id);

    task->port.unlock(saved);
    return range;
}

ControlStatus control_task_get_status(const ControlTask *task)
{
    ControlStatus status;
    const unsigned int saved = task->port.lock();

    status.state = app_get_state(&task->app);
    status.freq_hz = app_get_freq_hz(&task->app);
    status.voltage_v = app_get_voltage_v(&task->app);
    status.current_a = app_get_current_a(&task->app);
    status.target_hz = app_get_target_hz(&task->app);
    status.run_cmd = app_get_run_cmd(&task->app);
    status.oc_count = app_get_oc_count(&task->app);
    task->port.unlock(saved);
    return status;
}

bool control_task_get_timing(const ControlTask *task, ControlTiming *timing)
{
    const unsigned int saved = task->port.lock();
    const bool measured = task->has_interval;

    if (measured) {
        *timing = task->timing;
    }
    task->port.unlock(saved);
    return measured;
}

void control_task_reset_timing(ControlTask *task)
{
    const unsigned int saved = task->port.lock();

    clear_timing(task);
    task->port.unlock(saved);
}
