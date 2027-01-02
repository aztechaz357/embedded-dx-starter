/**
 * @file firmware/inverter_tune.c
 * @brief 調整用のファームウェアだけが受け付ける、設定値と変数の指令の実装（inverter_tune.h を参照）
 *
 * printf の %f と %g は、大きなライブラリとヒープが要るため使わない。小数は整数にしてから書く。
 * @trace SPEC-FW-012 SPEC-FW-013 SPEC-FW-014
 */
#include "inverter_tune.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUMBER_LEN  24U /**< 数の文字列の大きさ [byte] */
#define WORD_MAX    4U /**< 指令の行から読む語の数（1 つ多く読み、余分があるかを調べる） */
#define SIGNIFICANT 6 /**< 設定値を書くときの有効数字の桁数（%g と同じ） */
#define MAX_SHOWN   99999.0 /**< 書ける数の大きさの上限（小数 4 桁でも 32 ビットの整数に入る） */
/** @brief 電流の値の上限 [A]（計測できないときの無限大を、CSV の行と同じ数にする） */
#define MAX_SHOWN_A 999.999f

/** @brief 設定値の一覧の 1 行 */
typedef struct ParamEntry {
    const char *name; /**< 名前（指令で使う） */
    const char *unit; /**< 単位 */
    VfParam id;       /**< 制御パラメータの番号 */
} ParamEntry;

/** @brief 変数の一覧の 1 行 */
typedef struct VarEntry {
    const char *name;                          /**< 名前（指令で使う） */
    const char *unit;                          /**< 単位（なければ "-"） */
    const char *kind;                          /**< 種類（digital・analog・variable） */
    double (*value)(const InverterSignals *s); /**< 値を取り出す関数 */
} VarEntry;

/** @brief 変えられる設定値（順番と単位は sim_debug.c と同じ） */
static const ParamEntry g_params[] = {
    {"v_per_hz", "V/Hz", VF_PARAM_V_PER_HZ},
    {"accel_rate_hz_s", "Hz/s", VF_PARAM_ACCEL_RATE},
    {"max_voltage_v", "V", VF_PARAM_MAX_VOLTAGE},
    {"oc_threshold_a", "A", VF_PARAM_OC_THRESHOLD},
    {"oc_trip_count", "回", VF_PARAM_OC_TRIP_COUNT},
};

/**
 * @brief 電流を、CSV の行と同じ範囲に収める
 * @param current_a 電流 [A]（計測できなければ無限大）
 * @return -MAX_SHOWN_A 以上 MAX_SHOWN_A 以下の電流 [A]
 */
static double shown_current(float current_a)
{
    return (double)fmaxf(-MAX_SHOWN_A, fminf(current_a, MAX_SHOWN_A));
}

/** @brief 出力周波数 [Hz] @param s 元になる値 @return 値 */
static double value_freq_hz(const InverterSignals *s)
{
    return (double)s->status.freq_hz;
}

/** @brief 出力電圧 [V] @param s 元になる値 @return 値 */
static double value_voltage_v(const InverterSignals *s)
{
    return (double)s->status.voltage_v;
}

/** @brief 計測した電流 [A] @param s 元になる値 @return 値 */
static double value_current_a(const InverterSignals *s)
{
    return shown_current(s->status.current_a);
}

/** @brief 目標周波数 [Hz] @param s 元になる値 @return 値 */
static double value_target_hz(const InverterSignals *s)
{
    return (double)s->status.target_hz;
}

/** @brief 運転指令 @param s 元になる値 @return 1: あり / 0: なし */
static double value_run_cmd(const InverterSignals *s)
{
    return s->status.run_cmd ? 1.0 : 0.0;
}

/** @brief 過電流の判定が続いた回数 @param s 元になる値 @return 値 */
static double value_oc_count(const InverterSignals *s)
{
    return (double)s->status.oc_count;
}

/** @brief ゲートが有効か @param s 元になる値 @return 1: 有効 / 0: 遮断 */
static double value_gate_on(const InverterSignals *s)
{
    return s->measure.gate_on ? 1.0 : 0.0;
}

