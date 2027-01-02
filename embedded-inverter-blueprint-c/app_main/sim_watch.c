/**
 * @file sim_watch.c
 * @brief sim_inv の信号を名前で選び、制御周期ごとに出す指令の実装（sim_watch.h を参照）
 * @trace SPEC-PARAM-006 SPEC-PARAM-007 SPEC-PARAM-009 SPEC-PARAM-011
 */
#include "sim_watch.h"

#include <string.h>

#define WORD_SIZE 512 /**< 語の大きさの上限 [byte]（終端を含む。sscanf の幅 511 と合わせる） */

/**
 * @brief 値を読む先を SimTarget に戻す（MonitorSignal::read の引数は、どの使い方にも合うように void * にしてある）
 * @param source 読む先
 * @return SimTarget
 */
static const SimTarget *as_target(const void *source)
{
    return (const SimTarget *)source;
}

/** @brief 出力周波数 [Hz] @param t 読む先 @return 値 */
static double read_freq_hz(const void *t)
{
    return (double)app_get_freq_hz(as_target(t)->app);
}

/** @brief 出力電圧 [V] @param t 読む先 @return 値 */
static double read_voltage_v(const void *t)
{
    return (double)app_get_voltage_v(as_target(t)->app);
}

/** @brief 計測した電流 [A] @param t 読む先 @return 値 */
static double read_current_a(const void *t)
{
    return (double)app_get_current_a(as_target(t)->app);
}

/** @brief 目標周波数 [Hz] @param t 読む先 @return 値 */
static double read_target_hz(const void *t)
{
    return (double)app_get_target_hz(as_target(t)->app);
}

/** @brief 運転指令 @param t 読む先 @return 1: あり / 0: なし */
static double read_run_cmd(const void *t)
{
    return app_get_run_cmd(as_target(t)->app) ? 1.0 : 0.0;
}

/** @brief 過電流の判定が続いた回数 @param t 読む先 @return 値 */
static double read_oc_count(const void *t)
{
    return (double)app_get_oc_count(as_target(t)->app);
}

/** @brief 模擬モータのゲート @param t 読む先 @return 1: 有効 / 0: 遮断 */
static double read_gate_on(const void *t)
{
    return sim_inverter_is_gate_on(as_target(t)->motor) ? 1.0 : 0.0;
}

/** @brief 模擬モータの負荷抵抗 [Ω] @param t 読む先 @return 値 */
static double read_motor_r_ohm(const void *t)
{
    return (double)sim_inverter_get_load_ohm(as_target(t)->motor);
}

/** @brief 状態の番号（0: STOP、1: RUN、2: FAULT） @param t 読む先 @return 値 */
static double read_state(const void *t)
{
    return (double)app_get_state(as_target(t)->app);
}

/** @brief 異常停止しているか（1: FAULT） @param t 読む先 @return 値 */
static double read_fault(const void *t)
{
    return (app_get_state(as_target(t)->app) == INV_STATE_FAULT) ? 1.0 : 0.0;
}

/** @brief V/f 制御で選べる信号（足すときは、読む関数を作り、ここに 1 行足す） */
static const MonitorSignal g_vf_signals[] = {
    {"freq_hz", "Hz", MONITOR_ANALOG, read_freq_hz},
    {"voltage_v", "V", MONITOR_ANALOG, read_voltage_v},
    {"current_a", "A", MONITOR_ANALOG, read_current_a},
    {"target_hz", "Hz", MONITOR_VARIABLE, read_target_hz},
    {"run_cmd", "-", MONITOR_DIGITAL, read_run_cmd},
    {"oc_count", "回", MONITOR_VARIABLE, read_oc_count},
    {"gate_on", "-", MONITOR_DIGITAL, read_gate_on},
    {"motor_r_ohm", "Ω", MONITOR_ANALOG, read_motor_r_ohm},
    {"state", "-", MONITOR_VARIABLE, read_state},
    {"fault", "-", MONITOR_DIGITAL, read_fault},
};

/** @brief 速度の目標（ランプの後）[Hz] @param t 読む先 @return 値 */
static double vec_read_freq_hz(const void *t)
{
    return (double)vec_app_get_freq_hz(as_target(t)->vapp);
}

/** @brief 電圧ベクトルの大きさ [V] @param t 読む先 @return 値 */
static double vec_read_voltage_v(const void *t)
{
    return (double)vec_app_get_voltage_v(as_target(t)->vapp);
}

/** @brief 電流ベクトルの大きさ [A] @param t 読む先 @return 値 */
static double vec_read_current_a(const void *t)
{
    return (double)vec_app_get_current_a(as_target(t)->vapp);
}

