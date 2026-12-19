/**
 * @file sim_debug.c
 * @brief sim_inv の設定値を、動作中に見る・変える指令の実装（sim_debug.h を参照）
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-PARAM-004 SPEC-PARAM-005
 */
#include "sim_debug.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "sim_command.h"

/** @brief 設定値の置き場所 */
typedef enum {
    PARAM_AT_VF = 0,    /**< V/f 制御のソフト（app_set_param） */
    PARAM_AT_LOAD,      /**< 模擬モータの負荷抵抗 */
    PARAM_AT_INDUCTANCE /**< 模擬モータのインダクタンス */
} ParamPlace;

/** @brief 設定値の一覧の 1 行 */
typedef struct {
    const char *name; /**< 名前（指令で使う） */
    const char *unit; /**< 単位 */
    ParamPlace place; /**< 置き場所 */
    VfParam vf;       /**< 制御パラメータ（PARAM_AT_VF のとき） */
} ParamEntry;

/** @brief V/f 制御で変えられる設定値（足すときは、ここに 1 行足す） */
static const ParamEntry g_vf_params[] = {
    {"v_per_hz", "V/Hz", PARAM_AT_VF, VF_PARAM_V_PER_HZ},
    {"accel_rate_hz_s", "Hz/s", PARAM_AT_VF, VF_PARAM_ACCEL_RATE},
    {"max_voltage_v", "V", PARAM_AT_VF, VF_PARAM_MAX_VOLTAGE},
    {"oc_threshold_a", "A", PARAM_AT_VF, VF_PARAM_OC_THRESHOLD},
    {"oc_trip_count", "回", PARAM_AT_VF, VF_PARAM_OC_TRIP_COUNT},
    {"motor_r_ohm", "Ω", PARAM_AT_LOAD, VF_PARAM_V_PER_HZ},
    {"motor_l_h", "H", PARAM_AT_INDUCTANCE, VF_PARAM_V_PER_HZ},
};

/**
 * @brief 選んだ制御方式の、設定値の数を返す
 * @param target 反映する先
 * @return 設定値の数（ベクトル制御は、まだ 0）
 */
static size_t param_count(const SimTarget *target)
{
    return (target->control == SIM_CONTROL_VF) ? (sizeof g_vf_params / sizeof g_vf_params[0]) : 0U;
}

/**
 * @brief 設定値を変えてよい範囲を返す
 * @param entry  設定値
 * @param target 反映する先
 * @return 範囲と条件
 */
static ParamRange param_range(const ParamEntry *entry, const SimTarget *target)
{
    const float dt = (float)SIM_DT_S;
    ParamRange range = {0.0f, 0.0f, false, false};

    switch (entry->place) {
    case PARAM_AT_LOAD:
        range.min = (float)SIM_CMD_MIN_LOAD_OHM;
        range.max =
            fminf((float)SIM_CMD_MAX_LOAD_OHM, sim_inverter_get_max_load_ohm(target->motor, dt));
        break;
    case PARAM_AT_INDUCTANCE:
        range.min = fmaxf((float)SIM_MIN_INDUCTANCE_H,
                          sim_inverter_get_min_inductance_h(target->motor, dt));
        range.max = (float)SIM_MAX_INDUCTANCE_H;
        break;
    case PARAM_AT_VF:
    default:
        range = app_get_param_range(target->app, entry->vf);
        break;
    }
    return range;
}

/**
 * @brief 設定値の今の値を返す
 * @param entry  設定値
 * @param target 反映する先
 * @return 今の値
 */
static float param_get(const ParamEntry *entry, const SimTarget *target)
{
    float value;

    switch (entry->place) {
    case PARAM_AT_LOAD:
        value = sim_inverter_get_load_ohm(target->motor);
        break;
    case PARAM_AT_INDUCTANCE:
        value = sim_inverter_get_inductance_h(target->motor);
        break;
    case PARAM_AT_VF:
    default:
        value = app_get_param(target->app, entry->vf);
        break;
    }
    return value;
}

/**
 * @brief 設定値を変える。受け付けないときは、何も変えない
 * @param entry  設定値
 * @param target 反映する先
 * @param value  新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由
 */