/** @brief 状態（0: STOP、1: RUN、2: FAULT） @param s 元になる値 @return 値 */
static double value_state(const InverterSignals *s)
{
    return (double)s->status.state;
}

/** @brief 異常停止か @param s 元になる値 @return 1: FAULT / 0: ほか */
static double value_fault(const InverterSignals *s)
{
    return (s->status.state == INV_STATE_FAULT) ? 1.0 : 0.0;
}

/** @brief U 相の電流 [A] @param s 元になる値 @return 値 */
static double value_iu_a(const InverterSignals *s)
{
    return shown_current(s->measure.current_a[0]);
}

/** @brief V 相の電流 [A] @param s 元になる値 @return 値 */
static double value_iv_a(const InverterSignals *s)
{
    return shown_current(s->measure.current_a[1]);
}

/** @brief W 相の電流 [A] @param s 元になる値 @return 値 */
static double value_iw_a(const InverterSignals *s)
{
    return shown_current(s->measure.current_a[2]);
}

/** @brief U 相の電圧 [V] @param s 元になる値 @return 値 */
static double value_vu_v(const InverterSignals *s)
{
    return (double)s->measure.voltage_v[0];
}

/** @brief V 相の電圧 [V] @param s 元になる値 @return 値 */
static double value_vv_v(const InverterSignals *s)
{
    return (double)s->measure.voltage_v[1];
}

/** @brief W 相の電圧 [V] @param s 元になる値 @return 値 */
static double value_vw_v(const InverterSignals *s)
{
    return (double)s->measure.voltage_v[2];
}

/** @brief U 相のデューティ比 [%] @param s 元になる値 @return 値 */
static double value_duty_u(const InverterSignals *s)
{
    return (double)s->measure.duty[0] * 100.0;
}

/** @brief V 相のデューティ比 [%] @param s 元になる値 @return 値 */
static double value_duty_v(const InverterSignals *s)
{
    return (double)s->measure.duty[1] * 100.0;
}

/** @brief W 相のデューティ比 [%] @param s 元になる値 @return 値 */
static double value_duty_w(const InverterSignals *s)
{
    return (double)s->measure.duty[2] * 100.0;
}

/** @brief 出力の U 相の位相 [rad] @param s 元になる値 @return 値 */
static double value_phase_rad(const InverterSignals *s)
{
    return (double)s->measure.phase_rad;
}

/** @brief 選べる変数（シミュレータにもある変数は、名前と単位を sim_watch.c と同じにする） */
static const VarEntry g_vars[] = {
    {"freq_hz", "Hz", "analog", value_freq_hz},
    {"voltage_v", "V", "analog", value_voltage_v},
    {"current_a", "A", "analog", value_current_a},
    {"target_hz", "Hz", "variable", value_target_hz},
    {"run_cmd", "-", "digital", value_run_cmd},
    {"oc_count", "回", "variable", value_oc_count},
    {"gate_on", "-", "digital", value_gate_on},
    {"state", "-", "variable", value_state},
    {"fault", "-", "digital", value_fault},
    {"iu_a", "A", "analog", value_iu_a},
    {"iv_a", "A", "analog", value_iv_a},
    {"iw_a", "A", "analog", value_iw_a},
    {"vu_v", "V", "analog", value_vu_v},
    {"vv_v", "V", "analog", value_vv_v},
    {"vw_v", "V", "analog", value_vw_v},
    {"duty_u", "%", "variable", value_duty_u},
    {"duty_v", "%", "variable", value_duty_v},
    {"duty_w", "%", "variable", value_duty_w},
    {"phase_rad", "rad", "variable", value_phase_rad},
};

#define PARAM_COUNT (sizeof(g_params) / sizeof(g_params[0])) /**< 設定値の数 */
#define VAR_COUNT   (sizeof(g_vars) / sizeof(g_vars[0]))     /**< 変数の数 */

