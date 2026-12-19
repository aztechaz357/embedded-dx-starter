/**
 * @file periodic_tasks.c
 * @brief TOPPERS/ASP3 で動かすタスクと割り込みの実装（periodic_tasks.h を参照）
 *
 * タスクどうしと割り込みで共有するデータは、制御の処理（ControlPort）と同じ割り込み禁止区間で守る。
 * ASP3 の loc_cpu は PWM の更新割り込みを止めないので、使わない。割り込み禁止区間の中では、ASP3 の機能を呼ばない。
 */
#include "periodic_tasks.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "inverter_app.h"
#include "kernel_cfg.h"
#ifdef INVERTER_CAPTURE
#include "task_config.h"
#endif

#define OUTPUT_HZ          200U /**< 出力の処理の周波数 [Hz]（5 ms のタスク） */
#define PROTECT_TRIP_COUNT 5U /**< 過電流でトリップするのに要る連続の回数（1 ms ごとの判定） */
#define INDEX_PWM          PERIODIC_COUNT /**< PWM の更新割り込みの、計測結果の添字 */
#define STAT_COUNT         (PERIODIC_COUNT + 1) /**< 計測結果の数 */
#define REPLY_COUNT        4U /**< 送る前の返事をためる数（2 のべき乗） */

/** @brief 周期タスク（または割り込み）1 つの計測結果（時間の単位は CPU のサイクル） */
typedef struct PeriodStat {
    uint32_t count;        /**< 起動した回数 */
    uint32_t last;         /**< 前回起動した時刻 */
    uint32_t interval_min; /**< 起動の間隔の最小 */
    uint32_t interval_max; /**< 起動の間隔の最大 */
    uint32_t exec_max;     /**< 起動してから処理が終わるまでの時間の最大 */
} PeriodStat;

/** @brief 表示のタスクに渡す返事 */
typedef struct QueuedReply {
    bool show_tasks;     /**< true なら、タスクごとの計測結果を送る */
    InverterReply reply; /**< 指令への返事 */
} QueuedReply;

intptr_t g_lost[PERIODIC_COUNT];
volatile uint32_t g_test_load_us;
volatile uint32_t g_test_load_runs;
static PeriodStat g_stat[STAT_COUNT];      /**< 計測結果（排他: 割り込み禁止） */
static QueuedReply g_replies[REPLY_COUNT]; /**< 送る前の返事（排他: 割り込み禁止） */
static uint32_t g_reply_head; /**< 次に入れる位置（排他: 割り込み禁止） */
static uint32_t g_reply_tail; /**< 次に取り出す位置（排他: 割り込み禁止） */

/** @brief すべての計測結果を、まだ計測していない状態に戻す */
static void reset_stats(void)
{
    const unsigned int saved = board_irq_lock();
    int i;

    for (i = 0; i < STAT_COUNT; i++) {
        g_stat[i] = (PeriodStat){.interval_min = UINT32_MAX};
    }
    for (i = 0; i < PERIODIC_COUNT; i++) {
        g_lost[i] = 0;
    }
    board_irq_unlock(saved);
}

/**
 * @brief 起動の間隔を記録する
 * @param stat 計測結果
 * @param now  起動した時刻
 */
static void record_start(PeriodStat *stat, uint32_t now)
{
    const unsigned int saved = board_irq_lock();

    if (stat->count > 0U) {
        const uint32_t interval = now - stat->last; /* 符号なしなので、カウンタが一周しても正しい */

        if (interval < stat->interval_min) {
            stat->interval_min = interval;
        }
        if (interval > stat->interval_max) {
            stat->interval_max = interval;
        }
    }
    stat->last = now;
    stat->count++;
    board_irq_unlock(saved);
}

/**
 * @brief 処理時間を記録する
 * @param stat  計測結果
 * @param start 起動した時刻
 */
static void record_end(PeriodStat *stat, uint32_t start)
{
    const unsigned int saved = board_irq_lock();
    const uint32_t exec = board_cycle_count() - start;

    if (exec > stat->exec_max) {
        stat->exec_max = exec;
    }
    board_irq_unlock(saved);
}

void init_routine(EXINF exinf)
{
    (void)exinf;
    reset_stats();
    inverter_app_init(OUTPUT_HZ, PROTECT_TRIP_COUNT);
}

void pwm_update_handler(void)
{
    const uint32_t start = board_cycle_count();

    record_start(&g_stat[INDEX_PWM], start);
    inverter_app_on_pwm_update();
    record_end(&g_stat[INDEX_PWM], start);
}

void uart_receive_handler(void)
{
    LPUART1_IRQHandler();
    (void)wup_tsk(TSK_COMMAND); /* すでに起こしてあるときのエラーは無視してよい */
}

void cpu_fault_handler(void *excinf)
{
    (void)excinf;
    inverter_app_on_cpu_fault();
}