/** @brief 目標周波数 [Hz] @param t 読む先 @return 値 */
static double vec_read_target_hz(const void *t)
{
    return (double)vf_get_target_hz(vec_app_get_ramp(as_target(t)->vapp));
}

/** @brief 回転速度（電気角の周波数）[Hz] @param t 読む先 @return 値 */
static double vec_read_speed_hz(const void *t)
{
    return (double)vec_app_get_speed_hz(as_target(t)->vapp);
}

/** @brief d 軸電流 [A] @param t 読む先 @return 値 */
static double vec_read_id_a(const void *t)
{
    return (double)vec_app_get_current_dq(as_target(t)->vapp).d;
}

/** @brief q 軸電流 [A] @param t 読む先 @return 値 */
static double vec_read_iq_a(const void *t)
{
    return (double)vec_app_get_current_dq(as_target(t)->vapp).q;
}

/** @brief q 軸電流の目標 [A] @param t 読む先 @return 値 */
static double vec_read_iq_ref_a(const void *t)
{
    return (double)vec_app_get_current_ref_dq(as_target(t)->vapp).q;
}

/** @brief d 軸の電圧指令 [V] @param t 読む先 @return 値 */
static double vec_read_vd_v(const void *t)
{
    return (double)vec_app_get_voltage_dq(as_target(t)->vapp).d;
}

/** @brief q 軸の電圧指令 [V] @param t 読む先 @return 値 */
static double vec_read_vq_v(const void *t)
{
    return (double)vec_app_get_voltage_dq(as_target(t)->vapp).q;
}

/** @brief d 軸の電流制御の積分項 [V] @param t 読む先 @return 値 */
static double vec_read_id_integral_v(const void *t)
{
    return (double)vec_app_get_controller(as_target(t)->vapp)->id_integral_v;
}

/** @brief q 軸の電流制御の積分項 [V] @param t 読む先 @return 値 */
static double vec_read_iq_integral_v(const void *t)
{
    return (double)vec_app_get_controller(as_target(t)->vapp)->iq_integral_v;
}

/** @brief 速度制御の積分項 [A] @param t 読む先 @return 値 */
static double vec_read_speed_integral_a(const void *t)
{
    return (double)vec_app_get_controller(as_target(t)->vapp)->speed_integral_a;
}

/** @brief 電圧を上限に収めたか（1: 収めた） @param t 読む先 @return 値 */
static double vec_read_voltage_limited(const void *t)
{
    return vec_app_get_controller(as_target(t)->vapp)->voltage_limited ? 1.0 : 0.0;
}

/** @brief 運転指令（1: あり） @param t 読む先 @return 値 */
static double vec_read_run_cmd(const void *t)
{
    return vec_app_get_run_cmd(as_target(t)->vapp) ? 1.0 : 0.0;
}

/** @brief 過電流の判定が続いた回数 @param t 読む先 @return 値 */
static double vec_read_oc_count(const void *t)
{
    return (double)vec_app_get_oc_count(as_target(t)->vapp);
}

/** @brief 仮想 PMSM のゲート（1: 有効） @param t 読む先 @return 値 */
static double vec_read_gate_on(const void *t)
{
    return sim_vec_inverter_is_gate_on(as_target(t)->pmsm) ? 1.0 : 0.0;
}

/** @brief 負荷トルク [N·m] @param t 読む先 @return 値 */
static double vec_read_load_nm(const void *t)
{
    return (double)sim_vec_inverter_get_load_torque(as_target(t)->pmsm);
}

/** @brief 状態の番号（0: STOP、1: RUN、2: FAULT） @param t 読む先 @return 値 */
static double vec_read_state(const void *t)
{
    return (double)vec_app_get_state(as_target(t)->vapp);
}

/** @brief 異常停止しているか（1: FAULT） @param t 読む先 @return 値 */
static double vec_read_fault(const void *t)
{
    return (vec_app_get_state(as_target(t)->vapp) == INV_STATE_FAULT) ? 1.0 : 0.0;
}

/** @brief d 軸電流の目標 [A] @param t 読む先 @return 値 */
static double vec_read_id_ref_a(const void *t)
{
    return (double)vec_app_get_current_ref_dq(as_target(t)->vapp).d;
}

/** @brief U 相の電流 [A] @param t 読む先 @return 値 */
static double vec_read_iu_a(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).iu_a;
}

/** @brief V 相の電流 [A] @param t 読む先 @return 値 */
static double vec_read_iv_a(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).iv_a;
}