/**
 * @brief 数を、決まった小数の桁数で書く
 * @param[out] out 文字列（NUMBER_LEN 以上）
 * @param value    値（大きさは MAX_SHOWN まで。超えたら MAX_SHOWN にする）
 * @param digits   小数の桁数。値と合わせて、32 ビットの整数に入ること
 */
static void format_decimal(char *out, double value, int digits)
{
    long scale = 1;
    long scaled;
    int i;

    for (i = 0; i < digits; i++) {
        scale *= 10;
    }
    scaled = lround(fmax(-MAX_SHOWN, fmin(value, MAX_SHOWN)) * (double)scale);
    if (digits == 0) {
        (void)snprintf(out, NUMBER_LEN, "%ld", scaled);
    } else {
        (void)snprintf(out, NUMBER_LEN, "%s%ld.%0*ld", (scaled < 0) ? "-" : "",
                       labs(scaled) / scale, digits, labs(scaled) % scale);
    }
}

/**
 * @brief 設定値を、有効数字 6 桁で、終わりの 0 を除いて書く（設定値の範囲では printf の %g と同じ）
 * @param[out] out 文字列（NUMBER_LEN 以上）
 * @param value    値（0.1 以上、MAX_SHOWN 以下）
 */
static void format_short(char *out, float value)
{
    static const float limits[SIGNIFICANT] = {1.0f, 10.0f, 100.0f, 1000.0f, 10000.0f, 100000.0f};
    int whole = 0; /* 整数部の桁数 */
    int digits;
    size_t length;

    while ((whole < SIGNIFICANT) && (value >= limits[whole])) {
        whole++;
    }
    digits = SIGNIFICANT - whole; /* 整数部の桁の分だけ、小数の桁を減らす */
    format_decimal(out, (double)value, digits);
    if (digits > 0) {
        length = strlen(out);
        while (out[length - 1U] == '0') {
            length--;
        }
        if (out[length - 1U] == '.') {
            length--;
        }
        out[length] = '\0';
    }
}

/**
 * @brief 返事を、決まった 1 行の文にする
 * @param[out] reply 返事
 * @param text       文
 */
static void reply_text(InverterReply *reply, const char *text)
{
    reply->kind = INVERTER_REPLY_TEXT;
    (void)snprintf(reply->reason, sizeof reply->reason, "%s", text);
}

/**
 * @brief 名前に合う設定値を探す
 * @param name 名前
 * @return 設定値（なければ NULL）
 */
static const ParamEntry *find_param(const char *name)
{
    size_t i;

    for (i = 0U; i < PARAM_COUNT; i++) {
        if (strcmp(g_params[i].name, name) == 0) {
            return &g_params[i];
        }
    }
    return NULL;
}

/**
 * @brief 設定値を 1 つ変え、返事を作る
 * @param name       名前
 * @param text       新しい値の文字列
 * @param task       反映する先
 * @param tick       次に記録する行の番号
 * @param[out] reply 返事
 */
static void set_param(const char *name, const char *text, ControlTask *task, uint32_t tick,
                      InverterReply *reply)
{
    const ParamEntry *entry = find_param(name);
    char *const out = reply->reason;
    const size_t size = sizeof reply->reason;
    char *end = NULL;
    const double value = strtod(text, &end);
    const uint32_t seconds = tick / INVERTER_RECORD_HZ;
    const uint32_t hundredths = tick % INVERTER_RECORD_HZ;
    ParamRange range;
    char low[NUMBER_LEN];
    char high[NUMBER_LEN];

    reply->kind = INVERTER_REPLY_TEXT;
    if (entry == NULL) {
        (void)snprintf(out, size, "# error set %s この名前の設定値はありません", name);
        return;
    }
    if ((end == text) || (*end != '\0')) {
        (void)snprintf(out, size, "# error set %s 数ではありません: %s", name, text);
        return;
    }
    switch (control_task_set_param(task, entry->id, (float)value)) {
    case PARAM_OK:
        format_short(low, control_task_get_param(task, entry->id));
        (void)snprintf(out, size, "# ok set %s %s %lu.%02lu", name, low, (unsigned long)seconds,
                       (unsigned long)hundredths);
        break;
    case PARAM_NOT_STOPPED:
        (void)snprintf(out, size, "# error set %s STOP のときだけ変えられます（今は %s）", name,
                       app_state_name(control_task_get_status(task).state));
        break;
    case PARAM_NOT_INTEGER:
        (void)snprintf(out, size, "# error set %s 整数で指定してください: %s", name, text);
        break;
    case PARAM_OUT_OF_RANGE:
    default:
        range = control_task_get_param_range(task, entry->id);
        format_short(low, range.min);
        format_short(high, range.max);
        (void)snprintf(out, size, "# error set %s 範囲は %s〜%s %s です: %s", name, low, high,
                       entry->unit, text);
        break;
    }
}

