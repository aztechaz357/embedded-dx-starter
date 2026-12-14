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
 * - `--commands <ファイル>`: 上のシナリオの代わりに、時刻付きの指令ファイルを使う
 * - `--manual`: 実時間モードでシナリオを使わない
 *
 * 実時間モードでは、標準入力から指令（sim_command.h）を受け付け、次の制御周期の始めに反映する。
 */
#include <stdio.h>

#include "app_state.h"
#include "sim_clock.h"
#include "sim_command.h"
#include "sim_input.h"
#include "sim_motor.h"
#include "sim_options.h"

/** @brief 標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷抵抗を 5 Ω に急減） */
static SimTimedCommand g_scenario[] = {
    {10, {SIM_CMD_RUN, 50.0}},
    {150, {SIM_CMD_LOAD, 5.0}},
};

/**
 * @brief 使うシナリオを決める（標準シナリオ・指令ファイル・なし）
 * @param opt          起動オプション
 * @param[out] script  シナリオ
 * @return true: 決められた / false: 指令ファイルを読めなかった（理由は標準エラーに出す）
 * @trace SPEC-SIM-002 SPEC-SIM-008
 */
static bool load_scenario(const SimOptions *opt, SimScript *script)
{
    char err[200];
    FILE *fp;
    bool ok;

    script->next = 0U;
    script->owned = false;
    if (opt->manual) {
        script->items = NULL;
        script->count = 0U;
        return true;
    }
    if (opt->commands_path == NULL) {
        script->items = g_scenario;
        script->count = sizeof g_scenario / sizeof g_scenario[0];
        return true;
    }
    fp = fopen(opt->commands_path, "r");
    if (fp == NULL) {
        (void)fprintf(stderr, "sim_inv: 指令ファイルを開けません: %s\n", opt->commands_path);
        return false;
    }
    ok = sim_script_load(fp, SIM_DT_S, script, err, sizeof err);
    (void)fclose(fp);
    if (!ok) {
        (void)fprintf(stderr, "sim_inv: %s: %s\n", opt->commands_path, err);
    }
    return ok;
}

/**
 * @brief この周期に反映する指令（シナリオ、続けて標準入力）をすべて反映する
 * @param script   シナリオ
 * @param step     今の制御周期の番号
 * @param use_stdin true: 標準入力から届いた指令も反映する
 * @param app      アプリケーションコンテキスト
 * @param motor    モータのシミュレーション
 * @return true: 続ける / false: quit を受け取った
 * @trace SPEC-SIM-007
 */
static bool apply_commands(SimScript *script, long step, bool use_stdin, AppContext *app,
                           SimMotor *motor)
{
    const SimCommand *cmd;
    char line[SIM_INPUT_LINE];

    while ((cmd = sim_script_next(script, step)) != NULL) {
        if (cmd->kind == SIM_CMD_QUIT) {
            return false;
        }
        sim_command_apply(cmd, app, motor);
    }
    while (use_stdin && sim_input_poll(line, sizeof line)) {
        SimCommand in;
        char err[160];
        switch (sim_command_parse(line, &in, err, sizeof err)) {
        case SIM_CMD_PARSE_OK:
            if (in.kind == SIM_CMD_QUIT) {
                return false;
            }
            sim_command_apply(&in, app, motor);
            break;
        case SIM_CMD_PARSE_ERROR:
            (void)fprintf(stderr, "sim_inv: 指令を無視しました（%s）\n", err);
            break;
        case SIM_CMD_PARSE_EMPTY:
        default:
            break;
        }
    }
    return true;
}

/**
 * @brief シナリオを実行し、CSV を標準出力に出す
 *
 * 実時間モードでは、k 番目の周期を開始時刻 + k × 制御周期まで待ってから計算し、行ごとに flush する。
 * 出力先が閉じられたら（表示ツールの終了など）、そこで止める。
 *
 * @param argc 引数の数
 * @param argv 引数（sim_options.h を参照）
 * @return 0: 正常終了 / 2: 不正なオプション・読めない指令ファイル
 * @trace SPEC-SIM-002 SPEC-SIM-003 SPEC-SIM-005 SPEC-SIM-006 SPEC-SIM-007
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
    SimScript script;
    bool use_stdin = false;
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
    if (!load_scenario(&opt, &script)) {
        return 2;
    }

    /* --- DI: Driver(sim) を HAL として App へ注入 --- */
    sim_motor_init(&motor, 20.0f, 0.5f);
    hal = sim_motor_as_hal(&motor);
    app_init(&app, &hal, &cfg);

    if (opt.realtime) {
        use_stdin = sim_input_begin();
        sim_clock_begin();
        t0 = sim_clock_now_s();
    }
    printf("time_s,state,freq_hz,voltage_v,current_a\n");
    for (k = 0; last_step == SIM_UNLIMITED_STEPS || k <= last_step; ++k) {
        const float t = (float)k * dt;

        if (opt.realtime) {
            sim_clock_sleep_until(t0 + (double)k * SIM_DT_S);
        }
        if (!apply_commands(&script, k, use_stdin, &app, &motor)) {
            break; /* quit */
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
    sim_script_free(&script);
    return 0;
}