/** @brief W 相の電流 [A] @param t 読む先 @return 値 */
static double vec_read_iw_a(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).iw_a;
}

/** @brief U 相の電圧 [V] @param t 読む先 @return 値 */
static double vec_read_vu_v(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).vu_v;
}

/** @brief V 相の電圧 [V] @param t 読む先 @return 値 */
static double vec_read_vv_v(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).vv_v;
}

/** @brief W 相の電圧 [V] @param t 読む先 @return 値 */
static double vec_read_vw_v(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).vw_v;
}

/** @brief 回転子の機械角 [rad] @param t 読む先 @return 値 */
static double vec_read_angle_rad(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).angle_rad;
}

/** @brief 回転子の機械角速度 [rad/s] @param t 読む先 @return 値 */
static double vec_read_motor_speed_rad_s(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).speed_rad_s;
}

/** @brief 発生トルク [N·m] @param t 読む先 @return 値 */
static double vec_read_torque_nm(const void *t)
{
    return (double)sim_vec_inverter_measure(as_target(t)->pmsm).torque_nm;
}

/** @brief 電気角 [rad] @param t 読む先 @return 値 */
static double vec_read_elec_angle_rad(const void *t)
{
    return (double)vec_app_get_elec_angle_rad(as_target(t)->vapp);
}

/** @brief ベクトル制御で選べる信号 */
static const MonitorSignal g_vec_signals[] = {
    {"freq_hz", "Hz", MONITOR_VARIABLE, vec_read_freq_hz},
    {"voltage_v", "V", MONITOR_ANALOG, vec_read_voltage_v},
    {"current_a", "A", MONITOR_ANALOG, vec_read_current_a},
    {"target_hz", "Hz", MONITOR_VARIABLE, vec_read_target_hz},
    {"speed_hz", "Hz", MONITOR_ANALOG, vec_read_speed_hz},
    {"id_a", "A", MONITOR_VARIABLE, vec_read_id_a},
    {"iq_a", "A", MONITOR_VARIABLE, vec_read_iq_a},
    {"iq_ref_a", "A", MONITOR_VARIABLE, vec_read_iq_ref_a},
    {"vd_v", "V", MONITOR_VARIABLE, vec_read_vd_v},
    {"vq_v", "V", MONITOR_VARIABLE, vec_read_vq_v},
    {"id_integral_v", "V", MONITOR_VARIABLE, vec_read_id_integral_v},
    {"iq_integral_v", "V", MONITOR_VARIABLE, vec_read_iq_integral_v},
    {"speed_integral_a", "A", MONITOR_VARIABLE, vec_read_speed_integral_a},
    {"voltage_limited", "-", MONITOR_DIGITAL, vec_read_voltage_limited},
    {"run_cmd", "-", MONITOR_DIGITAL, vec_read_run_cmd},
    {"oc_count", "回", MONITOR_VARIABLE, vec_read_oc_count},
    {"gate_on", "-", MONITOR_DIGITAL, vec_read_gate_on},
    {"load_nm", "N·m", MONITOR_ANALOG, vec_read_load_nm},
    {"state", "-", MONITOR_VARIABLE, vec_read_state},
    {"fault", "-", MONITOR_DIGITAL, vec_read_fault},
    {"id_ref_a", "A", MONITOR_VARIABLE, vec_read_id_ref_a},
    {"iu_a", "A", MONITOR_ANALOG, vec_read_iu_a},
    {"iv_a", "A", MONITOR_ANALOG, vec_read_iv_a},
    {"iw_a", "A", MONITOR_ANALOG, vec_read_iw_a},
    {"vu_v", "V", MONITOR_ANALOG, vec_read_vu_v},
    {"vv_v", "V", MONITOR_ANALOG, vec_read_vv_v},
    {"vw_v", "V", MONITOR_ANALOG, vec_read_vw_v},
    {"angle_rad", "rad", MONITOR_ANALOG, vec_read_angle_rad},
    {"motor_speed_rad_s", "rad/s", MONITOR_ANALOG, vec_read_motor_speed_rad_s},
    {"torque_nm", "N·m", MONITOR_ANALOG, vec_read_torque_nm},
    {"elec_angle_rad", "rad", MONITOR_VARIABLE, vec_read_elec_angle_rad},
};