/** @brief 1 ms ごとの処理（保護の判定。調整用では、その後に電流を 1 ms ごとの記録に残す） */
static void work_1ms(void)
{
    inverter_app_on_protect();
#ifdef INVERTER_CAPTURE
    {
        SYSTIM now = 0U;

        /* 時刻は ASP3 から読むので、起動できなかった回があってもずれない。10 ms ごとの記録は、起動から 10 ms 後を 0 とする */
        (void)get_tim(&now);
        if (now >= PERIOD_10MS_US) {
            inverter_app_on_capture(
                (uint32_t)((now - PERIOD_10MS_US) / 1000U)); /* us を ms にする */
        }
    }
#endif
}

/** @brief 10 ms ごとの処理（記録を残し、表示のタスクを起こす） */
static void work_10ms(void)
{
    inverter_app_on_record();
    if (g_test_load_runs > 0U) {
        g_test_load_runs--;
        board_delay_us(g_test_load_us);
    }
    (void)wup_tsk(TSK_REPORT);
}

void periodic_task(EXINF exinf)
{
    static void (*const works[PERIODIC_COUNT])(void) = {
        work_1ms,               /* 1 ms */
        inverter_app_on_output, /* 5 ms */
        work_10ms,              /* 10 ms */
    };
    PeriodStat *const stat = &g_stat[exinf];

    for (;;) {
        uint32_t start;

        (void)slp_tsk(); /* 周期通知で起こされるまで待つ */
        start = board_cycle_count();
        record_start(stat, start);
        works[exinf]();
        record_end(stat, start);
    }
}

/** @brief 返事を表示のタスクに渡す（いっぱいなら捨てる） @param item 返事 */
static void push_reply(const QueuedReply *item)
{
    const unsigned int saved = board_irq_lock();

    if ((g_reply_head - g_reply_tail) < REPLY_COUNT) {
        g_replies[g_reply_head % REPLY_COUNT] = *item;
        g_reply_head++;
    }
    board_irq_unlock(saved);
}

/** @brief 返事を 1 つ取り出す @param[out] item 返事 @return 取り出せたら true */
static bool pop_reply(QueuedReply *item)
{
    const unsigned int saved = board_irq_lock();
    const bool found = g_reply_head != g_reply_tail;

    if (found) {
        *item = g_replies[g_reply_tail % REPLY_COUNT];
        g_reply_tail++;
    }
    board_irq_unlock(saved);
    return found;
}

void command_task(EXINF exinf)
{
    char line[INVERTER_LINE_SIZE];

    (void)exinf;
    for (;;) {
        while (board_uart_read_line(line, sizeof line)) {
            QueuedReply item = {.show_tasks = strcmp(line, "timing tasks") == 0};

            if (!item.show_tasks) {
                if (strcmp(line, "timing reset") == 0) {
                    reset_stats();
                }
                inverter_app_execute(line, &item.reply);
            }
            if (item.show_tasks || (item.reply.kind != INVERTER_REPLY_NONE)) {
                push_reply(&item);
                (void)wup_tsk(TSK_REPORT);
            }
        }
        (void)slp_tsk(); /* UART で次の文字が届くまで待つ */
    }
}

/** @brief 計測結果を、周期タスクと PWM の更新割り込みごとに 1 行ずつ送る */
static void send_task_timing(void)
{
    static const char *const names[STAT_COUNT] = {"1ms", "5ms", "10ms", "pwm"};
    int i;

    for (i = 0; i < STAT_COUNT; i++) {
        char line[INVERTER_LINE_SIZE];
        const unsigned int saved = board_irq_lock(); /* 同じ時点の値をまとめて読む */
        const PeriodStat stat = g_stat[i];
        const intptr_t lost = (i < PERIODIC_COUNT) ? g_lost[i] : 0;

        board_irq_unlock(saved);
        if (stat.count < 2U) {
            (void)snprintf(line, sizeof line, "# task=%s not measured\n", names[i]);
        } else {
            (void)snprintf(line, sizeof line,
                           "# task=%s count=%lu lost=%d interval_min=%lu interval_max=%lu "
                           "exec_max=%lu cycles\n",
                           names[i], (unsigned long)stat.count, (int)lost,
                           (unsigned long)stat.interval_min, (unsigned long)stat.interval_max,
                           (unsigned long)stat.exec_max);
        }
        board_uart_write(line);
    }
}

void report_task(EXINF exinf)
{
    QueuedReply item;

    (void)exinf;
    for (;;) {
        (void)slp_tsk(); /* 記録か返事ができるまで待つ */
        inverter_app_report();
        while (pop_reply(&item)) {
            if (item.show_tasks) {
                send_task_timing();
            } else {
                inverter_app_send_reply(&item.reply);
            }
        }
    }
}
