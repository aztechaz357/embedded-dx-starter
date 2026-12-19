/**
 * @file control_param.h
 * @brief [Middleware 層] 動作中に変える設定値の検査（範囲・整数・STOP のときだけ）
 *
 * 変えてよい範囲は設定値ごとに決め（例: vf_get_param_range）、受け付けるかはここで同じように判断する。
 * コンポーネントテストは tests/component/test_middleware_vf.cpp を参照。
 */
#ifndef CONTROL_PARAM_H
#define CONTROL_PARAM_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 設定値を変えてよい範囲と条件 */
typedef struct ParamRange {
    float min; /**< 最小（この値も受け付ける） */
    float max; /**< 最大（この値も受け付ける。最小より小さければ、何も受け付けない） */
    bool integer;   /**< true: 整数だけ */
    bool stop_only; /**< true: STOP のときだけ変えられる */
} ParamRange;

/** @brief 設定値の変更の結果 */
typedef enum ParamResult {
    PARAM_OK = 0, /**< 受け付けた */
    PARAM_NOT_STOPPED, /**< STOP のときだけ変えられる値を、ほかの状態で変えようとした */
    PARAM_OUT_OF_RANGE, /**< 範囲の外、または数でない（NaN） */
    PARAM_NOT_INTEGER   /**< 整数だけの値に、整数でない値を指定した */
} ParamResult;

/**
 * @brief 値を受け付けてよいかを判断する
 * @param range   範囲と条件
 * @param value   新しい値
 * @param stopped STOP か
 * @return 受け付けてよければ PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-002 SPEC-PARAM-003
 */
ParamResult param_check(const ParamRange *range, float value, bool stopped);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_PARAM_H */
