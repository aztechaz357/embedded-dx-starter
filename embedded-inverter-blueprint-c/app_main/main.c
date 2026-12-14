/**
 * @file main.c
 * @brief エントリポイント：DI（依存性注入）とシミュレーション実行のみ
 *
 * シナリオ（10 ms 周期 × 2.5 s）:
 * - t = 0.1 s : 50 Hz 運転指令（50 Hz/s で加速）
 * - t = 1.5 s : 負荷抵抗を 20 Ω → 5 Ω に急減 → 過電流 → FAULT ＆ ゲート遮断
 *
 * 出力: `time_s,state,freq_hz,voltage_v,current_a` の CSV（標準出力）
 *
 * 起動オプション（sim_options.h）:
 * - なし: 一気に計算して出力する（Rust 版と CSV がバイト単位で一致する）
 * - `--realtime [--duration <秒>]`: 制御周期ごとに実時間に合わせて 1 行ずつ出力する
 */
#include <stdio.h>

#include "app_state.h"
#include "sim_clock.h"
#include "sim_motor.h"
#include "sim_options.h"

#define SIM_START_STEP 10  /**< 0.1 s で運転開始 */
#define SIM_LOAD_STEP  150 /**< 1.5 s で負荷急変 */

/**
 * @brief シナリオを実行し、CSV を標準出力に出す
 *
 * 実時間モードでは、k 番目の周期を開始時刻 + k × 制御周期まで待ってから計算し、行ごとに flush する。
 * 出力先が閉じられたら（表示ツールの終了など）、そこで止める。
 *
 * @param argc 引数の数
 * @param argv 引数（sim_options.h を参照）
 * @return 0: 正常終了 / 2: 不正なオプション
 * @trace SPEC-SIM-002 SPEC-SIM-003 SPEC-SIM-005 SPEC-SIM-006
 */
int main(int argc, char *argv[])
{
    const VfConfig cfg = {
        .v_per_hz = 4.0f,
        .max_voltage_v = 200.0f,
        .accel_rate_hz_s = 50.0f,
        .oc_threshold_a = 15.0f,
    };
    const float dt = (float)SIM_DT_S;
    SimOptions opt;
    char err[160];
    SimMotor motor;
    HalInverter hal;
    AppContext app;
    long last_step;
    long k;
    double t0 = 0.0;

    switch (sim_parse_options(argc, (const char *const *)argv, &opt, err, sizeof err)) {
    case SIM_OPT_HELP:
        (void)fputs(sim_options_usage(), stdout);
        return 0;
    case SIM_OPT_ERROR:
        (void)fprintf(stderr, "sim_inv: %s\n%s", err, sim_options_usage());
        return 2;
    case SIM_OPT_OK:
    default:
        break;
    }
    last_step = sim_options_last_step(&opt);

    /* --- DI: Driver(sim) を HAL として App へ注入 --- */
    sim_motor_init(&motor, 20.0f, 0.5f);
    hal = sim_motor_as_hal(&motor);
    app_init(&app, &hal, &cfg);

    if (opt.realtime) {
        sim_clock_begin();
        t0 = sim_clock_now_s();
    }
    printf("time_s,state,freq_hz,voltage_v,current_a\n");
    for (k = 0; last_step == SIM_UNLIMITED_STEPS || k <= last_step; ++k) {
        const float t = (float)k * dt;

        if (opt.realtime) {
            sim_clock_sleep_until(t0 + (double)k * SIM_DT_S);
        }
        if (k == SIM_START_STEP) {
            app_start(&app, 50.0f);
        }
        if (k == SIM_LOAD_STEP) {
            sim_motor_set_resistance(&motor, 5.0f);
        }

        app_tick(&app, dt);
        printf("%.2f,%s,%.2f,%.2f,%.3f\n", t, app_state_name(app_get_state(&app)),
               app_get_freq_hz(&app), app_get_voltage_v(&app), app_get_current_a(&app));
        if (opt.realtime && (fflush(stdout) == EOF || ferror(stdout))) {
            break; /* 出力先が閉じられた */
        }

        sim_motor_step(&motor, dt);
    }
    if (opt.realtime) {
        sim_clock_end();
    }
    return 0;
}
