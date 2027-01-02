/**
 * @file firmware/inverter_app.c
 * @brief NUCLEO-G474RE のファームウェアの本体の実装（inverter_app.h を参照）
 *
 * PC の sim_inv と同じ Application 層・Middleware 層を、HAL 層の実機の実装と組み合わせる。UART の入出力は
 * sim_inv の実時間モードと同じ形式なので、波形表示ツール（tools/waveform-viewer）をそのままつなげられる。
 *
 * - 出力: 制御周期ごとに CSV を 1 行（time_s,state,freq_hz,voltage_v,current_a）。`#` で始まる行は通知
 * - 入力: `run <Hz>` / `stop` / `reset`、`timing`（制御周期のジッタを表示）、`timing reset`（計測をやり直す）
 * - 調整用のファームウェア（INVERTER_TUNE を定義してビルドしたもの）だけ: 設定値と変数の指令（inverter_tune.h）
 */
#include "inverter_app.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "control_task.h"
#include "inverter_io.h"
#ifdef INVERTER_TUNE
#include "inverter_tune.h"
#endif
#ifdef INVERTER_CAPTURE
#include "inverter_capture.h"
#endif
#include "sim_command.h"
#include "stm32_inverter.h"

#define FAULT_BLINK_N 10U /**< FAULT のときに LED を反転する間隔 [記録の回数] */
/** @brief CSV に出す電流の上限 [A]（計測できないときの無限大を、表示ツールが読める数にする） */
#define MAX_SHOWN_A 999.999f

static Stm32Inverter g_inverter; /**< 実機インバータ（HAL 層） */
static ControlTask g_task;       /**< 制御周期の処理 */
static ControlStatus g_recorded; /**< 次に送る記録（排他: 割り込み禁止） */
static uint32_t g_record_count;  /**< 記録した回数（排他: 割り込み禁止） */
#ifdef INVERTER_TUNE
/** @brief 選んだ変数（送る処理だけが読み書きするので、排他はいらない） */
static InverterWatch g_watch;
static Stm32Measure
    g_recorded_measure; /**< g_recorded と同じときの、実機インバータの値（排他: 割り込み禁止） */
#endif
#ifdef INVERTER_CAPTURE
static InverterCapture g_capture; /**< 1 ms ごとの記録（排他: 割り込み禁止） */
#endif

void inverter_app_on_pwm_update(void)
{
    /* 電圧と周波数を組で読むため、割り込み禁止区間で処理する */
    const unsigned int saved = board_irq_lock();

    stm32_inverter_on_pwm_update(&g_inverter);
    board_irq_unlock(saved);
}

void inverter_app_on_control_period(void)
{
    control_task_on_timer(&g_task);
    inverter_app_on_record();
}

void inverter_app_on_protect(void)
{
    control_task_on_protect(&g_task);
}

void inverter_app_on_output(void)
{
    control_task_on_control(&g_task);
}

void inverter_app_on_record(void)
{
    const unsigned int saved = board_irq_lock(); /* 番号と状態を組で残す */

    g_recorded = control_task_get_status(&g_task);
#ifdef INVERTER_TUNE
    stm32_inverter_measure(&g_inverter, &g_recorded_measure);
#endif
    g_record_count++;
    board_irq_unlock(saved);
}

#ifdef INVERTER_CAPTURE
void inverter_app_on_capture(uint32_t now_ms)
{
    const ControlStatus status = control_task_get_status(&g_task);
    const unsigned int saved = board_irq_lock();

    inverter_capture_record(&g_capture, now_ms, &status);
    board_irq_unlock(saved);
}
#endif

void inverter_app_on_cpu_fault(void)
{
    board_force_pwm_off();
    for (;;) {
    }
}

/**
 * @brief 小数を、決まった桁数の文字列にする（printf の %f は大きなライブラリが要るため使わない）
 * @param[out] out  文字列
 * @param size      out の大きさ [byte]
 * @param value     値
 * @param scale     10 の（小数の桁数）乗
 * @param digits    小数の桁数
 */
static void format_fixed(char *out, size_t size, float value, long scale, int digits)
{
    const long scaled = lroundf(value * (float)scale);
    const long magnitude = (scaled < 0L) ? -scaled : scaled;

    (void)snprintf(out, size, "%s%ld.%0*ld", (scaled < 0L) ? "-" : "", magnitude / scale, digits,
                   magnitude % scale);
}

/**
 * @brief 記録 1 回分の CSV を送る
 * @param tick   制御周期の番号（0 から）
 * @param status その周期の状態
 * @trace SPEC-FW-002
 */