/**
 * @brief 変数を選び、返事を作る。受け付けたときだけ、選んだ変数を返事に入れる
 * @param names      名前の一覧（コンマ区切り）か "off"
 * @param[out] reply 返事
 */
static void select_vars(const char *names, InverterReply *reply)
{
    InverterWatch next = {0U, {0U, 0U, 0U, 0U}};
    char *const out = reply->reason;
    const size_t size = sizeof reply->reason;
    const char *p = names;
    bool more = strcmp(names, "off") != 0;

    reply->kind = INVERTER_REPLY_TEXT;
    while (more) {
        const size_t len = strcspn(p, ",");
        size_t i = 0U;
        size_t k;

        while ((i < VAR_COUNT) &&
               ((strlen(g_vars[i].name) != len) || (strncmp(g_vars[i].name, p, len) != 0))) {
            i++;
        }
        if (i == VAR_COUNT) {
            (void)snprintf(out, size, "# error watch この名前の変数はありません: %.*s", (int)len,
                           p);
            return;
        }
        for (k = 0U; k < next.count; k++) {
            if (next.index[k] == i) {
                (void)snprintf(out, size, "# error watch 同じ変数が 2 回あります: %.*s", (int)len,
                               p);
                return;
            }
        }
        if (next.count == INVERTER_WATCH_MAX) {
            (void)snprintf(out, size, "# error watch 一度に選べるのは %u 個までです",
                           INVERTER_WATCH_MAX);
            return;
        }
        next.index[next.count] = i;
        next.count++;
        more = p[len] == ',';
        p = &p[len + 1U];
    }
    reply->kind = INVERTER_REPLY_WATCH;
    reply->watch = next;
    (void)snprintf(out, size, "# ok watch %s", names);
}

/**
 * @brief 行を、空白で語に分ける
 * @param[in,out] line 行（語の終わりに '\0' を書く）
 * @param[out] words   語の先頭（足りない分は空の文字列）
 * @return 語の数（WORD_MAX まで）
 */
static size_t split_words(char *line, char *words[WORD_MAX])
{
    size_t count = 0U;
    size_t i;
    char *p = &line[strspn(line, " \t")];

    for (i = 0U; i < WORD_MAX; i++) {
        words[i] = p; /* 行の終わりに着いた後は、空の文字列になる */
        if (*p != '\0') {
            count++;
            p = &p[strcspn(p, " \t")];
            if (*p != '\0') {
                *p = '\0';
                p++;
                p = &p[strspn(p, " \t")];
            }
        }
    }
    return count;
}

