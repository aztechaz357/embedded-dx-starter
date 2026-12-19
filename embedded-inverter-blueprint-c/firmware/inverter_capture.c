/**
 * @file firmware/inverter_capture.c
 * @brief 1 ms ごとの電流の記録の実装（inverter_capture.h を参照）
 * @trace SPEC-FW-016
 */
#include "inverter_capture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CENTI        100       /**< 電流の 1 A あたりの数 */
#define NOT_MEASURED INT16_MAX /**< 電流を測れなかったことを表す値 */
#define MAX_CENTI    32766.0f  /**< ためられる電流の上限 [0.01 A] */
#define MS_PER_S     1000U     /**< 1 s の長さ [ms] */

/** @brief 指令の名前（InverterCaptureRequest の順） */
static const char *const g_names[] = {"on", "off", "now"};
#define NAME_COUNT (sizeof(g_names) / sizeof(g_names[0])) /**< 指令の数 */

/** @brief 次の行の位置 @param index 行の位置 @return 次の位置（終わりの次は 0） */
static size_t next_index(size_t index)
{
    return (index + 1U) % INVERTER_CAPTURE_ROWS;
}

/** @brief いちばん古い行の位置 @param capture 記録 @return 位置 */
static size_t oldest_index(const InverterCapture *capture)
{
    return ((capture->next + INVERTER_CAPTURE_ROWS) - capture->count) % INVERTER_CAPTURE_ROWS;
}

/** @brief 電流を、ためる形にする @param current_a 電流 [A] @return 0.01 A 単位の値 */
static int16_t to_centi(float current_a)
{
    if (isfinite(current_a) == 0) {
        return NOT_MEASURED;
    }
    return (int16_t)lroundf(fmaxf(-MAX_CENTI, fminf(current_a * (float)CENTI, MAX_CENTI)));
}

/**
 * @brief 今の行をきっかけにして、残りの行を数え始める
 * @param capture  記録
 * @param by_fault きっかけが FAULT か
 */
static void set_trigger(InverterCapture *capture, bool by_fault)
{
    capture->state = INVERTER_CAPTURE_AFTERMATH;
    capture->by_fault = by_fault;
    capture->now_requested = false;
    capture->trigger_ms = capture->last_ms;
    capture->remaining = INVERTER_CAPTURE_AFTER;
}

void inverter_capture_record(InverterCapture *capture, uint32_t now_ms, const ControlStatus *status)
{
    const bool fault = status->state == INV_STATE_FAULT;
    const bool tripped = fault && !capture->was_fault;

    capture->was_fault = fault;
    if ((capture->state == INVERTER_CAPTURE_WAITING) ||
        (capture->state == INVERTER_CAPTURE_AFTERMATH)) {
        InverterCaptureRow *const row = &capture->rows[capture->next];
        const uint32_t elapsed = now_ms - capture->last_ms;

        row->current_ca = to_centi(status->current_a);
        row->oc_count = (uint8_t)status->oc_count;
        row->elapsed_ms = (elapsed < UINT8_MAX) ? (uint8_t)elapsed : UINT8_MAX;
        capture->last_ms = now_ms;
        capture->next = next_index(capture->next);
        if (capture->count < INVERTER_CAPTURE_ROWS) {
            capture->count++;
        }

        /* 指令の後の行をためている間に FAULT になったら、FAULT の前後を残す */
        if (tripped && ((capture->state == INVERTER_CAPTURE_WAITING) || !capture->by_fault)) {
            set_trigger(capture, true);
        } else if (capture->now_requested) {
            set_trigger(capture, false);
        } else {
            /* きっかけではない行 */
        }
        if (capture->state == INVERTER_CAPTURE_AFTERMATH) {
            capture->remaining--;
            if (capture->remaining == 0U) {
                capture->state = INVERTER_CAPTURE_SENDING;
                capture->sent = 0U;
            }
        }
    }
}

InverterCaptureRequest inverter_capture_parse(const char *text)
{
    const char *const word = &text[strspn(text, " \t")];
    const size_t len = strcspn(word, " \t");
    size_t i;

    if ((len > 0U) && (word != text) && (word[len + strspn(&word[len], " \t")] == '\0')) {
        for (i = 0U; i < NAME_COUNT; i++) {
            if ((strlen(g_names[i]) == len) && (strncmp(g_names[i], word, len) == 0)) {
                return (InverterCaptureRequest)i;
            }
        }
    }
    return INVERTER_CAPTURE_INVALID;
}

