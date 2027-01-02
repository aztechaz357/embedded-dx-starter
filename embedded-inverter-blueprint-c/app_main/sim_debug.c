/**
 * @file sim_debug.c
 * @brief sim_inv の設定値を、動作中に見る・変える指令の実装（sim_debug.h を参照）
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-PARAM-004 SPEC-PARAM-005
 * @trace SPEC-PARAM-008 SPEC-PARAM-010 SPEC-PARAM-013
 */
#include "sim_debug.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "sim_command.h"

/** @brief 設定値の置き場所 */
typedef enum {
    PARAM_AT_CONTROL = 0, /**< 制御方式（SimTarget::control） */
    PARAM_AT_VF,          /**< V/f 制御のソフト（id: VfParam） */
    PARAM_AT_LOAD,        /**< RL の模擬モータの負荷抵抗 */
    PARAM_AT_INDUCTANCE,  /**< RL の模擬モータのインダクタンス */
    PARAM_AT_RAMP,  /**< ベクトル制御のランプと過電流の判定（id: VfParam） */
    PARAM_AT_VEC,   /**< ベクトル制御のゲインと上限（id: VecParam） */
    PARAM_AT_PMSM,  /**< 仮想 PMSM の定数（id: PmsmField） */
    PARAM_AT_TORQUE /**< 仮想 PMSM の負荷トルク */
} ParamPlace;

/** @brief 仮想 PMSM の定数の番号 */
typedef enum {
    PMSM_R = 0,   /**< 巻線抵抗 */
    PMSM_L,       /**< インダクタンス */
    PMSM_FLUX,    /**< 鎖交磁束 */
    PMSM_INERTIA, /**< 慣性モーメント */
    PMSM_FRICTION /**< 粘性摩擦の係数 */
} PmsmField;

/** @brief 設定値の一覧の 1 行 */
typedef struct {
    const char *name; /**< 名前（指令で使う） */
    const char *unit; /**< 単位 */
    ParamPlace place; /**< 置き場所 */
    int id;           /**< 置き場所の中の番号（使わない置き場所では 0） */
} ParamEntry;

/** @brief V/f 制御で変えられる設定値（足すときは、ここに 1 行足す） */
static const ParamEntry g_vf_params[] = {
    {"control_mode", "-", PARAM_AT_CONTROL, 0},
    {"v_per_hz", "V/Hz", PARAM_AT_VF, (int)VF_PARAM_V_PER_HZ},
    {"accel_rate_hz_s", "Hz/s", PARAM_AT_VF, (int)VF_PARAM_ACCEL_RATE},
    {"max_voltage_v", "V", PARAM_AT_VF, (int)VF_PARAM_MAX_VOLTAGE},
    {"oc_threshold_a", "A", PARAM_AT_VF, (int)VF_PARAM_OC_THRESHOLD},
    {"oc_trip_count", "回", PARAM_AT_VF, (int)VF_PARAM_OC_TRIP_COUNT},
    {"motor_r_ohm", "Ω", PARAM_AT_LOAD, 0},
    {"motor_l_h", "H", PARAM_AT_INDUCTANCE, 0},
};

