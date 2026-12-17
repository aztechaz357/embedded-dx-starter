/**
 * @file sim_options.c
 * @brief sim_inv の起動オプションの解析（sim_options.h を参照）
 */
#include "sim_options.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief エラーの理由を書き込み、SIM_OPT_ERROR を返す
 * @param err    書き込み先（NULL 可）
 * @param errlen 書き込み先の大きさ [byte]
 * @param msg    理由
 * @param arg    理由に添える引数（NULL 可）
 * @return SIM_OPT_ERROR
 */
static SimOptResult fail(char *err, size_t errlen, const char *msg, const char *arg)
{
    if (err != NULL && errlen > 0U) {
        (void)snprintf(err, errlen, "%s%s%s", msg, (arg != NULL) ? ": " : "",
                       (arg != NULL) ? arg : "");
    }
    return SIM_OPT_ERROR;
}

/**
 * @brief 実行時間の文字列を数値にする
 * @param text 文字列
 * @param[out] value 数値 [s]
 * @return true: 0 以上の有限の数として読めた
 */
static bool parse_duration(const char *text, double *value)
{
    char *end = NULL;
    double v;

    if (text == NULL || *text == '\0') {
        return false;
    }
    v = strtod(text, &end);
    if (end == text || *end != '\0' || !isfinite(v) || v < 0.0) {
        return false;
    }
    *value = v;
    return true;
}

SimOptResult sim_parse_options(int argc, const char *const argv[], SimOptions *out, char *err,
                               size_t errlen)
{
    static const char kDurationEq[] = "--duration=";
    static const char kCommandsEq[] = "--commands=";
    static const char kControlEq[] = "--control=";
    bool has_duration = false;
    int i;

    out->realtime = false;
    out->duration_s = SIM_DEFAULT_DURATION_S;
    out->commands_path = NULL;
    out->manual = false;
    out->control = SIM_CONTROL_VF;
    if (err != NULL && errlen > 0U) {
        err[0] = '\0';
    }

    for (i = 1; i < argc; ++i) {
        const char *a = argv[i];
        const char *value = NULL;

        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            return SIM_OPT_HELP;
        } else if (strcmp(a, "--realtime") == 0) {
            out->realtime = true;
            continue;
        } else if (strcmp(a, "--manual") == 0) {
            out->manual = true;
            continue;
        } else if (strcmp(a, "--commands") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                return fail(err, errlen, "--commands にファイルがありません", NULL);
            }
            out->commands_path = argv[++i];
            continue;
        } else if (strncmp(a, kCommandsEq, sizeof kCommandsEq - 1U) == 0) {
            out->commands_path = a + (sizeof kCommandsEq - 1U);
            if (*out->commands_path == '\0') {
                return fail(err, errlen, "--commands にファイルがありません", NULL);
            }
            continue;
        } else if ((strcmp(a, "--control") == 0) ||
                   (strncmp(a, kControlEq, sizeof kControlEq - 1U) == 0)) {
            const char *name = NULL;
            if (a[sizeof kControlEq - 2U] == '=') {
                name = a + (sizeof kControlEq - 1U);
            } else if (i + 1 < argc) {
                name = argv[++i];
            } else {
                return fail(err, errlen, "--control に制御方式（vf か vector）がありません", NULL);
            }
            if (strcmp(name, "vf") == 0) {
                out->control = SIM_CONTROL_VF;
            } else if (strcmp(name, "vector") == 0) {
                out->control = SIM_CONTROL_VECTOR;
            } else {
                return fail(err, errlen, "--control は vf か vector です", name);
            }
            continue;
        } else if (strcmp(a, "--duration") == 0) {
            if (i + 1 >= argc) {
                return fail(err, errlen, "--duration に秒数がありません", NULL);
            }
            value = argv[++i];
        } else if (strncmp(a, kDurationEq, sizeof kDurationEq - 1U) == 0) {
            value = a + (sizeof kDurationEq - 1U);
        } else {
            return fail(err, errlen, "不明なオプション", a);
        }

        if (!parse_duration(value, &out->duration_s)) {
            return fail(err, errlen, "--duration は 0 以上の秒数で指定してください", value);
        }
        has_duration = true;
    }

    if (has_duration && !out->realtime && out->commands_path == NULL) {
        return fail(err, errlen, "--duration は --realtime か --commands と一緒に指定してください",
                    NULL);
    }
    if (out->manual && !out->realtime) {
        return fail(err, errlen, "--manual は --realtime と一緒に指定してください", NULL);
    }
    if (out->manual && out->commands_path != NULL) {
        return fail(err, errlen, "--manual と --commands は一緒に指定できません", NULL);
    }
    return SIM_OPT_OK;
}

long sim_options_last_step(const SimOptions *opt)
{
    if (opt->realtime && opt->duration_s <= 0.0) {
        return SIM_UNLIMITED_STEPS;
    }
    return lround(opt->duration_s / SIM_DT_S);
}

const char *sim_options_usage(void)
{
    return "usage: sim_inv [--control vf|vector] [--realtime [--manual]] [--commands <ファイル>]\n"
           "               [--duration <秒>]\n"
           "  (なし)          標準シナリオ（0〜2.5 s）を一気に計算して CSV を標準出力に出す\n"
           "  --control vf|vector\n"
           "                  制御方式（既定 vf）。vector は仮想 PMSM をベクトル制御（100 µs "
           "ごと）で動かし、\n"
           "                  CSV に speed_hz,id_a,iq_a を加える\n"
           "  --realtime      制御周期（10 ms）ごとに実時間に合わせて 1 行ずつ出力する\n"
           "  --duration <秒> 実行時間（既定 2.5。実時間モードの 0 は止められるまで続ける）\n"
           "  --manual        実時間モードで標準シナリオを使わない（標準入力の指令だけで動かす）\n"
           "  --commands <ファイル>\n"
           "                  標準シナリオの代わりに、時刻付きの指令（例: 0.10 run 50）を使う\n"
           "  -h, --help      この使い方を表示する\n"
           "実時間モードでは、標準入力から 1 行 1 指令を受け付ける:\n"
           "  run <Hz> / stop / reset / load <Ω> / torque <N·m> / "
           "quit（次の制御周期の始めに反映する）\n"
           "  load は vf、torque は vector のときだけ効く\n";
}
