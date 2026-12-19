/**
 * @file sim_watch.c
 * @brief sim_inv の変数を名前で選び、制御周期ごとに出す指令の実装（sim_watch.h を参照）
 * @trace SPEC-PARAM-006 SPEC-PARAM-007 SPEC-PARAM-009 SPEC-PARAM-011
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
    {"freq_hz", "Hz", read_freq_hz},    {"voltage_v", "V", read_voltage_v},
    {"current_a", "A", read_current_a}, {"target_hz", "Hz", read_target_hz},
    {"run_cmd", "-", read_run_cmd},     {"oc_count", "回", read_oc_count},
    {"gate_on", "-", read_gate_on},     {"motor_r_ohm", "Ω", read_motor_r_ohm},
};

/** @brief 速度の目標（ランプの後）[Hz] @param t 読む先 @return 値 */
static double vec_read_freq_hz(const SimTarget *t)
{
    return (double)vec_app_get_freq_hz(t->vapp);
}

/** @brief 電圧ベクトルの大きさ [V] @param t 読む先 @return 値 */
static double vec_read_voltage_v(const SimTarget *t)
{
    return (double)vec_app_get_voltage_v(t->vapp);
}

/** @brief 電流ベクトルの大きさ [A] @param t 読む先 @return 値 */
static double vec_read_current_a(const SimTarget *t)
{
    return (double)vec_app_get_current_a(t->vapp);
}

/** @brief 目標周波数 [Hz] @param t 読む先 @return 値 */
static double vec_read_target_hz(const SimTarget *t)
{
    return (double)vf_get_target_hz(vec_app_get_ramp(t->vapp));
}

/** @brief 回転速度（電気角の周波数）[Hz] @param t 読む先 @return 値 */
static double vec_read_speed_hz(const SimTarget *t)
{
    return (double)vec_app_get_speed_hz(t->vapp);
}

/** @brief d 軸電流 [A] @param t 読む先 @return 値 */
static double vec_read_id_a(const SimTarget *t)
{
    return (double)vec_app_get_current_dq(t->vapp).d;
}

/** @brief q 軸電流 [A] @param t 読む先 @return 値 */
static double vec_read_iq_a(const SimTarget *t)
{
    return (double)vec_app_get_current_dq(t->vapp).q;
}

/** @brief q 軸電流の目標 [A] @param t 読む先 @return 値 */
static double vec_read_iq_ref_a(const SimTarget *t)
{
    return (double)vec_app_get_current_ref_dq(t->vapp).q;
}

/** @brief d 軸の電圧指令 [V] @param t 読む先 @return 値 */
static double vec_read_vd_v(const SimTarget *t)
{
    return (double)vec_app_get_voltage_dq(t->vapp).d;
}

/** @brief q 軸の電圧指令 [V] @param t 読む先 @return 値 */
static double vec_read_vq_v(const SimTarget *t)
{
    return (double)vec_app_get_voltage_dq(t->vapp).q;
}

/** @brief d 軸の電流制御の積分項 [V] @param t 読む先 @return 値 */
static double vec_read_id_integral_v(const SimTarget *t)
{
    return (double)vec_app_get_controller(t->vapp)->id_integral_v;
}

/** @brief q 軸の電流制御の積分項 [V] @param t 読む先 @return 値 */
static double vec_read_iq_integral_v(const SimTarget *t)
{
    return (double)vec_app_get_controller(t->vapp)->iq_integral_v;
}

/** @brief 速度制御の積分項 [A] @param t 読む先 @return 値 */
static double vec_read_speed_integral_a(const SimTarget *t)
{
    return (double)vec_app_get_controller(t->vapp)->speed_integral_a;
}

/** @brief 電圧を上限に収めたか（1: 収めた） @param t 読む先 @return 値 */
static double vec_read_voltage_limited(const SimTarget *t)
{
    return vec_app_get_controller(t->vapp)->voltage_limited ? 1.0 : 0.0;
}

/** @brief 運転指令（1: あり） @param t 読む先 @return 値 */
static double vec_read_run_cmd(const SimTarget *t)
{
    return vec_app_get_run_cmd(t->vapp) ? 1.0 : 0.0;
}

/** @brief 過電流の判定が続いた回数 @param t 読む先 @return 値 */
static double vec_read_oc_count(const SimTarget *t)
{
    return (double)vec_app_get_oc_count(t->vapp);
}

/** @brief 仮想 PMSM のゲート（1: 有効） @param t 読む先 @return 値 */
static double vec_read_gate_on(const SimTarget *t)
{
    return sim_vec_inverter_is_gate_on(t->pmsm) ? 1.0 : 0.0;
}

/** @brief 負荷トルク [N·m] @param t 読む先 @return 値 */
static double vec_read_load_nm(const SimTarget *t)
{
    return (double)sim_vec_inverter_get_load_torque(t->pmsm);
}

