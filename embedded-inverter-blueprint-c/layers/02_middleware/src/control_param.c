/**
 * @file control_param.c
 * @brief [Middleware 層] 動作中に変える設定値の検査の実装
 */
#include "control_param.h"

#include "lib_math.h"

ParamResult param_check(const ParamRange *range, float value, bool stopped)
{
    ParamResult result = PARAM_OK;

    if (range->stop_only && !stopped) {
        result = PARAM_NOT_STOPPED;
    } else if (!((value >= range->min) && (value <= range->max))) {
        /* 「範囲の外か」と書くと、比較が偽になる NaN を受け付けてしまう */
        result = PARAM_OUT_OF_RANGE;
    } else if (range->integer && (lib_absf(value - (float)(int)value) > 0.0f)) {
        result = PARAM_NOT_INTEGER;
    } else {
        /* 受け付ける */
    }
    return result;
}
