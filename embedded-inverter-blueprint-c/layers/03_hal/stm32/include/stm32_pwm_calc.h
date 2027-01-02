/**
 * @file stm32_pwm_calc.h
 * @brief [HAL 層] PWM の計算（レジスタに触らない純粋関数）
 */
#ifndef STM32_PWM_CALC_H
#define STM32_PWM_CALC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 相の数（U・V・W） */
#define STM32_PWM_PHASES 3

/** @brief 観測のために読み出す、実機インバータの今の値（配列は U・V・W 相の順） */
typedef struct Stm32Measure {
    bool gate_on; /**< ゲートが有効か（ハードウェアが遮断した後は false） */
    float
        current_a[STM32_PWM_PHASES]; /**< 保護の判定に使った相電流 [A]（計測できなければ無限大） */
    float voltage_v[STM32_PWM_PHASES]; /**< 出している相電圧の、キャリア周期の平均 [V] */
    float duty[STM32_PWM_PHASES]; /**< デューティ比（上アームのオン比率） */
    float phase_rad;              /**< U 相の位相 [rad]（0 以上 2π 未満） */
} Stm32Measure;

/**
 * @brief デッドタイムをタイマの DTG 値（TIMx_BDTR の下位 8 ビット）に変換する
 *
 * DTG は長くなるほど刻みが粗くなる（1・2・8・16 クロック）。指定より短くならないよう切り上げる。
 *
 * @param timer_clock_hz タイマのクロック [Hz]（CKD = 0 のとき、デッドタイム生成のクロックと同じ）
 * @param dead_time_ns   デッドタイム [ns]
 * @param dtg            [out] DTG 値（false のときは変更しない）
 * @return 設定できる範囲（1〜1008 クロック）なら true
 * @trace SPEC-HW-004
 */
bool stm32_pwm_calc_dead_time(uint32_t timer_clock_hz, uint32_t dead_time_ns, uint8_t *dtg);

/**
 * @brief 三相のデューティ比（上アームのオン比率）を計算する
 *
 * 各相の正弦波に、三相の最大値と最小値の中点を打ち消す零相電圧を加える。線間電圧は変わらず、
 * 直流電圧を使い切れる（線間の振幅 = 直流電圧まで正弦波を出せる）。
 *
 * @param voltage_v    線間電圧の実効値 [V]
 * @param vdc_v        直流電圧 [V]（正の値）
 * @param phase_turns  U 相の位相 [回転]（1.0 で 1 周期）
 * @param max_duty     デューティ比の上限（下限は 1 - max_duty）
 * @param duty         [out] U・V・W 相のデューティ比
 * @trace SPEC-HW-002 SPEC-HW-005
 */
void stm32_pwm_calc_duty(float voltage_v, float vdc_v, float phase_turns, float max_duty,
                         float duty[STM32_PWM_PHASES]);

/**
 * @brief デューティ比から、モータの中性点に対する相電圧（キャリア周期の平均）を計算する
 * @param duty      U・V・W 相のデューティ比
 * @param vdc_v     直流電圧 [V]
 * @param voltage_v [out] U・V・W 相の電圧 [V]（和は 0）
 * @trace SPEC-HW-018
 */
void stm32_pwm_calc_phase_voltage(const float duty[STM32_PWM_PHASES], float vdc_v,
                                  float voltage_v[STM32_PWM_PHASES]);

/**
 * @brief 二相の電流から、三相のうち絶対値が最大の相の電流を返す
 *
 * W 相は三相の和が 0 であることから求める。三相が平衡していれば、どの瞬間に測っても
 * 戻り値の絶対値は振幅の 86.6% 以上になる（1 相だけを見ると 0 A の瞬間がある）。
 *
 * @param iu_a U 相の電流 [A]
 * @param iv_a V 相の電流 [A]
 * @return 絶対値が最大の相の電流 [A]（符号付き）
 * @trace SPEC-HW-007
 */
float stm32_pwm_calc_peak_current(float iu_a, float iv_a);

#ifdef __cplusplus
}
#endif

#endif /* STM32_PWM_CALC_H */