void inverter_tune_execute(const char *text, ControlTask *task, uint32_t tick, InverterReply *reply)
{
    char line[INVERTER_LINE_SIZE];
    char *words[WORD_MAX];
    size_t count;

    (void)snprintf(line, sizeof line, "%s", text);
    count = split_words(line, words);
    if ((strcmp(words[0], "params") == 0) || (strcmp(words[0], "vars") == 0)) {
        if (count == 1U) {
            reply->kind = (words[0][0] == 'p') ? INVERTER_REPLY_PARAMS : INVERTER_REPLY_VARS;
        } else {
            reply->kind = INVERTER_REPLY_TEXT;
            (void)snprintf(reply->reason, sizeof reply->reason,
                           "# error %s この指令に値はいりません", words[0]);
        }
    } else if (strcmp(words[0], "period") == 0) {
        if ((count == 2U) && (strcmp(words[1], "10") == 0)) {
            reply_text(reply, "# ok period 10");
        } else {
            reply->kind = INVERTER_REPLY_TEXT;
            (void)snprintf(reply->reason, sizeof reply->reason,
                           "# error period 選べる間隔は 10 [ms] だけです: %s", words[1]);
        }
    } else if (strcmp(words[0], "watch") == 0) {
        if (count == 2U) {
            select_vars(words[1], reply);
        } else {
            reply_text(reply,
                       "# error watch 変数の名前をコンマで区切って（空白なしで）指定してください");
        }
    } else if (count == 3U) {
        set_param(words[1], words[2], task, tick, reply);
    } else {
        reply_text(reply, "# error set 名前と値を 1 つずつ指定してください");
    }
}

/**
 * @brief 設定値の一覧を 1 行作る（引数と戻り値は inverter_tune_list_line と同じ）
 * @param task      設定値を読む先
 * @param index     行の番号
 * @param[out] line 行
 * @param size      line の大きさ [byte]
 * @return true: 作った / false: もう行がない
 */
static bool param_line(const ControlTask *task, size_t index, char *line, size_t size)
{
    if (index < PARAM_COUNT) {
        const ParamEntry *const e = &g_params[index];
        const ParamRange range = control_task_get_param_range(task, e->id);
        char value[NUMBER_LEN];
        char low[NUMBER_LEN];
        char high[NUMBER_LEN];

        format_short(value, control_task_get_param(task, e->id));
        format_short(low, range.min);
        format_short(high, range.max);
        (void)snprintf(line, size, "# param %s %s %s %s %s %s\n", e->name, value, low, high,
                       e->unit, range.stop_only ? "stop" : "any");
    } else if (index == PARAM_COUNT) {
        (void)snprintf(line, size, "# end params\n");
    } else {
        return false;
    }
    return true;
}

/**
 * @brief 変数の一覧を 1 行作る（引数と戻り値は inverter_tune_list_line と同じ）
 * @param index     行の番号
 * @param[out] line 行
 * @param size      line の大きさ [byte]
 * @return true: 作った / false: もう行がない
 */
static bool var_line(size_t index, char *line, size_t size)
{
    if (index < VAR_COUNT) {
        (void)snprintf(line, size, "# var %s %s %s\n", g_vars[index].name, g_vars[index].unit,
                       g_vars[index].kind);
    } else if (index == VAR_COUNT) {
        (void)snprintf(line, size, "# max %u\n", INVERTER_WATCH_MAX);
    } else if (index == (VAR_COUNT + 1U)) {
        (void)snprintf(line, size, "# end vars\n");
    } else {
        return false;
    }
    return true;
}

bool inverter_tune_list_line(InverterReplyKind kind, const ControlTask *task, size_t index,
                             char *line, size_t size)
{
    return (kind == INVERTER_REPLY_PARAMS) ? param_line(task, index, line, size)
                                           : var_line(index, line, size);
}

void inverter_tune_row(const InverterWatch *watch, uint32_t tick, const InverterSignals *signals,
                       char *line, size_t size)
{
    const uint32_t seconds = tick / INVERTER_RECORD_HZ;
    const uint32_t hundredths = tick % INVERTER_RECORD_HZ;
    size_t used;
    size_t i;

    (void)snprintf(line, size, "@%lu.%02lu", (unsigned long)seconds, (unsigned long)hundredths);
    for (i = 0U; i < watch->count; i++) {
        char value[NUMBER_LEN];

        format_decimal(value, g_vars[watch->index[i]].value(signals), 4);
        used = strlen(line);
        (void)snprintf(&line[used], size - used, ",%s", value);
    }
    used = strlen(line);
    (void)snprintf(&line[used], size - used, "\n");
}
