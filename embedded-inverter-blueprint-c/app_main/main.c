/**
 * @file main.c
 * @brief エントリポイント：DI（依存性注入）とシミュレーション実行のみ
 *
 * シナリオ（10 ms 周期 × 2.5 s）:
 * - t = 0.1 s : 50 Hz 運転指令（50 Hz/s で加速）
 * - t = 1.5 s : 負荷抵抗を 20 Ω → 5 Ω に急減 → 過電流 → FAULT ＆ ゲート遮断
 *
 * 出力: `time_s,state,freq_hz,voltage_v,current_a` の CSV（標準出力）
 */
#include <stdio.h>

#include "app_state.h"
#include "sim_motor.h"

#define SIM_DT_S       0.01f /**< 制御周期 [s] */
#define SIM_STEPS      250   /**< 2.5 s / 10 ms */
#define SIM_START_STEP 10    /**< 0.1 s で運転開始 */
#define SIM_LOAD_STEP  150   /**< 1.5 s で負荷急変 */

/**
 * @brief 標準シナリオを実行し、CSV を標準出力に出す
 * @trace SPEC-SIM-002 SPEC-SIM-003
 */
int main(void)
{
    const VfConfig cfg = {
        .v_per_hz = 4.0f,
        .max_voltage_v = 200.0f,
        .accel_rate_hz_s = 50.0f,
        .oc_threshold_a = 15.0f,
    };
    SimMotor motor;
    HalInverter hal;
    AppContext app;
    int k;

    /* --- DI: Driver(sim) を HAL として App へ注入 --- */
    sim_motor_init(&motor, 20.0f, 0.5f);
    hal = sim_motor_as_hal(&motor);
    app_init(&app, &hal, &cfg);

    printf("time_s,state,freq_hz,voltage_v,current_a\n");
    for (k = 0; k <= SIM_STEPS; ++k) {
        const float t = (float)k * SIM_DT_S;

        if (k == SIM_START_STEP) {
            app_start(&app, 50.0f);
        }
        if (k == SIM_LOAD_STEP) {
            sim_motor_set_resistance(&motor, 5.0f);
        }

        app_tick(&app, SIM_DT_S);
        printf("%.2f,%s,%.2f,%.2f,%.3f\n", t, app_state_name(app_get_state(&app)),
               app_get_freq_hz(&app), app_get_voltage_v(&app), app_get_current_a(&app));

        sim_motor_step(&motor, SIM_DT_S);
    }
    return 0;
}
