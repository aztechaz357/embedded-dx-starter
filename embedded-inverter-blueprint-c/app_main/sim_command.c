/**
 * @file sim_command.c
 * @brief sim_inv への指令の解析と反映（sim_command.h を参照）
 */
#include "sim_command.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim_limits.h"

#define SIM_CMD_TOKENS 3 /**< 1 行から読む語の数の上限（2 を超えたら形式違い） */

/**
 * @brief 形式が違う理由を書き込み、SIM_CMD_PARSE_ERROR を返す
 * @param err    書き込み先（NULL 可）
 * @param errlen 書き込み先の大きさ [byte]
 * @param msg    理由
 * @param arg    理由に添える語（NULL 可）
 * @return SIM_CMD_PARSE_ERROR
 */
static SimCmdParseResult fail(char *err, size_t errlen, const char *msg, const char *arg)
{
    if ((err != NULL) && (errlen > 0U)) {
        (void)snprintf(err, errlen, "%s%s%s", msg, (arg != NULL) ? ": " : "",
                       (arg != NULL) ? arg : "");
    }
    return SIM_CMD_PARSE_ERROR;
}

/**
 * @brief 語を数値にする
 * @param text 語
 * @param[out] value 数値
 * @return true: 語全体が有限の数として読めた
 */
static bool parse_number(const char *text, double *value)
{
    char *end = NULL;
    double v = strtod(text, &end);

    if ((end == text) || (*end != '\0') || !isfinite(v)) {
        return false;
    }
    *value = v;
    return true;
}

/**
 * @brief 行を空白で語に分ける（buf を書き換える）
 * @param buf   行（書き換えてよい写し）
 * @param[out] tokens 語の先頭（最大 SIM_CMD_TOKENS 個）
 * @return 語の数（SIM_CMD_TOKENS を超えたら SIM_CMD_TOKENS）
 */
static int split_tokens(char *buf, char *tokens[SIM_CMD_TOKENS])
{
    int n = 0;
    char *p = buf;

    while ((*p != '\0') && (n < SIM_CMD_TOKENS)) {
        while ((*p != '\0') && isspace((unsigned char)*p)) {
            ++p;
        }
        if (*p == '\0') {
            break;
        }
        tokens[n] = p;
        ++n;
        while ((*p != '\0') && !isspace((unsigned char)*p)) {
            ++p;
        }
        if (*p != '\0') {
            *p = '\0';
            ++p;
        }
    }
    return n;
}

SimCmdParseResult sim_command_parse(const char *line, SimCommand *out, char *err, size_t errlen)
{
    char buf[SIM_CMD_WATCH_LINE];
    char *tok[SIM_CMD_TOKENS] = {NULL, NULL, NULL};
    size_t len = strlen(line);
    int n;

    if ((err != NULL) && (errlen > 0U)) {
        err[0] = '\0';
    }
    if (len >= sizeof buf) {
        return fail(err, errlen, "指令が長すぎます", NULL);
    }
    (void)memcpy(buf, line, len + 1U);
    n = split_tokens(buf, tok);
    if (n == 0) {
        return SIM_CMD_PARSE_EMPTY;
    }
    if ((len >= (size_t)SIM_CMD_LINE) && (strcmp(tok[0], "watch") != 0)) {
        return fail(err, errlen, "指令が長すぎます", NULL);
    }

    out->value = 0.0;
    out->text[0] = '\0';
    if ((strcmp(tok[0], "set") == 0) || (strcmp(tok[0], "params") == 0) ||
        (strcmp(tok[0], "watch") == 0) || (strcmp(tok[0], "vars") == 0) ||
        (strcmp(tok[0], "period") == 0)) {
        (void)memcpy(out->text, line, len + 1U);
        out->kind = SIM_CMD_DEBUG;
        return SIM_CMD_PARSE_OK;
    }
    if (strcmp(tok[0], "torque") == 0) {
        double v = 0.0;
        if ((n != 2) || !parse_number(tok[1], &v)) {
            return fail(err, errlen, "torque にはトルク [N·m] を 1 つ指定してください",
                        (n >= 2) ? tok[1] : NULL);
        }
        if (!((v >= 0.0) && (v <= SIM_CMD_MAX_TORQUE_NM))) {
            return fail(err, errlen, "torque のトルクは 0〜10 N·m です", tok[1]);
        }
        out->kind = SIM_CMD_TORQUE;
        out->value = v;
        return SIM_CMD_PARSE_OK;
    }
    if ((strcmp(tok[0], "run") == 0) || (strcmp(tok[0], "load") == 0)) {
        const bool is_run = (tok[0][0] == 'r');
        double v = 0.0;
        if ((n != 2) || !parse_number(tok[1], &v)) {
            return fail(err, errlen,
                        is_run ? "run には周波数 [Hz] を 1 つ指定してください"
                               : "load には抵抗 [Ω] を 1 つ指定してください",
                        (n >= 2) ? tok[1] : NULL);
        }
        if (is_run && !((v > 0.0) && (v <= SIM_CMD_MAX_FREQ_HZ))) {
            return fail(err, errlen, "run の周波数は 0 より大きく 400 Hz 以下です", tok[1]);
        }
        if (!is_run && !((v >= SIM_CMD_MIN_LOAD_OHM) && (v <= SIM_CMD_MAX_LOAD_OHM))) {
            return fail(err, errlen, "load の抵抗は 0.1〜1000 Ω です", tok[1]);
        }
        out->kind = is_run ? SIM_CMD_RUN : SIM_CMD_LOAD;
        out->value = v;
        return SIM_CMD_PARSE_OK;
    }

    if (strcmp(tok[0], "stop") == 0) {
        out->kind = SIM_CMD_STOP;
    } else if (strcmp(tok[0], "reset") == 0) {
        out->kind = SIM_CMD_RESET;
    } else if (strcmp(tok[0], "quit") == 0) {
        out->kind = SIM_CMD_QUIT;
    } else {
        return fail(err, errlen, "不明な指令", tok[0]);
    }
    if (n != 1) {
        return fail(err, errlen, "この指令に値はいりません", tok[0]);
    }
    return SIM_CMD_PARSE_OK;
}

