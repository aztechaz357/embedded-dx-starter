/**
 * @file control_vf.h
 * @brief [Middleware 層] V/f 一定制御・加減速ランプ・過電流保護ロジック（連続 N 回の判定器を含む）
 *
 * 共通ライブラリ（lib_math）だけを使う純粋ロジック（ハードウェア・標準ライブラリ非依存）。
 * コンポーネントテストは tests/component/test_middleware_vf.cpp を参照。
 */
#ifndef CONTROL_VF_H
#define CONTROL_VF_H

#include <stdbool.h>

#include "control_param.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief V/f 制御パラメータ */
typedef struct VfConfig {
    float v_per_hz;        /**< V/f 比 [V/Hz] */
    float max_voltage_v;   /**< 出力電圧上限 [V] */
    float accel_rate_hz_s; /**< 加減速レート [Hz/s]（加速・減速共通） */
    float oc_threshold_a;  /**< 過電流しきい値 [A]（絶対値で判定） */
    /** 過電流でトリップするのに要る、過電流の判定が連続した回数（0 なら、安全のため必ずトリップする） */
    unsigned int oc_trip_count;
} VfConfig;

/**
 * @brief 10 ms ごとに判定するときの VfConfig::oc_trip_count の標準の値（要求仕様の oc_trip_count）
 * @trace SPEC-PROT-011
 */
#define OC_TRIP_COUNT 3U

/** @brief 過電流の連続 N 回判定器（N は oc_filter_update に渡す） */
typedef struct OcFilter {
    unsigned int count; /**< 過電流の判定が連続した制御周期の数（N で飽和する） */
} OcFilter;

/** @brief 動作中に変えられる制御パラメータ */
typedef enum VfParam {
    VF_PARAM_V_PER_HZ = 0, /**< VfConfig::v_per_hz */
    VF_PARAM_ACCEL_RATE,   /**< VfConfig::accel_rate_hz_s */
    VF_PARAM_MAX_VOLTAGE,  /**< VfConfig::max_voltage_v */
    VF_PARAM_OC_THRESHOLD, /**< VfConfig::oc_threshold_a */
    VF_PARAM_OC_TRIP_COUNT /**< VfConfig::oc_trip_count */
} VfParam;

#define VF_MIN_V_PER_HZ        0.5f   /**< V/f 比の最小 [V/Hz] */
#define VF_MAX_V_PER_HZ        8.0f   /**< V/f 比の最大 [V/Hz] */
#define VF_MIN_ACCEL_RATE_HZ_S 1.0f   /**< 加減速レートの最小 [Hz/s] */
#define VF_MAX_ACCEL_RATE_HZ_S 200.0f /**< 加減速レートの最大 [Hz/s] */
#define VF_MIN_MAX_VOLTAGE_V   10.0f  /**< 出力電圧上限の最小 [V] */
#define VF_MIN_OC_THRESHOLD_A  1.0f   /**< 過電流しきい値の最小 [A] */

/** @brief V/f 制御器の状態 */
typedef struct VfController {
    VfConfig cfg;  /**< 制御パラメータ（vf_set_param で変えられる） */
    VfConfig base; /**< 初期化のときのパラメータ（保護と上限の値は、これより緩くできない） */
    float freq_hz; /**< 現在の出力周波数 [Hz] */
    float target_hz; /**< 目標周波数 [Hz] */
} VfController;

/**
 * @brief 制御器を初期化する（周波数・目標とも 0 Hz）
 * @param vf  制御器
 * @param cfg 制御パラメータ（コピーされる）
 * @trace SPEC-CMD-001
 */
void vf_init(VfController *vf, const VfConfig *cfg);

/**
 * @brief 制御パラメータを変えてよい範囲と条件を返す
 *
 * 出力電圧上限・過電流しきい値・過電流の判定回数は STOP のときだけ変えられ、最大は初期化のときの値とする
 * （安全な側にだけ変えられる）。
 *
 * @param vf 制御器
 * @param id 制御パラメータ（知らない番号なら、何も受け付けない範囲を返す）
 * @return 範囲と条件
 * @trace SPEC-PARAM-002 SPEC-PARAM-003
 */
ParamRange vf_get_param_range(const VfController *vf, VfParam id);

