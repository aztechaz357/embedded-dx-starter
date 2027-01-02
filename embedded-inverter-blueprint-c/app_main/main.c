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
 * `--control vector` では、仮想 PMSM をベクトル制御で動かす（制御は 100 µs ごと、CSV は 10 ms ごと）:
 * - t = 0.1 s : 50 Hz（電気角の周波数）の運転指令（速度の目標を 50 Hz/s で上げる）
 * - t = 1.5 s : 負荷トルクを 1 N·m にする → 速度が一度下がり、速度制御で 50 Hz に戻る
 *
 * このときの CSV は `time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a`
 * （freq_hz は速度の目標、voltage_v と current_a は電圧・電流ベクトルの大きさ）。
 *
 * 起動オプション（sim_options.h）:
 * - なし: 一気に計算して出力する（Rust 版と CSV がバイト単位で一致する）
 * - `--realtime [--duration <秒>]`: 制御周期ごとに実時間に合わせて 1 行ずつ出力する
 * - `--commands <ファイル>`: 上のシナリオの代わりに、時刻付きの指令ファイルを使う
 * - `--manual`: 実時間モードでシナリオを使わない
 * - `--control vf|vector`: 制御方式（既定は vf。vf の出力は今までと同じ）。停止中は、指令の `set control_mode` でも切り替えられる
 *
 * 実時間モードでは、標準入力から指令（sim_command.h）を受け付け、次の制御周期の始めに反映する。
 */
#include <stdio.h>

#include "app_state.h"
#include "app_vec.h"
#include "inverter_io.h"
#include "sim_clock.h"
#include "sim_command.h"
#include "sim_command_vec.h"
#include "sim_debug.h"
#include "sim_input.h"
#include "sim_inverter.h"
#include "sim_options.h"
#include "sim_target.h"
#include "sim_vec_inverter.h"
#include "sim_watch.h"

/** @brief 1 ms ごとに変数を出すときの、ベクトル制御の周期の数（1 ms ÷ 100 µs） */
#define SIM_WATCH_FAST_SUBSTEPS 10

/** @brief 標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷抵抗を 5 Ω に急減） */
static SimTimedCommand g_scenario[] = {
    {10, {SIM_CMD_RUN, 50.0, ""}},
    {150, {SIM_CMD_LOAD, 5.0, ""}},
};

/** @brief ベクトル制御の標準シナリオ（0.1 s で 50 Hz 運転、1.5 s で負荷トルクを 1 N·m に） */
static SimTimedCommand g_vec_scenario[] = {
    {10, {SIM_CMD_RUN, 50.0, ""}},
    {150, {SIM_CMD_TORQUE, 1.0, ""}},
};

/**
 * @brief 今の制御方式の CSV のヘッダを出す（始めと、制御方式を切り替えたとき）
 * @param target 制御方式
 * @trace SPEC-SIM-003 SPEC-VEC-017 SPEC-PARAM-013
 */
static void print_header(const SimTarget *target)
{
    if (target->control == SIM_CONTROL_VECTOR) {
        printf("time_s,state,freq_hz,voltage_v,current_a,speed_hz,id_a,iq_a\n");
    } else {
        printf("time_s,state,freq_hz,voltage_v,current_a\n");
    }
}

/**
 * @brief 指令 1 つを、選んだ制御方式のソフトとモータに反映する
 * @param cmd    指令
 * @param step   今の制御周期の番号
 * @param[in,out] target 反映する先
 * @param watch  選んだ変数（制御方式を切り替えたら、何も選んでいない状態に戻す）
 * @trace SPEC-SIM-007 SPEC-VEC-023 SPEC-PARAM-001 SPEC-PARAM-005 SPEC-PARAM-006 SPEC-PARAM-013
 */