bool sim_command_apply(const SimCommand *cmd, AppContext *app, SimInverter *motor)
{
    bool applied = true;

    switch (cmd->kind) {
    case SIM_CMD_RUN:
        app_start(app, (float)cmd->value);
        break;
    case SIM_CMD_STOP:
        app_stop(app);
        break;
    case SIM_CMD_RESET:
        app_reset_fault(app);
        break;
    case SIM_CMD_LOAD:
        if (cmd->value <=
            ((double)sim_inverter_get_max_load_ohm(motor, (float)SIM_DT_S) * SIM_PARAM_TOLERANCE)) {
            sim_inverter_set_load_ohm(motor, (float)cmd->value);
        } else {
            applied = false;
        }
        break;
    case SIM_CMD_TORQUE: /* V/f 制御の模擬モータに負荷トルクはない */
    case SIM_CMD_QUIT:
    case SIM_CMD_DEBUG: /* 返事を出すので、呼び出し側で扱う */
    default:
        break;
    }
    return applied;
}

/**
 * @brief 時刻付きの 1 行を読む（`<時刻 s> <指令>`）
 * @param line     1 行
 * @param dt_s     制御周期 [s]
 * @param[out] step 反映する周期の番号
 * @param[out] cmd 指令
 * @param[out] err 形式が違う理由。NULL 可
 * @param errlen   err の大きさ [byte]
 * @return 解析結果（# で始まる行と空の行は SIM_CMD_PARSE_EMPTY）
 */
static SimCmdParseResult parse_timed(const char *line, double dt_s, long *step, SimCommand *cmd,
                                     char *err, size_t errlen)
{
    const char *p = line;
    char *end = NULL;
    double t;
    SimCmdParseResult r;

    while ((*p != '\0') && isspace((unsigned char)*p)) {
        ++p;
    }
    if ((*p == '\0') || (*p == '#')) {
        return SIM_CMD_PARSE_EMPTY;
    }
    t = strtod(p, &end);
    if ((end == p) || !isfinite(t) || (t < 0.0) ||
        ((*end != '\0') && !isspace((unsigned char)*end))) {
        return fail(err, errlen, "行の始めに 0 以上の時刻 [s] を書いてください", NULL);
    }
    r = sim_command_parse(end, cmd, err, errlen);
    if (r == SIM_CMD_PARSE_EMPTY) {
        return fail(err, errlen, "時刻の後に指令がありません", NULL);
    }
    *step = lround(t / dt_s);
    return r;
}

bool sim_script_load(FILE *fp, double dt_s, SimScript *out, char *err, size_t errlen)
{
    char line[SIM_CMD_WATCH_LINE + 32];
    char why[160];
    SimScript s = {NULL, 0U, 0U, true};
    size_t cap = 0U;
    long lineno = 0;

    while (fgets(line, (int)sizeof line, fp) != NULL) {
        SimTimedCommand item = {0, {SIM_CMD_STOP, 0.0, ""}};
        SimCmdParseResult r;

        ++lineno;
        if ((strchr(line, '\n') == NULL) && !feof(fp)) {
            r = fail(why, sizeof why, "行が長すぎます", NULL);
        } else {
            r = parse_timed(line, dt_s, &item.step, &item.cmd, why, sizeof why);
        }
        if (r == SIM_CMD_PARSE_EMPTY) {
            continue;
        }
        if ((r == SIM_CMD_PARSE_OK) && (s.count > 0U) && (item.step < s.items[s.count - 1U].step)) {
            r = fail(why, sizeof why, "時刻が前の行より前です", NULL);
        }
        if (r != SIM_CMD_PARSE_OK) {
            if ((err != NULL) && (errlen > 0U)) {
                (void)snprintf(err, errlen, "%ld 行目: %s", lineno, why);
            }
            sim_script_free(&s);
            return false;
        }
        if (s.count == cap) {
            size_t ncap = (cap == 0U) ? 16U : (cap * 2U);
            SimTimedCommand *grown = realloc(s.items, ncap * sizeof *grown);
            if (grown == NULL) {
                (void)fail(err, errlen, "メモリが足りません", NULL);
                sim_script_free(&s);
                return false;
            }
            s.items = grown;
            cap = ncap;
        }
        s.items[s.count] = item;
        s.count++;
    }
    *out = s;
    return true;
}

const SimCommand *sim_script_next(SimScript *script, long step)
{
    if ((script->next < script->count) && (script->items[script->next].step <= step)) {
        return &script->items[script->next++].cmd;
    }
    return NULL;
}

void sim_script_free(SimScript *script)
{
    if (script->owned) {
        free(script->items);
    }
    script->items = NULL;
    script->count = 0U;
    script->next = 0U;
}