static void send_row(uint32_t tick, const ControlStatus *status)
{
    char freq[16];
    char voltage[16];
    char current[16];
    char line[96];
    const uint32_t seconds = tick / INVERTER_RECORD_HZ;
    const uint32_t hundredths =
        tick % INVERTER_RECORD_HZ; /* INVERTER_RECORD_HZ が 100 なので 0.01 s 単位 */

    format_fixed(freq, sizeof freq, status->freq_hz, 100L, 2);
    format_fixed(voltage, sizeof voltage, status->voltage_v, 100L, 2);
    format_fixed(current, sizeof current,
                 fmaxf(-MAX_SHOWN_A, fminf(status->current_a, MAX_SHOWN_A)), 1000L, 3);
    (void)snprintf(line, sizeof line, "%lu.%02lu,%s,%s,%s,%s\n", (unsigned long)seconds,
                   (unsigned long)hundredths, app_state_name(status->state), freq, voltage,
                   current);
    board_uart_write(line);
}

/** @brief 制御周期の計測結果 [CPU のサイクル] を送る @trace SPEC-FW-003 */
static void send_timing(void)
{
    ControlTiming t;
    char line[128];

    if (!control_task_get_timing(&g_task, &t)) {
        board_uart_write("# timing: not measured\n");
        return;
    }
    (void)snprintf(line, sizeof line,
                   "# timing: interval_min=%u interval_max=%u jitter_max=%u exec_max=%u cycles\n",
                   t.interval_min, t.interval_max, t.deviation_max, t.exec_max);
    board_uart_write(line);
}

/**
 * @brief 状態を LED に出す（RUN で点灯、FAULT で点滅、STOP で消灯）
 * @param tick  制御周期の番号
 * @param state 状態
 */
static void show_state(uint32_t tick, InvState state)
{
    board_led_set((state == INV_STATE_RUN) ||
                  ((state == INV_STATE_FAULT) && (((tick / FAULT_BLINK_N) % 2U) == 0U)));
}

void inverter_app_init(unsigned int control_hz, unsigned int oc_trip_count)
{
    static const Stm32InverterConfig inverter_cfg = {
        .timer_clock_hz = BOARD_CLOCK_HZ,
        .carrier_hz = 10000U,
        .dead_time_ns = 1000U,
        .vdc_v = 320.0f,
        .max_duty = 0.95f,
        .current_a_per_count = 0.02f,
        .current_offset_count = 2048.0f,
        .adc_channel_u = 1U,
        .adc_channel_v = 2U,
    };
    const VfConfig vf_cfg = {.v_per_hz = 4.0f,
                             .max_voltage_v = 200.0f,
                             .accel_rate_hz_s = 50.0f,
                             .oc_threshold_a = 15.0f,
                             .oc_trip_count = oc_trip_count};
    static const ControlPort port = {board_irq_lock, board_irq_unlock, board_cycle_count};
    static HalInverter hal;
    InverterIo io;

    board_init();
    if (!board_inverter_init(&g_inverter, &inverter_cfg)) {
        board_uart_write("# init error: gate is kept off\n");
        for (;;) { /* ゲートは遮断のまま。速い点滅で知らせる */
            board_led_set(true);
            board_delay_us(100000U);
            board_led_set(false);
            board_delay_us(100000U);
        }
    }
    hal = stm32_inverter_as_hal(&g_inverter);
    inverter_io_init(&io, &hal);
    control_task_init(&g_task, &port, &io, &vf_cfg, 1.0f / (float)control_hz,
                      BOARD_CLOCK_HZ / control_hz);
    board_uart_write("time_s,state,freq_hz,voltage_v,current_a\n");
}

#ifdef INVERTER_CAPTURE
/** @brief 1 ms ごとの記録があれば、決まった数の行だけ送る @trace SPEC-FW-016 */
static void send_capture(void)
{
    /* 10 ms ごとに送る行の数。UART で送れる量から決めた（変数を選んでいるときは少なくする） */
    const unsigned int lines = (g_watch.count > 0U) ? 1U : 3U;
    unsigned int saved = board_irq_lock();
    bool sending = inverter_capture_is_ready(&g_capture);
    unsigned int i;

    board_irq_unlock(saved);
    for (i = 0U; (i < lines) && sending; i++) {
        char line[INVERTER_LINE_SIZE];

        sending = inverter_capture_line(&g_capture, line, sizeof line);
        board_uart_write(line);
        if (!sending) {
            saved = board_irq_lock();
            inverter_capture_finish(&g_capture);
            board_irq_unlock(saved);
        }
    }
}
#endif

/** @brief 新しい記録があれば、1 回分を送る @return 送ったら true */
static bool report_record(void)
{
    static uint32_t sent;                        /* 最後に送った周期の回数 */
    const unsigned int saved = board_irq_lock(); /* 番号と状態を組で読む */
    const uint32_t count = g_record_count;
    const ControlStatus status = g_recorded;
#ifdef INVERTER_TUNE
    const InverterSignals signals = {status, g_recorded_measure};
#endif

    board_irq_unlock(saved);
    if (count == sent) {
        return false;
    }
    sent = count; /* 送信が間に合わなかった周期は飛ばす */
    send_row(count - 1U, &status);
#ifdef INVERTER_TUNE
    if (g_watch.count > 0U) {
        char line[INVERTER_LINE_SIZE];

        inverter_tune_row(&g_watch, count - 1U, &signals, line, sizeof line);
        board_uart_write(line);
    }
#endif
    show_state(count, status.state);
    return true;
}