/** @brief 何もためていない状態から始める @param capture 記録 */
static void restart(InverterCapture *capture)
{
    capture->state = capture->enabled ? INVERTER_CAPTURE_WAITING : INVERTER_CAPTURE_STOPPED;
    capture->next = 0U;
    capture->count = 0U;
    capture->now_requested = false;
}

InverterCaptureResult inverter_capture_request(InverterCapture *capture,
                                               InverterCaptureRequest request)
{
    InverterCaptureResult result = INVERTER_CAPTURE_OK;

    switch (request) {
    case INVERTER_CAPTURE_ON:
        capture->enabled = true;
        if (capture->state == INVERTER_CAPTURE_STOPPED) {
            restart(capture);
        }
        break;
    case INVERTER_CAPTURE_OFF:
        capture->enabled = false;
        if (capture->state != INVERTER_CAPTURE_SENDING) { /* 送っている記録は、最後まで送る */
            restart(capture);
        }
        break;
    case INVERTER_CAPTURE_NOW:
        if (!capture->enabled) {
            result = INVERTER_CAPTURE_NOT_ON;
        } else if (capture->state != INVERTER_CAPTURE_WAITING) {
            result = INVERTER_CAPTURE_BUSY;
        } else {
            capture->now_requested = true;
        }
        break;
    case INVERTER_CAPTURE_INVALID:
    default:
        result = INVERTER_CAPTURE_BAD_FORMAT;
        break;
    }
    return result;
}

void inverter_capture_reply(InverterCaptureRequest request, InverterCaptureResult result, char *out,
                            size_t size)
{
    switch (result) {
    case INVERTER_CAPTURE_OK:
        (void)snprintf(out, size, "# ok capture %s", g_names[request]);
        break;
    case INVERTER_CAPTURE_NOT_ON:
        (void)snprintf(out, size, "# error capture 先に capture on を送ってください");
        break;
    case INVERTER_CAPTURE_BUSY:
        (void)snprintf(out, size, "# error capture 前の記録を送り終わるまで待ってください");
        break;
    case INVERTER_CAPTURE_BAD_FORMAT:
    default:
        (void)snprintf(out, size, "# error capture on・off・now のどれかを指定してください");
        break;
    }
}

bool inverter_capture_is_ready(const InverterCapture *capture)
{
    return capture->state == INVERTER_CAPTURE_SENDING;
}

bool inverter_capture_line(InverterCapture *capture, char *line, size_t size)
{
    const size_t oldest = oldest_index(capture);
    size_t i;

    if (capture->sent == 0U) {
        /* 最後の行の時刻から、行の間の時間を引いて、いちばん古い行の時刻にする */
        capture->line_ms = capture->last_ms;
        for (i = 1U; i < capture->count; i++) {
            capture->line_ms -= capture->rows[(oldest + i) % INVERTER_CAPTURE_ROWS].elapsed_ms;
        }
        (void)snprintf(
            line, size, "# capture %s %lu.%03lu %u\n", capture->by_fault ? "fault" : "now",
            (unsigned long)(capture->trigger_ms / MS_PER_S),
            (unsigned long)(capture->trigger_ms % MS_PER_S), (unsigned int)capture->count);
    } else if (capture->sent <= capture->count) {
        const InverterCaptureRow *const row =
            &capture->rows[(oldest + (capture->sent - 1U)) % INVERTER_CAPTURE_ROWS];
        const int magnitude = abs((int)row->current_ca);

        if (capture->sent > 1U) {
            capture->line_ms += row->elapsed_ms;
        }
        if (row->current_ca == NOT_MEASURED) {
            (void)snprintf(
                line, size, "^%lu.%03lu,999.999,%u\n", (unsigned long)(capture->line_ms / MS_PER_S),
                (unsigned long)(capture->line_ms % MS_PER_S), (unsigned int)row->oc_count);
        } else {
            (void)snprintf(line, size, "^%lu.%03lu,%s%d.%02d,%u\n",
                           (unsigned long)(capture->line_ms / MS_PER_S),
                           (unsigned long)(capture->line_ms % MS_PER_S),
                           (row->current_ca < 0) ? "-" : "", magnitude / CENTI, magnitude % CENTI,
                           (unsigned int)row->oc_count);
        }
    } else {
        (void)snprintf(line, size, "# end capture\n");
        return false;
    }
    capture->sent++;
    return true;
}

void inverter_capture_finish(InverterCapture *capture)
{
    restart(capture);
}
