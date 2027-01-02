/**
 * @file stm32_inverter.h
 * @brief [HAL 層] STM32G4 の TIM1・ADC による三相インバータ
 *
 * `stm32_inverter_as_hal()` で HAL インタフェース（HalInverter）を生成し、main が Middleware 層（inverter_io）につなぐ。
 *
 * @par 使い方
 * 1. ボードの初期化（main 側）: クロック、ピン（TIM1 の CH1〜3 / CH1N〜3N、ADC の入力、TIM1 の BKIN）、
 *    TIM1 と ADC のクロック供給。どちらの周辺回路もリセット直後の状態にしておく
 * 2. stm32_inverter_init() を呼ぶ。false なら運転しない
 * 3. TIM1 の更新割り込みで stm32_inverter_on_pwm_update() を呼ぶ（キャリア周期ごと）
 * 4. 制御周期ごとに app_tick() を呼ぶ
 *
 * 3 と 4 を別々の割り込みで行うときは、control_task を使い、3 も同じ割り込み禁止区間で囲む
 * （電圧と周波数の指令を、同じ周期の組で読むため）。
 *
 * @par ハードウェアによる遮断
 * TIM1 のブレーキ入力（BKIN 端子、Low で遮断）に、過電流検出回路やゲートドライバの異常出力をつなぐ。
 * Low になると、ソフトウェアを介さずに全相の上下アームがオフになり、Application 層は次の制御周期で FAULT になる。
 * 使わないときは High に固定する。
 *
 * @par 電流計測の故障
 * 前の制御周期から AD 変換が 1 回も終わっていなければ、電流を無限大と報告し、Application 層は FAULT になる。
 * そのため、制御周期はキャリア周期より長くする。
 *
 * @warning 実機では未確認。
 */
#ifndef STM32_INVERTER_H
#define STM32_INVERTER_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_inverter.h"
#include "stm32_pwm_calc.h"
#include "stm32_registers.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 使用する周辺回路と待ち時間の関数（テストではメモリ上の構造体と模擬の待ちに差し替える） */
typedef struct Stm32InverterPort {
    TIM_TypeDef *tim;               /**< PWM タイマ（TIM1） */
    ADC_TypeDef *adc;               /**< 電流計測用 ADC（ADC1 または ADC2） */
    ADC_Common_TypeDef *adc_common; /**< ADC の共通レジスタ（ADC12_COMMON） */
    void (*delay_us)(uint32_t us);  /**< 指定した時間 [µs] 以上待つ関数 */
} Stm32InverterPort;

/** @brief 実機インバータの設定（ボードとパワー回路で決まる値） */
typedef struct Stm32InverterConfig {
    uint32_t timer_clock_hz; /**< TIM1 のクロック [Hz] */
    uint32_t carrier_hz;     /**< PWM のキャリア周波数 [Hz] */
    uint32_t dead_time_ns;   /**< 上下アームのデッドタイム [ns] */
    float vdc_v;             /**< 直流電圧 [V]（固定値として扱う） */
    float max_duty;          /**< デューティ比の上限（0.5 より大きく 1.0 以下） */
    float current_a_per_count; /**< 電流センサの換算係数 [A/カウント]（符号で向きを表す） */
    float current_offset_count; /**< 0 A のときの ADC 値 [カウント] */
    uint32_t adc_channel_u;     /**< U 相電流の ADC チャネル（1〜18） */
    uint32_t adc_channel_v;     /**< V 相電流の ADC チャネル（1〜18） */
} Stm32InverterConfig;

/** @brief 実機インバータの状態 */
typedef struct Stm32Inverter {
    Stm32InverterPort port;   /**< 周辺回路 */
    Stm32InverterConfig cfg;  /**< 設定 */
    volatile float voltage_v; /**< 線間電圧の指令（実効値）[V] */
    volatile float freq_hz;   /**< 出力周波数の指令 [Hz] */
    volatile bool gate_on;    /**< ゲート有効フラグ */
    float phase_turns; /**< U 相の位相 [回転]（書くのは更新割り込みだけ） */
    float iu_a;        /**< 直近に読んだ U 相の電流 [A] */
    float iv_a;        /**< 直近に読んだ V 相の電流 [A] */
} Stm32Inverter;

/**
 * @brief TIM1 と ADC を設定し、ゲート遮断のままキャリアと電流計測を始める
 *
 * @param inv  実機インバータ
 * @param port 周辺回路（内容はコピーされる）
 * @param cfg  設定（内容はコピーされる）
 * @return 成功なら true。設定が範囲外、または ADC が応答しないときは false（ゲートは遮断のまま）
 * @trace SPEC-HW-003 SPEC-HW-006 SPEC-HW-009 SPEC-HW-010
 */
bool stm32_inverter_init(Stm32Inverter *inv, const Stm32InverterPort *port,
                         const Stm32InverterConfig *cfg);

/**
 * @brief PWM タイマの更新割り込みの処理（位相を進めて三相のデューティ比を更新する）
 * @param inv 実機インバータ
 * @trace SPEC-HW-002 SPEC-HW-003
 */
void stm32_inverter_on_pwm_update(Stm32Inverter *inv);

/**
 * @brief 観測のために、今の値をまとめて読む（出力と保護の動作には影響しない）
 *
 * 電流は ADC を読み直さず、保護の判定で読んだ値を返す。読み直すと変換終了の記録が消え、
 * 次の判定が計測の故障と誤るためである。
 * 更新割り込みと制御周期の割り込みが書く値を読むので、割り込み禁止区間で呼ぶ。
 *
 * @param inv          実機インバータ
 * @param[out] measure 今の値
 * @trace SPEC-HW-018
 */
void stm32_inverter_measure(const Stm32Inverter *inv, Stm32Measure *measure);

/**
 * @brief 実機インバータを HAL インタフェースとして公開する
 * @param inv 実機インバータ（HAL の ctx として保持される）
 * @return HalInverter（関数ポインタテーブル）
 * @trace SPEC-HW-001
 */
HalInverter stm32_inverter_as_hal(Stm32Inverter *inv);

#ifdef __cplusplus
}
#endif

#endif /* STM32_INVERTER_H */
