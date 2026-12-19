/**
 * @file sim_watch.c
 * @brief sim_inv の変数を名前で選び、制御周期ごとに出す指令の実装（sim_watch.h を参照）
 * @trace SPEC-PARAM-006 SPEC-PARAM-007
 */
#include "sim_watch.h"

#include <string.h>

#include "sim_command.h"

/** @brief 変数の一覧の 1 行 */
typedef struct {
    const char *name;                        /**< 名前（指令で使う） */
    const char *unit;                        /**< 単位（なければ "-"） */
    double (*read)(const SimTarget *target); /**< 今の値を読む関数 */
} VarEntry;

/** @brief 出力周波数 [Hz] @param t 読む先 @return 値 */
static double read_freq_hz(const SimTarget *t)
{
    return (double)app_get_freq_hz(t->app);
}

/** @brief 出力電圧 [V] @param t 読む先 @return 値 */
static double read_voltage_v(const SimTarget *t)
{
    return (double)app_get_voltage_v(t->app);
}

/** @brief 計測した電流 [A] @param t 読む先 @return 値 */
static double read_current_a(const SimTarget *t)
{
    return (double)app_get_current_a(t->app);
}

/** @brief 目標周波数 [Hz] @param t 読む先 @return 値 */
static double read_target_hz(const SimTarget *t)
{
    return (double)app_get_target_hz(t->app);
}

/** @brief 運転指令 @param t 読む先 @return 1: あり / 0: なし */
static double read_run_cmd(const SimTarget *t)
{
    return app_get_run_cmd(t->app) ? 1.0 : 0.0;
}

/** @brief 過電流の判定が続いた回数 @param t 読む先 @return 値 */
static double read_oc_count(const SimTarget *t)
{
    return (double)app_get_oc_count(t->app);
}

/** @brief 模擬モータのゲート @param t 読む先 @return 1: 有効 / 0: 遮断 */
static double read_gate_on(const SimTarget *t)
{
    return sim_inverter_is_gate_on(t->motor) ? 1.0 : 0.0;
}

/** @brief 模擬モータの負荷抵抗 [Ω] @param t 読む先 @return 値 */
static double read_motor_r_ohm(const SimTarget *t)
{
    return (double)sim_inverter_get_load_ohm(t->motor);
}

/** @brief V/f 制御で選べる変数（足すときは、読む関数を作り、ここに 1 行足す） */
static const VarEntry g_vf_vars[] = {
    {"freq_hz", "Hz", read_freq_hz},          {"voltage_v", "V", read_voltage_v},
    {"current_a", "A", read_current_a},       {"target_hz", "Hz", read_target_hz},
    {"run_cmd", "-", read_run_cmd},           {"oc_count", "回", read_oc_count},
    {"gate_on", "-", read_gate_on},           {"motor_r_ohm", "Ω", read_motor_r_ohm},
};

/**
 * @brief 選んだ制御方式の、変数の数を返す
 * @param target 変数を読む先
 * @return 変数の数（ベクトル制御は、まだ 0）
 */
static size_t var_count(const SimTarget *target)
{
    return (target->control == SIM_CONTROL_VF) ? (sizeof g_vf_vars / sizeof g_vf_vars[0]) : 0U;
}

/**
 * @brief 名前の一覧（コンマ区切り）を読む
 * @param names     名前の一覧
 * @param target    変数を読む先
 * @param[out] watch 読めた変数
 * @param out       断るときの理由の書き込み先
 * @return true: すべて読めた / false: 断った（理由を書いた）
 */
static bool parse_names(const char *names, const SimTarget *target, SimWatch *watch, FILE *out)
{
    const char *p = names;
    bool more = true;

    watch->count = 0U;
    while (more) {
        const size_t len = strcspn(p, ",");
        size_t i = 0U;
        size_t k;

        while ((i < var_count(target)) && ((strlen(g_vf_vars[i].name) != len) ||
                                           (strncmp(g_vf_vars[i].name, p, len) != 0))) {
            ++i;
        }
        if (i == var_count(target)) {
            (void)fprintf(out, "# error watch この名前の変数はありません: %.*s\n", (int)len, p);
            return false;
        }
        for (k = 0U; k < watch->count; ++k) {
            if (watch->index[k] == i) {
                (void)fprintf(out, "# error watch 同じ変数が 2 回あります: %.*s\n", (int)len, p);
                return false;
            }
        }
        if (watch->count == (size_t)SIM_WATCH_MAX) {
            (void)fprintf(out, "# error watch 一度に選べるのは %d 個までです\n", SIM_WATCH_MAX);
            return false;
        }
        watch->index[watch->count] = i;
        ++watch->count;
        more = (p[len] == ',');
        p += len + 1U;
    }
    return true;
}

bool sim_watch_execute(const char *text, const SimTarget *target, SimWatch *watch, FILE *out)
{
    char word[SIM_CMD_LINE];
    char names[SIM_CMD_LINE];
    char extra[2];
    /* 幅の 127 は SIM_CMD_LINE - 1 */
    const int n = sscanf(text, "%127s %127s %1s", word, names, extra);

    if ((n >= 1) && (strcmp(word, "vars") == 0)) {
        if (n == 1) {
            size_t i;
            for (i = 0U; i < var_count(target); ++i) {
                (void)fprintf(out, "# var %s %s\n", g_vf_vars[i].name, g_vf_vars[i].unit);
            }
            (void)fputs("# end vars\n", out);
        } else {
            (void)fputs("# error vars この指令に値はいりません\n", out);
        }
        return true;
    }
    if ((n < 1) || (strcmp(word, "watch") != 0)) {
        return false;
    }
    if (n != 2) {
        (void)fputs("# error watch 変数の名前をコンマで区切って（空白なしで）指定してください\n",
                    out);
    } else if (strcmp(names, "off") == 0) {
        watch->count = 0U;
        (void)fputs("# ok watch off\n", out);
    } else {
        SimWatch next;
        if (parse_names(names, target, &next, out)) {
            *watch = next;
            (void)fprintf(out, "# ok watch %s\n", names);
        }
    }
    return true;
}

void sim_watch_print(const SimWatch *watch, const SimTarget *target, double time_s, FILE *out)
{
    size_t i;

    if (watch->count == 0U) {
        return;
    }
    (void)fprintf(out, "@%.2f", time_s);
    for (i = 0U; i < watch->count; ++i) {
        (void)fprintf(out, ",%.4f", g_vf_vars[watch->index[i]].read(target));
    }
    (void)fputc('\n', out);
}