/** @brief ベクトル制御で変えられる設定値（極対数は、制御とモータで一致が必要なので入れない） */
static const ParamEntry g_vec_params[] = {
    {"control_mode", "-", PARAM_AT_CONTROL, 0},
    {"current_kp", "V/A", PARAM_AT_VEC, (int)VEC_PARAM_CURRENT_KP},
    {"current_ki", "V/(A·s)", PARAM_AT_VEC, (int)VEC_PARAM_CURRENT_KI},
    {"speed_kp", "A/Hz", PARAM_AT_VEC, (int)VEC_PARAM_SPEED_KP},
    {"speed_ki", "A/(Hz·s)", PARAM_AT_VEC, (int)VEC_PARAM_SPEED_KI},
    {"accel_rate_hz_s", "Hz/s", PARAM_AT_RAMP, (int)VF_PARAM_ACCEL_RATE},
    {"iq_max_a", "A", PARAM_AT_VEC, (int)VEC_PARAM_IQ_MAX},
    {"max_voltage_v", "V", PARAM_AT_VEC, (int)VEC_PARAM_MAX_VOLTAGE},
    {"oc_threshold_a", "A", PARAM_AT_RAMP, (int)VF_PARAM_OC_THRESHOLD},
    {"oc_trip_count", "回", PARAM_AT_RAMP, (int)VF_PARAM_OC_TRIP_COUNT},
    {"load_nm", "N·m", PARAM_AT_TORQUE, 0},
    {"motor_r_ohm", "Ω", PARAM_AT_PMSM, (int)PMSM_R},
    {"motor_l_h", "H", PARAM_AT_PMSM, (int)PMSM_L},
    {"motor_flux_wb", "Wb", PARAM_AT_PMSM, (int)PMSM_FLUX},
    {"motor_inertia_kgm2", "kg·m²", PARAM_AT_PMSM, (int)PMSM_INERTIA},
    {"motor_friction_nms", "N·m·s/rad", PARAM_AT_PMSM, (int)PMSM_FRICTION},
};

/**
 * @brief 選んだ制御方式の、設定値の一覧を返す
 * @param target     反映する先
 * @param[out] count 設定値の数
 * @return 一覧の先頭
 */
static const ParamEntry *param_table(const SimTarget *target, size_t *count)
{
    if (target->control == SIM_CONTROL_VECTOR) {
        *count = sizeof g_vec_params / sizeof g_vec_params[0];
        return g_vec_params;
    }
    *count = sizeof g_vf_params / sizeof g_vf_params[0];
    return g_vf_params;
}

/**
 * @brief 仮想 PMSM の定数 1 つの場所を返す
 * @param cfg 定数
 * @param id  番号（PmsmField）
 * @return 値の場所
 */