void inverter_app_report(void)
{
#ifdef INVERTER_CAPTURE
    if (report_record()) {
        send_capture();
    }
#else
    (void)report_record();
#endif
}

#ifdef INVERTER_TUNE
/**
 * @brief 設定値か変数の指令を実行し、返事を作る
 * @param text       指令の行
 * @param[out] reply 返事
 */
static void execute_tune(const char *text, InverterReply *reply)
{
    const unsigned int saved = board_irq_lock();
    const uint32_t next = g_record_count; /* 変えた値を使い始める行の番号 */

    board_irq_unlock(saved);
    inverter_tune_execute(text, &g_task, next, reply);
}

/** @brief 一覧の返事を送る。長いので、1 行ごとに新しい記録も送り、CSV の行が抜けないようにする。
 *  その間、1 ms ごとの記録は送らない
 *  @param kind 一覧の種類 */
static void send_list(InverterReplyKind kind)
{
    char line[INVERTER_LINE_SIZE];
    size_t i = 0U;

#ifdef INVERTER_CAPTURE
    if (kind == INVERTER_REPLY_VARS) { /* 1 ms ごとの記録ができることを知らせる */
        board_uart_write("# capture 1\n");
    }
#endif
    while (inverter_tune_list_line(kind, &g_task, i, line, sizeof line)) {
        board_uart_write(line);
        (void)report_record();
        i++;
    }
}
#endif

#ifdef INVERTER_CAPTURE
/**
 * @brief 1 ms ごとの記録の指令を実行し、返事を作る
 * @param text       指令の名前より後ろの文字列
 * @param[out] reply 返事
 * @trace SPEC-FW-016
 */
static void execute_capture(const char *text, InverterReply *reply)
{
    const InverterCaptureRequest request = inverter_capture_parse(text);
    const unsigned int saved = board_irq_lock();
    const InverterCaptureResult result = inverter_capture_request(&g_capture, request);

    board_irq_unlock(saved);
    reply->kind = INVERTER_REPLY_TEXT;
    inverter_capture_reply(request, result, reply->reason, sizeof reply->reason);
}
#endif

void inverter_app_execute(const char *line, InverterReply *reply)
{
    SimCommand cmd;
    SimCmdParseResult result;

    reply->kind = INVERTER_REPLY_NONE;
    reply->reason[0] = '\0';
    if (strcmp(line, "timing") == 0) {
        reply->kind = INVERTER_REPLY_TIMING;
        return;
    }
    if (strcmp(line, "timing reset") == 0) {
        control_task_reset_timing(&g_task);
        return;
    }
#ifdef INVERTER_CAPTURE
    {
        static const char name[] = "capture"; /* 1 ms ごとの記録の指令の名前 */
        const size_t length = strlen(name);

        if (strncmp(line, name, length) == 0) {
            execute_capture(&line[length], reply);
            return;
        }
    }
#endif
    result = sim_command_parse(line, &cmd, reply->reason, sizeof reply->reason);
    if (result == SIM_CMD_PARSE_EMPTY) {
        return;
    }
    if (result == SIM_CMD_PARSE_OK) {
        switch (cmd.kind) {
        case SIM_CMD_RUN:
            control_task_start(&g_task, (float)cmd.value);
            return;
        case SIM_CMD_STOP:
            control_task_stop(&g_task);
            return;
        case SIM_CMD_RESET:
            control_task_reset_fault(&g_task);
            return;
#ifdef INVERTER_TUNE
        case SIM_CMD_DEBUG:
            execute_tune(cmd.text, reply);
            return;
#endif
        case SIM_CMD_LOAD:
        case SIM_CMD_QUIT:
        default:
            (void)snprintf(reply->reason, sizeof reply->reason, "simulator only");
            break;
        }
    }
    reply->kind = INVERTER_REPLY_ERROR;
}

void inverter_app_send_reply(const InverterReply *reply)
{
    if (reply->kind == INVERTER_REPLY_TIMING) {
        send_timing();
    } else if (reply->kind == INVERTER_REPLY_ERROR) {
        board_uart_write("# command error: ");
        board_uart_write(reply->reason);
        board_uart_write("\n");
#ifdef INVERTER_TUNE
    } else if (reply->kind != INVERTER_REPLY_NONE) {
        if ((reply->kind == INVERTER_REPLY_PARAMS) || (reply->kind == INVERTER_REPLY_VARS)) {
            send_list(reply->kind);
        } else {
            board_uart_write(reply->reason);
            board_uart_write("\n");
            if (reply->kind == INVERTER_REPLY_WATCH) { /* 返事の後の行から、新しい選択で送る */
                g_watch = reply->watch;
            }
        }
#endif
    } else {
        /* 返事はない */
    }
}
