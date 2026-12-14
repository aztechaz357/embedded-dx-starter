/**
 * @file sim_clock.h
 * @brief 実時間モード用の時計（単調増加する時刻と、指定時刻までの待機）
 *
 * OS ごとの実装の違い（Windows: QueryPerformanceCounter / Linux: clock_gettime）を隠す。
 * 層の外（app_main）の部品で、制御ロジックからは使わない。
 */
#ifndef SIM_CLOCK_H
#define SIM_CLOCK_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 待機の精度を上げる（Windows ではタイマ分解能を 1 ms にする）
 *
 * sim_clock_end と対で呼ぶ。
 */
void sim_clock_begin(void);

/** @brief sim_clock_begin で変えた設定を元に戻す */
void sim_clock_end(void);

/**
 * @brief 単調増加する時計の現在値
 * @return 任意の起点からの経過時間 [s]
 */
double sim_clock_now_s(void);

/**
 * @brief 時計が指定の時刻に達するまで待つ（過ぎていればすぐ戻る）
 * @param t_s sim_clock_now_s と同じ起点の時刻 [s]
 * @trace SPEC-SIM-005
 */
void sim_clock_sleep_until(double t_s);

#ifdef __cplusplus
}
#endif

#endif /* SIM_CLOCK_H */