static float *pmsm_field(SimVecInverterConfig *cfg, int id)
{
    switch ((PmsmField)id) {
    case PMSM_L:
        return &cfg->l_h;
    case PMSM_FLUX:
        return &cfg->flux_wb;
    case PMSM_INERTIA:
        return &cfg->inertia_kgm2;
    case PMSM_FRICTION:
        return &cfg->friction_nms;
    case PMSM_R:
    default:
        return &cfg->r_ohm;
    }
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
    SimVecInverterConfig base;

    switch (entry->place) {
    case PARAM_AT_CONTROL:
        range.max = (float)SIM_CONTROL_VECTOR;
        range.integer = true;
        range.stop_only = true;
        break;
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
    case PARAM_AT_RAMP:
        range = vf_get_param_range(vec_app_get_ramp(target->vapp), (VfParam)entry->id);
        break;
    case PARAM_AT_VEC:
        range = vec_app_get_param_range(target->vapp, (VecParam)entry->id);
        break;
    case PARAM_AT_PMSM:
        base = *target->pmsm_base;
        range.min = *pmsm_field(&base, entry->id) / SIM_PMSM_RANGE;
        range.max = *pmsm_field(&base, entry->id) * SIM_PMSM_RANGE;
        break;
    case PARAM_AT_TORQUE:
        range.max = (float)SIM_CMD_MAX_TORQUE_NM;
        break;
    case PARAM_AT_VF:
    default:
        range = app_get_param_range(target->app, (VfParam)entry->id);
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
    SimVecInverterConfig cfg;
    float value;

    switch (entry->place) {
    case PARAM_AT_CONTROL:
        value = (float)target->control;
        break;
    case PARAM_AT_LOAD:
        value = sim_inverter_get_load_ohm(target->motor);
        break;
    case PARAM_AT_INDUCTANCE:
        value = sim_inverter_get_inductance_h(target->motor);
        break;
    case PARAM_AT_RAMP:
        value = vf_get_param(vec_app_get_ramp(target->vapp), (VfParam)entry->id);
        break;
    case PARAM_AT_VEC:
        value = vec_get_param(vec_app_get_controller(target->vapp), (VecParam)entry->id);
        break;
    case PARAM_AT_PMSM:
        cfg = sim_vec_inverter_get_config(target->pmsm);
        value = *pmsm_field(&cfg, entry->id);
        break;
    case PARAM_AT_TORQUE:
        value = sim_vec_inverter_get_load_torque(target->pmsm);
        break;
    case PARAM_AT_VF:
    default:
        value = app_get_param(target->app, (VfParam)entry->id);
        break;
    }
    return value;
}

/**
 * @brief 模擬モータの定数か負荷を変える（検査は済んでいる）
 * @param entry  設定値（模擬モータの置き場所）
 * @param target 反映する先
 * @param value  新しい値
 */
static void motor_set(const ParamEntry *entry, const SimTarget *target, float value)
{
    SimVecInverterConfig cfg;

    switch (entry->place) {
    case PARAM_AT_LOAD:
        sim_inverter_set_load_ohm(target->motor, value);
        break;
    case PARAM_AT_INDUCTANCE:
        sim_inverter_set_inductance_h(target->motor, value);
        break;
    case PARAM_AT_TORQUE:
        sim_vec_inverter_set_load_torque(target->pmsm, value);
        break;
    default:
        cfg = sim_vec_inverter_get_config(target->pmsm);
        *pmsm_field(&cfg, entry->id) = value;
        sim_vec_inverter_set_config(target->pmsm, &cfg);
        break;
    }
}

/**
 * @brief 今の状態を返す
 * @param target 反映する先
 * @return 選んだ制御方式のソフトの状態
 */
static InvState target_state(const SimTarget *target)
{
    return (target->control == SIM_CONTROL_VECTOR) ? vec_app_get_state(target->vapp)
                                                   : app_get_state(target->app);
}

/**
 * @brief 制御方式を切り替える。受け付けないときは、何も変えない
 *
 * 切り替えた先の制御ソフトとモータは、前に止めたときの設定値と状態から続ける。
 *
 * @param range  変えてよい範囲
 * @param[in,out] target 反映する先
 * @param value  0: V/f 制御 / 1: ベクトル制御
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-013
 */
static ParamResult control_set(const ParamRange *range, SimTarget *target, float value)
{
    const ParamResult result = param_check(range, value, target_state(target) == INV_STATE_STOP);

    if (result == PARAM_OK) {
        target->control = (value > 0.0f) ? SIM_CONTROL_VECTOR : SIM_CONTROL_VF;
    }
    return result;
}

/**
 * @brief 設定値を変える。受け付けないときは、何も変えない
 * @param entry  設定値
 * @param target 反映する先
 * @param value  新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由
 */
static ParamResult param_set(const ParamEntry *entry, SimTarget *target, float value)
{
    ParamRange range;
    ParamResult result;

    switch (entry->place) {
    case PARAM_AT_VF:
        return app_set_param(target->app, (VfParam)entry->id, value);
    case PARAM_AT_RAMP:
        return vec_app_set_ramp_param(target->vapp, (VfParam)entry->id, value);
    case PARAM_AT_VEC:
        return vec_app_set_param(target->vapp, (VecParam)entry->id, value);
    default:
        break;
    }
    range = param_range(entry, target);
    if (entry->place == PARAM_AT_CONTROL) {
        return control_set(&range, target, value);
    }
    /* 計算で決まる端の値を、丸めの誤差で断らないようにする */
    range.min /= (float)SIM_PARAM_TOLERANCE;
    range.max *= (float)SIM_PARAM_TOLERANCE;
    result = param_check(&range, value, true);
    if (result == PARAM_OK) {
        motor_set(entry, target, value);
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
    size_t count;
    size_t i;
    const ParamEntry *table = param_table(target, &count);

    for (i = 0U; i < count; ++i) {
        const ParamEntry *e = &table[i];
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
    size_t count;
    size_t i;
    const ParamEntry *table = param_table(target, &count);

    for (i = 0U; i < count; ++i) {
        if (strcmp(table[i].name, name) == 0) {
            return &table[i];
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
static void set_param(const char *name, const char *text, SimTarget *target, double time_s,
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
                      app_state_name(target_state(target)));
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

void sim_debug_execute(const char *text, SimTarget *target, double time_s, FILE *out)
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