/**
 * @brief 制御パラメータの今の値を返す
 * @param vf 制御器
 * @param id 制御パラメータ
 * @return 今の値（判定回数も小数で返す。知らない番号なら 0）
 * @trace SPEC-PARAM-001
 */
float vf_get_param(const VfController *vf, VfParam id);

/**
 * @brief 制御パラメータを 1 つ変える。受け付けないときは、何も変えない
 *
 * 過電流の判定が続いた回数は 0 に戻さない。変更を繰り返しても、トリップを遅らせることはできない。
 *
 * @param vf      制御器
 * @param id      制御パラメータ
 * @param value   新しい値
 * @param stopped STOP か
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003
 */
ParamResult vf_set_param(VfController *vf, VfParam id, float value, bool stopped);

/**
 * @brief 周波数・目標を 0 Hz に戻す（パラメータは保持）
 * @param vf 制御器
 * @trace SPEC-PROT-005
 */
void vf_reset(VfController *vf);

/**
 * @brief 目標周波数を設定する
 * @param vf        制御器
 * @param target_hz 目標周波数 [Hz]
 * @trace SPEC-CMD-002 SPEC-CMD-005
 */
void vf_set_target(VfController *vf, float target_hz);

/**
 * @brief 加減速ランプを 1 周期進める
 *
 * 周波数を目標に向けて `accel_rate_hz_s * dt_s` だけ近づける（行き過ぎない）。
 * @param vf   制御器
 * @param dt_s 制御周期 [s]
 * @return 更新後の出力周波数 [Hz]
 * @trace SPEC-VF-005 SPEC-VF-006 SPEC-VF-007 SPEC-VF-008
 */
float vf_ramp_step(VfController *vf, float dt_s);

/**
 * @brief V/f 一定制御による出力電圧を計算する
 *
 * `V = v_per_hz * freq_hz` を `[0, max_voltage_v]` にクリップする。
 * @param cfg     制御パラメータ
 * @param freq_hz 出力周波数 [Hz]
 * @return 出力電圧 [V]
 * @trace SPEC-VF-001 SPEC-VF-002 SPEC-VF-003
 */
float vf_calc_voltage(const VfConfig *cfg, float freq_hz);

/**
 * @brief 過電流を判定する（正負の絶対値判定）
 * @param cfg       制御パラメータ
 * @param current_a 計測電流 [A]
 * @return `|current_a| > oc_threshold_a` なら true。current_a が NaN（電流が分からない）のときも true
 * @trace SPEC-PROT-002 SPEC-PROT-010
 */
bool vf_is_overcurrent(const VfConfig *cfg, float current_a);

/**
 * @brief 判定器の連続の数を 0 に戻す（初期化と FAULT への遷移で呼ぶ）
 * @param filter 判定器
 * @trace SPEC-PROT-012
 */
void oc_filter_reset(OcFilter *filter);

/**
 * @brief 1 回分の過電流の判定を入れ、トリップするかを返す
 *
 * 過電流なら連続の数を 1 増やし（trip_count で飽和）、過電流でなければ 0 に戻す。
 * @param filter      判定器
 * @param trip_count  トリップするのに要る連続の回数（0 なら必ず true を返す）
 * @param overcurrent この周期の過電流の判定（vf_is_overcurrent の結果）
 * @return 連続の数が trip_count に達したら true
 * @trace SPEC-PROT-011 SPEC-PROT-012
 */
bool oc_filter_update(OcFilter *filter, unsigned int trip_count, bool overcurrent);

/**
 * @brief 判定器の連続の数を取得する
 * @param filter 判定器
 * @return 過電流の判定が連続した制御周期の数（0〜oc_filter_update に渡した trip_count）
 * @trace SPEC-PROT-011
 */
unsigned int oc_filter_get_count(const OcFilter *filter);

/**
 * @brief 現在の出力周波数を取得する
 * @param vf 制御器
 * @return 出力周波数 [Hz]
 * @trace SPEC-CMD-007
 */
float vf_get_freq_hz(const VfController *vf);

/**
 * @brief 目標周波数を取得する
 * @param vf 制御器
 * @return 目標周波数 [Hz]
 * @trace SPEC-PARAM-006
 */
float vf_get_target_hz(const VfController *vf);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_VF_H */