void sim_watch_init(SimWatch *watch, const SimTarget *target)
{
    watch->has_fast = (target->control == SIM_CONTROL_VECTOR);
    watch->fast = false;
    if (watch->has_fast) {
        monitor_init(&watch->monitor, g_vec_signals, sizeof g_vec_signals / sizeof g_vec_signals[0],
                     target, MONITOR_MAX);
    } else {
        monitor_init(&watch->monitor, g_vf_signals, sizeof g_vf_signals / sizeof g_vf_signals[0],
                     target, MONITOR_MAX);
    }
}

/**
 * @brief 信号の一覧・同時に選べる数・選べる間隔を書く
 * @param watch 選んだ信号と間隔
 * @param out   書き込み先
 */
static void list_vars(const SimWatch *watch, FILE *out)
{
    const Monitor *m = &watch->monitor;
    size_t i;

    for (i = 0U; i < m->signal_count; ++i) {
        (void)fprintf(out, "# var %s %s %s\n", m->signals[i].name, m->signals[i].unit,
                      monitor_kind_name(m->signals[i].kind));
    }
    (void)fprintf(out, "# max %u\n", (unsigned int)m->limit);
    if (watch->has_fast) {
        (void)fputs("# period 10\n# period 1\n", out);
    }
    (void)fputs("# end vars\n", out);
}

/**
 * @brief 出す間隔を変える
 * @param text   間隔 [ms] の文字列
 * @param[in,out] watch 選んだ信号と間隔（断ったときは変えない）
 * @param out    返事の書き込み先
 */
static void set_period(const char *text, SimWatch *watch, FILE *out)
{
    const bool fast = (strcmp(text, "1") == 0);

    if (fast && !watch->has_fast) {
        (void)fputs("# error period V/f 制御は 10 ms ごとに計算するので、1 ms は選べません\n", out);
    } else if (fast || (strcmp(text, "10") == 0)) {
        watch->fast = fast;
        (void)fprintf(out, "# ok period %s\n", text);
    } else {
        (void)fprintf(out, "# error period 選べる間隔は 10 か 1 [ms] です: %s\n", text);
    }
}

/**
 * @brief 信号を選ぶ
 * @param names  名前の一覧（コンマ区切り）か "off"
 * @param[in,out] watch 選んだ信号（断ったときは変えない）
 * @param out    返事の書き込み先
 */
static void select_vars(const char *names, SimWatch *watch, FILE *out)
{
    const char *bad = names;
    size_t len = 0U;

    if (strcmp(names, "off") == 0) {
        monitor_clear(&watch->monitor);
        (void)fputs("# ok watch off\n", out);
        return;
    }
    switch (monitor_select(&watch->monitor, names, &bad, &len)) {
    case MONITOR_OK:
        (void)fprintf(out, "# ok watch %s\n", names);
        break;
    case MONITOR_UNKNOWN:
        (void)fprintf(out, "# error watch この名前の変数はありません: %.*s\n", (int)len, bad);
        break;
    case MONITOR_DUPLICATE:
        (void)fprintf(out, "# error watch 同じ変数が 2 回あります: %.*s\n", (int)len, bad);
        break;
    case MONITOR_TOO_MANY:
    default:
        (void)fprintf(out, "# error watch 一度に選べるのは %u 個までです\n",
                      (unsigned int)watch->monitor.limit);
        break;
    }
}

bool sim_watch_execute(const char *text, SimWatch *watch, FILE *out)
{
    char word[WORD_SIZE];
    char arg[WORD_SIZE];
    char extra[2];
    /* 幅の 511 は WORD_SIZE - 1 */
    const int n = sscanf(text, "%511s %511s %1s", word, arg, extra);

    if (n < 1) {
        return false;
    }
    if (strcmp(word, "vars") == 0) {
        if (n == 1) {
            list_vars(watch, out);
        } else {
            (void)fputs("# error vars この指令に値はいりません\n", out);
        }
    } else if (strcmp(word, "period") == 0) {
        set_period((n == 2) ? arg : "", watch, out);
    } else if (strcmp(word, "watch") != 0) {
        return false;
    } else if (n == 2) {
        select_vars(arg, watch, out);
    } else {
        (void)fputs("# error watch 変数の名前をコンマで区切って（空白なしで）指定してください\n",
                    out);
    }
    return true;
}

void sim_watch_print(const SimWatch *watch, double time_s, FILE *out)
{
    size_t k;

    if (watch->monitor.count == 0U) {
        return;
    }
    (void)fprintf(out, "@%.*f", watch->fast ? 3 : 2, time_s);
    for (k = 0U; k < watch->monitor.count; ++k) {
        (void)fprintf(out, ",%.4f", monitor_read(&watch->monitor, k));
    }
    (void)fputc('\n', out);
}