static void apply_one(const SimCommand *cmd, long step, SimTarget *target, SimWatch *watch)
{
    const SimControl before = target->control;

    if (cmd->kind == SIM_CMD_DEBUG) {
        if (!sim_watch_execute(cmd->text, watch, stdout)) {
            sim_debug_execute(cmd->text, target, (double)step * SIM_DT_S, stdout);
        }
        if (target->control != before) {
            sim_watch_init(watch, target);
            print_header(target);
        }
    } else if (target->control == SIM_CONTROL_VECTOR) {
        sim_command_apply_vec(cmd, target->vapp, target->pmsm);
    } else if (!sim_command_apply(cmd, target->app, target->motor)) {
        (void)fprintf(stderr,
                      "sim_inv: 指令を無視しました（load の抵抗が大きすぎて、模擬モータの計算が"
                      "発散します: %g）\n",
                      cmd->value);
    } else {
        /* 反映した */
    }
}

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
    if ((opt->commands_path == NULL) && (opt->control == SIM_CONTROL_VECTOR)) {
        script->items = g_vec_scenario;
        script->count = sizeof g_vec_scenario / sizeof g_vec_scenario[0];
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
 * @param target   指令を反映する先
 * @param watch    選んだ変数
 * @return true: 続ける / false: quit を受け取った
 * @trace SPEC-SIM-007
 */
static bool apply_commands(SimScript *script, long step, bool use_stdin, SimTarget *target,
                           SimWatch *watch)
{
    const SimCommand *cmd;
    char line[SIM_INPUT_LINE];

    while ((cmd = sim_script_next(script, step)) != NULL) {
        if (cmd->kind == SIM_CMD_QUIT) {
            return false;
        }
        apply_one(cmd, step, target, watch);
    }
    while (use_stdin && sim_input_poll(line, sizeof line)) {
        SimCommand in;
        char err[160];
        switch (sim_command_parse(line, &in, err, sizeof err)) {
        case SIM_CMD_PARSE_OK:
            if (in.kind == SIM_CMD_QUIT) {
                return false;
            }
            apply_one(&in, step, target, watch);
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
 * @brief ベクトル制御で 1 行分（10 ms）を計算し、最初の制御周期の後に CSV の 1 行を出す
 *
 * 100 µs の制御周期を SIM_VEC_SUBSTEPS 回くり返す。各周期は、制御（vec_app_tick）→ 仮想 PMSM を 1 ステップ進める の順。
 * 行の値は、V/f 制御と同じく、その時刻の制御周期を計算した直後の値とする。
 *
 * @param t      行の時刻 [s]
 * @param target ベクトル制御のソフトと仮想 PMSM
 * @param watch  選んだ変数（1 ms ごとなら、行の間にも出す）
 * @trace SPEC-VEC-010 SPEC-VEC-017 SPEC-VEC-018 SPEC-PARAM-011
 */
static void run_vector_row(float t, const SimTarget *target, const SimWatch *watch)
{
    VecAppContext *vapp = target->vapp;
    const float vdt = (float)SIM_VEC_DT_S;
    int j;

    for (j = 0; j < SIM_VEC_SUBSTEPS; ++j) {
        vec_app_tick(vapp, vdt);
        if (j == 0) {
            const VecDq i = vec_app_get_current_dq(vapp);
            printf("%.2f,%s,%.2f,%.2f,%.3f,%.2f,%.3f,%.3f\n", t,
                   app_state_name(vec_app_get_state(vapp)), vec_app_get_freq_hz(vapp),
                   vec_app_get_voltage_v(vapp), vec_app_get_current_a(vapp),
                   vec_app_get_speed_hz(vapp), i.d, i.q);
        }
        if ((j == 0) || (watch->fast && ((j % SIM_WATCH_FAST_SUBSTEPS) == 0))) {
            sim_watch_print(watch, (double)t + ((double)j * SIM_VEC_DT_S), stdout);
        }
        sim_vec_inverter_step(target->pmsm, vdt);
    }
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
 * @trace SPEC-SIM-002 SPEC-SIM-003 SPEC-SIM-005 SPEC-SIM-006 SPEC-SIM-007 SPEC-VEC-015 SPEC-VEC-017
 */
int main(int argc, char *argv[])
{
    const VfConfig cfg = {
        .v_per_hz = 4.0f,
        .max_voltage_v = 200.0f,
        .accel_rate_hz_s = 50.0f,
        .oc_threshold_a = 15.0f,
        .oc_trip_count = OC_TRIP_COUNT,
    };
    const VecConfig vec_cfg = {
        .current_kp = 6.0f,
        .current_ki = 600.0f,
        .speed_kp = 0.8f,
        .speed_ki = 5.0f,
        .iq_max_a = 10.0f,
        .max_voltage_v = 200.0f,
        .l_h = 0.005f,
        .flux_wb = 0.2f,
        .pole_pairs = 2.0f,
    };
    const SimVecInverterConfig pmsm_cfg = {
        .r_ohm = 0.5f,
        .l_h = 0.005f,
        .flux_wb = 0.2f,
        .inertia_kgm2 = 0.005f,
        .friction_nms = 0.001f,
        .pole_pairs = 2.0f,
    };
    const float dt = (float)SIM_DT_S;
    SimOptions opt;
    char err[160];
    SimInverter motor;
    SimScript script;
    bool use_stdin = false;
    HalInverter hal;
    InverterIo io;
    AppContext app;
    SimVecInverter pmsm;
    HalVectorInverter vhal;
    VecInverterIo vio;
    VecAppContext vapp;
    SimTarget target;
    SimWatch watch;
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

    /* --- DI: HAL の実装（模擬インバータ）→ Middleware 層の入出力 → App の順につなぐ --- */
    sim_inverter_init(&motor, 20.0f, 0.5f);
    hal = sim_inverter_as_hal(&motor);
    inverter_io_init(&io, &hal);
    app_init(&app, &io, &cfg);
    sim_vec_inverter_init(&pmsm, &pmsm_cfg);
    vhal = sim_vec_inverter_as_hal(&pmsm);
    vec_inverter_io_init(&vio, &vhal);
    vec_app_init(&vapp, &vio, &cfg, &vec_cfg);
    target.control = opt.control;
    target.app = &app;
    target.motor = &motor;
    target.vapp = &vapp;
    target.pmsm = &pmsm;
    target.pmsm_base = &pmsm_cfg;
    sim_watch_init(&watch, &target);

    if (opt.realtime) {
        use_stdin = sim_input_begin();
        sim_clock_begin();
        t0 = sim_clock_now_s();
    }
    print_header(&target);
    for (k = 0; last_step == SIM_UNLIMITED_STEPS || k <= last_step; ++k) {
        const float t = (float)k * dt;

        if (opt.realtime) {
            sim_clock_sleep_until(t0 + (double)k * SIM_DT_S);
        }
        if (!apply_commands(&script, k, use_stdin, &target, &watch)) {
            break; /* quit */
        }

        if (target.control == SIM_CONTROL_VECTOR) {
            run_vector_row(t, &target, &watch);
        } else {
            app_tick(&app, dt);
            printf("%.2f,%s,%.2f,%.2f,%.3f\n", t, app_state_name(app_get_state(&app)),
                   app_get_freq_hz(&app), app_get_voltage_v(&app), app_get_current_a(&app));
            sim_watch_print(&watch, (double)t, stdout);
        }
        if (opt.realtime && (fflush(stdout) == EOF || ferror(stdout))) {
            break; /* 出力先が閉じられた */
        }

        if (target.control != SIM_CONTROL_VECTOR) {
            sim_inverter_step(&motor, dt);
        }
    }
    if (opt.realtime) {
        sim_clock_end();
    }
    sim_script_free(&script);
    return 0;
}
