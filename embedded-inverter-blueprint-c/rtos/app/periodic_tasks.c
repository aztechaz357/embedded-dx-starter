/**
 * @file periodic_tasks.c
 * @brief TOPPERS/ASP3 で動かす 1 ms・5 ms・10 ms のタスクの実装
 */
#include "periodic_tasks.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "kernel_cfg.h"

#define LINE_SIZE       128U  /**< UART の 1 行の最大の長さ [byte] */
#define COMMAND_POLL_US 10000 /**< UART の受信を確かめる間隔 [us] */
#define MAX_LOAD_MS     20L   /**< load で指定できる時間の上限 [ms] */
#define MAX_LOAD_RUNS   100L  /**< load で指定できる回数の上限 */
#define LED_TOGGLE_N    50U   /**< LED を反転する間隔 [10 ms のタスクの起動回数] */

/** @brief 周期タスク 1 つの計測結果（時間の単位は CPU のサイクル） */
typedef struct PeriodStat {
    uint32_t count;        /**< 起動した回数 */
    uint32_t last;         /**< 前回起動した時刻 */
    uint32_t interval_min; /**< 起動の間隔の最小 */
    uint32_t interval_max; /**< 起動の間隔の最大 */
    uint32_t exec_max;     /**< 起動してから処理が終わるまでの時間の最大 */
} PeriodStat;

intptr_t g_lost[PERIODIC_COUNT];
static PeriodStat g_stat[PERIODIC_COUNT]; /**< 計測結果（排他: loc_cpu） */
static uint32_t g_load_us;   /**< 10 ms のタスクの負荷 [us]（排他: loc_cpu） */
static uint32_t g_load_runs; /**< 負荷を掛ける残りの回数（排他: loc_cpu） */

/** @brief すべての計測結果を、まだ計測していない状態に戻す */
static void reset_stats(void)
{
    int i;

    (void)loc_cpu();
    for (i = 0; i < PERIODIC_COUNT; i++) {
        g_stat[i] = (PeriodStat){.interval_min = UINT32_MAX};
        g_lost[i] = 0;
    }
    (void)unl_cpu();
}

/**
 * @brief 起動の間隔を記録する
 * @param stat 計測結果
 * @param now  起動した時刻
 */
static void record_start(PeriodStat *stat, uint32_t now)
{
    (void)loc_cpu();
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
    (void)unl_cpu();
}

/**
 * @brief 処理時間を記録する
 * @param stat 計測結果
 * @param exec 起動してから処理が終わるまでの時間
 */
static void record_end(PeriodStat *stat, uint32_t exec)
{
    (void)loc_cpu();
    if (exec > stat->exec_max) {
        stat->exec_max = exec;
    }
    (void)unl_cpu();
}

/**
 * @brief 10 ms のタスクが、今回掛ける負荷を取り出す
 * @return 負荷 [us]。掛けないときは 0
 */
static uint32_t take_load_us(void)
{
    uint32_t load_us = 0U;

    (void)loc_cpu();
    if (g_load_runs > 0U) {
        g_load_runs--;
        load_us = g_load_us;
    }
    (void)unl_cpu();
    return load_us;
}

void periodic_task(EXINF exinf)
{
    PeriodStat *const stat = &g_stat[exinf];
    uint32_t runs = 0U;

    for (;;) {
        uint32_t start;

        (void)slp_tsk(); /* 周期通知で起こされるまで待つ */
        start = board_cycle_count();
        record_start(stat, start);

        /* 制御の処理は、ここに入れる予定。今は 10 ms のタスクの負荷と LED だけ */
        if (exinf == INDEX_10MS) {
            runs++;
            board_led_set(((runs / LED_TOGGLE_N) % 2U) != 0U);
            board_delay_us(take_load_us());
        }
        record_end(stat, board_cycle_count() - start);
    }
}

/** @brief 計測結果を、周期タスクごとに 1 行ずつ表示する */
static void send_timing(void)
{
    static const char *const names[PERIODIC_COUNT] = {"1ms", "5ms", "10ms"};
    int i;

    for (i = 0; i < PERIODIC_COUNT; i++) {
        char line[LINE_SIZE];
        PeriodStat stat;
        intptr_t lost;

        (void)loc_cpu(); /* 同じ時点の値をまとめて読む */
        stat = g_stat[i];
        lost = g_lost[i];
        (void)unl_cpu();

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

/**
 * @brief `load <ms> <回数>` の引数を読み、負荷を設定する
 * @param text `load ` の後ろの文字列
 * @return 引数が正しければ true
 */
static bool set_load(const char *text)
{
    char *ms_end;
    char *runs_end;
    const long ms = strtol(text, &ms_end, 10);
    const long runs = strtol(ms_end, &runs_end, 10);

    if ((ms_end == text) || (runs_end == ms_end) || (*runs_end != '\0')) {
        return false;
    }
    if ((ms < 1L) || (ms > MAX_LOAD_MS) || (runs < 1L) || (runs > MAX_LOAD_RUNS)) {
        return false;
    }
    (void)loc_cpu();
    g_load_us = (uint32_t)ms * 1000U;
    g_load_runs = (uint32_t)runs;
    (void)unl_cpu();
    return true;
}

/**
 * @brief UART で受け取った 1 行を実行する
 * @param line 1 行
 */
static void handle_line(const char *line)
{
    static const char load[] = "load ";

    if (line[0] == '\0') {
        return;
    }
    if (strcmp(line, "timing") == 0) {
        send_timing();
        return;
    }
    if (strcmp(line, "timing reset") == 0) {
        reset_stats();
        return;
    }
    if ((strncmp(line, load, sizeof load - 1U) == 0) && set_load(&line[sizeof load - 1U])) {
        return;
    }
    board_uart_write("# command error\n");
}

void command_task(EXINF exinf)
{
    char line[LINE_SIZE];

    (void)exinf;
    reset_stats();
    board_uart_write("# ASP3 periodic tasks: 1 ms, 5 ms, 10 ms\n");
    for (;;) {
        while (board_uart_read_line(line, sizeof line)) {
            handle_line(line);
        }
        (void)dly_tsk(COMMAND_POLL_US);
    }
}