/** @brief ベクトル制御で選べる変数 */
static const VarEntry g_vec_vars[] = {
    {"freq_hz", "Hz", vec_read_freq_hz},
    {"voltage_v", "V", vec_read_voltage_v},
    {"current_a", "A", vec_read_current_a},
    {"target_hz", "Hz", vec_read_target_hz},
    {"speed_hz", "Hz", vec_read_speed_hz},
    {"id_a", "A", vec_read_id_a},
    {"iq_a", "A", vec_read_iq_a},
    {"iq_ref_a", "A", vec_read_iq_ref_a},
    {"vd_v", "V", vec_read_vd_v},
    {"vq_v", "V", vec_read_vq_v},
    {"id_integral_v", "V", vec_read_id_integral_v},
    {"iq_integral_v", "V", vec_read_iq_integral_v},
    {"speed_integral_a", "A", vec_read_speed_integral_a},
    {"voltage_limited", "-", vec_read_voltage_limited},
    {"run_cmd", "-", vec_read_run_cmd},
    {"oc_count", "回", vec_read_oc_count},
    {"gate_on", "-", vec_read_gate_on},
    {"load_nm", "N·m", vec_read_load_nm},
};

/**
 * @brief 選んだ制御方式の、変数の一覧を返す
 * @param target     変数を読む先
 * @param[out] count 変数の数
 * @return 一覧の先頭
 */
static const VarEntry *var_table(const SimTarget *target, size_t *count)
{
    if (target->control == SIM_CONTROL_VECTOR) {
        *count = sizeof g_vec_vars / sizeof g_vec_vars[0];
        return g_vec_vars;
    }
    *count = sizeof g_vf_vars / sizeof g_vf_vars[0];
    return g_vf_vars;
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
    size_t total;
    const VarEntry *table = var_table(target, &total);
    const char *p = names;
    bool more = true;

    watch->count = 0U;
    while (more) {
        const size_t len = strcspn(p, ",");
        size_t i = 0U;
        size_t k;

        while ((i < total) &&
               ((strlen(table[i].name) != len) || (strncmp(table[i].name, p, len) != 0))) {
            ++i;
        }
        if (i == total) {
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

/**
 * @brief 変数の一覧と、選べる間隔を書く
 * @param target 変数を読む先
 * @param out    書き込み先
 */
static void list_vars(const SimTarget *target, FILE *out)
{
    size_t count;
    size_t i;
    const VarEntry *table = var_table(target, &count);

    for (i = 0U; i < count; ++i) {
        (void)fprintf(out, "# var %s %s\n", table[i].name, table[i].unit);
    }
    if (target->control == SIM_CONTROL_VECTOR) {
        (void)fputs("# period 10\n# period 1\n", out);
    }
    (void)fputs("# end vars\n", out);
}

/**
 * @brief 出す間隔を変える
 * @param text   間隔 [ms] の文字列
 * @param target 変数を読む先
 * @param[in,out] watch 選んだ変数と間隔（断ったときは変えない）
 * @param out    返事の書き込み先
 */
static void set_period(const char *text, const SimTarget *target, SimWatch *watch, FILE *out)
{
    const bool fast = (strcmp(text, "1") == 0);

    if (fast && (target->control != SIM_CONTROL_VECTOR)) {
        (void)fputs("# error period V/f 制御は 10 ms ごとに計算するので、1 ms は選べません\n", out);
    } else if (fast || (strcmp(text, "10") == 0)) {
        watch->fast = fast;
        (void)fprintf(out, "# ok period %s\n", text);
    } else {
        (void)fprintf(out, "# error period 選べる間隔は 10 か 1 [ms] です: %s\n", text);
    }
}

/**
 * @brief 変数を選ぶ
 * @param names  名前の一覧（コンマ区切り）か "off"
 * @param target 変数を読む先
 * @param[in,out] watch 選んだ変数（断ったときは変えない）
 * @param out    返事の書き込み先
 */
static void select_vars(const char *names, const SimTarget *target, SimWatch *watch, FILE *out)
{
    SimWatch next = *watch;

    if (strcmp(names, "off") == 0) {
        watch->count = 0U;
        (void)fputs("# ok watch off\n", out);
    } else if (parse_names(names, target, &next, out)) {
        *watch = next;
        (void)fprintf(out, "# ok watch %s\n", names);
    } else {
        /* 理由は parse_names が書いた */
    }
}

bool sim_watch_execute(const char *text, const SimTarget *target, SimWatch *watch, FILE *out)
{
    char word[SIM_CMD_LINE];
    char arg[SIM_CMD_LINE];
    char extra[2];
    /* 幅の 127 は SIM_CMD_LINE - 1 */
    const int n = sscanf(text, "%127s %127s %1s", word, arg, extra);

    if (n < 1) {
        return false;
    }
    if (strcmp(word, "vars") == 0) {
        if (n == 1) {
            list_vars(target, out);
        } else {
            (void)fputs("# error vars この指令に値はいりません\n", out);
        }
    } else if (strcmp(word, "period") == 0) {
        set_period((n == 2) ? arg : "", target, watch, out);
    } else if (strcmp(word, "watch") != 0) {
        return false;
    } else if (n == 2) {
        select_vars(arg, target, watch, out);
    } else {
        (void)fputs("# error watch 変数の名前をコンマで区切って（空白なしで）指定してください\n",
                    out);
    }
    return true;
}

void sim_watch_print(const SimWatch *watch, const SimTarget *target, double time_s, FILE *out)
{
    size_t count;
    size_t i;
    const VarEntry *table = var_table(target, &count);

    if (watch->count == 0U) {
        return;
    }
    (void)fprintf(out, "@%.*f", watch->fast ? 3 : 2, time_s);
    for (i = 0U; i < watch->count; ++i) {
        (void)fprintf(out, ",%.4f", table[watch->index[i]].read(target));
    }
    (void)fputc('\n', out);
}