static ParamResult param_set(const ParamEntry *entry, const SimTarget *target, float value)
{
    ParamRange range;
    ParamResult result;

    if (entry->place == PARAM_AT_VF) {
        return app_set_param(target->app, entry->vf, value);
    }
    range = param_range(entry, target);
    /* 計算で決まる端の値を、丸めの誤差で断らないようにする */
    range.min /= (float)SIM_PARAM_TOLERANCE;
    range.max *= (float)SIM_PARAM_TOLERANCE;
    result = param_check(&range, value, true);
    if (result == PARAM_OK) {
        if (entry->place == PARAM_AT_LOAD) {
            sim_inverter_set_load_ohm(target->motor, value);
        } else {
            sim_inverter_set_inductance_h(target->motor, value);
        }
    }
    return result;
}

/**
 * @brief 設定値の一覧を書く
 * @param target 反映する先
 * @param out    書き込み先
 */
static void list_params(const SimTarget *target, FILE *out)
{
    size_t i;

    for (i = 0U; i < param_count(target); ++i) {
        const ParamEntry *e = &g_vf_params[i];
        const ParamRange r = param_range(e, target);
        (void)fprintf(out, "# param %s %g %g %g %s %s\n", e->name, (double)param_get(e, target),
                      (double)r.min, (double)r.max, e->unit, r.stop_only ? "stop" : "any");
    }
    (void)fputs("# end params\n", out);
}

/**
 * @brief 名前に合う設定値を探す
 * @param name   名前
 * @param target 反映する先
 * @return 設定値（なければ NULL）
 */
static const ParamEntry *find_param(const char *name, const SimTarget *target)
{
    size_t i;

    for (i = 0U; i < param_count(target); ++i) {
        if (strcmp(g_vf_params[i].name, name) == 0) {
            return &g_vf_params[i];
        }
    }
    return NULL;
}

/**
 * @brief 設定値を 1 つ変え、返事を書く
 * @param name   名前
 * @param text   新しい値の文字列
 * @param target 反映する先
 * @param time_s 今の制御周期の時刻 [s]
 * @param out    書き込み先
 */
static void set_param(const char *name, const char *text, const SimTarget *target, double time_s,
                      FILE *out)
{
    const ParamEntry *entry = find_param(name, target);
    char *end = NULL;
    const double value = strtod(text, &end);
    ParamRange range;

    if (entry == NULL) {
        (void)fprintf(out, "# error set %s この名前の設定値はありません\n", name);
        return;
    }
    if ((end == text) || (*end != '\0')) {
        (void)fprintf(out, "# error set %s 数ではありません: %s\n", name, text);
        return;
    }
    range = param_range(entry, target);
    switch (param_set(entry, target, (float)value)) {
    case PARAM_OK:
        (void)fprintf(out, "# ok set %s %g %.2f\n", name, (double)param_get(entry, target), time_s);
        break;
    case PARAM_NOT_STOPPED:
        (void)fprintf(out, "# error set %s STOP のときだけ変えられます（今は %s）\n", name,
                      app_state_name(app_get_state(target->app)));
        break;
    case PARAM_NOT_INTEGER:
        (void)fprintf(out, "# error set %s 整数で指定してください: %s\n", name, text);
        break;
    case PARAM_OUT_OF_RANGE:
    default:
        (void)fprintf(out, "# error set %s 範囲は %g〜%g %s です: %s\n", name, (double)range.min,
                      (double)range.max, entry->unit, text);
        break;
    }
}

void sim_debug_execute(const char *text, const SimTarget *target, double time_s, FILE *out)
{
    char word[SIM_CMD_LINE];
    char name[SIM_CMD_LINE];
    char value[SIM_CMD_LINE];
    char extra[2];
    /* 幅の 127 は SIM_CMD_LINE - 1 */
    const int n = sscanf(text, "%127s %127s %127s %1s", word, name, value, extra);

    if ((n >= 1) && (strcmp(word, "params") == 0)) {
        if (n == 1) {
            list_params(target, out);
        } else {
            (void)fputs("# error params この指令に値はいりません\n", out);
        }
    } else if (n == 3) {
        set_param(name, value, target, time_s, out);
    } else {
        (void)fputs("# error set 名前と値を 1 つずつ指定してください\n", out);
    }
}
