/**
 * @file control_vf.c
 * @brief [Middleware 層] V/f 一定制御・加減速ランプ・過電流保護（連続 N 回の判定器を含む）の実装
 */
#include "control_vf.h"

#include "lib_math.h"

void vf_init(VfController *vf, const VfConfig *cfg)
{
    vf->cfg = *cfg;
    vf->base = *cfg;
    vf_reset(vf);
}

ParamRange vf_get_param_range(const VfController *vf, VfParam id)
{
    ParamRange range = {1.0f, 0.0f, false, true}; /* 何も受け付けない */

    switch (id) {
    case VF_PARAM_V_PER_HZ:
        range.min = VF_MIN_V_PER_HZ;
        range.max = VF_MAX_V_PER_HZ;
        range.stop_only = false;
        break;
    case VF_PARAM_ACCEL_RATE:
        range.min = VF_MIN_ACCEL_RATE_HZ_S;
        range.max = VF_MAX_ACCEL_RATE_HZ_S;
        range.stop_only = false;
        break;
    case VF_PARAM_MAX_VOLTAGE:
        range.min = VF_MIN_MAX_VOLTAGE_V;
        range.max = vf->base.max_voltage_v;
        break;
    case VF_PARAM_OC_THRESHOLD:
        range.min = VF_MIN_OC_THRESHOLD_A;
        range.max = vf->base.oc_threshold_a;
        break;
    case VF_PARAM_OC_TRIP_COUNT:
        range.max = (float)vf->base.oc_trip_count;
        range.integer = true;
        break;
    default:
        /* 知らない番号は、何も受け付けない */
        break;
    }
    return range;
}

float vf_get_param(const VfController *vf, VfParam id)
{
    float value;

    switch (id) {
    case VF_PARAM_V_PER_HZ:
        value = vf->cfg.v_per_hz;
        break;
    case VF_PARAM_ACCEL_RATE:
        value = vf->cfg.accel_rate_hz_s;
        break;
    case VF_PARAM_MAX_VOLTAGE:
        value = vf->cfg.max_voltage_v;
        break;
    case VF_PARAM_OC_THRESHOLD:
        value = vf->cfg.oc_threshold_a;
        break;
    case VF_PARAM_OC_TRIP_COUNT:
        value = (float)vf->cfg.oc_trip_count;
        break;
    default:
        value = 0.0f;
        break;
    }
    return value;
}

ParamResult vf_set_param(VfController *vf, VfParam id, float value, bool stopped)
{
    const ParamRange range = vf_get_param_range(vf, id);
    const ParamResult result = param_check(&range, value, stopped);

    if (result == PARAM_OK) {
        switch (id) {
        case VF_PARAM_V_PER_HZ:
            vf->cfg.v_per_hz = value;
            break;
        case VF_PARAM_ACCEL_RATE:
            vf->cfg.accel_rate_hz_s = value;
            break;
        case VF_PARAM_MAX_VOLTAGE:
            vf->cfg.max_voltage_v = value;
            break;
        case VF_PARAM_OC_THRESHOLD:
            vf->cfg.oc_threshold_a = value;
            break;
        case VF_PARAM_OC_TRIP_COUNT:
        default: /* 知らない番号は param_check で断っている */
            vf->cfg.oc_trip_count = (unsigned int)value;
            break;
        }
    }
    return result;
}

void vf_reset(VfController *vf)
{
    vf->freq_hz = 0.0f;
    vf->target_hz = 0.0f;
}

void vf_set_target(VfController *vf, float target_hz)
{
    vf->target_hz = target_hz;
}

float vf_ramp_step(VfController *vf, float dt_s)
{
    const float step = vf->cfg.accel_rate_hz_s * dt_s;

    if (vf->freq_hz < vf->target_hz) {
        vf->freq_hz += step;
        if (vf->freq_hz > vf->target_hz) {
            vf->freq_hz = vf->target_hz;
        }
    } else if (vf->freq_hz > vf->target_hz) {
        vf->freq_hz -= step;
        if (vf->freq_hz < vf->target_hz) {
            vf->freq_hz = vf->target_hz;
        }
    } else {
        /* 目標に到達済み（または NaN）なので、周波数を変えない */
    }
    return vf->freq_hz;
}

float vf_calc_voltage(const VfConfig *cfg, float freq_hz)
{
    float v = cfg->v_per_hz * freq_hz;

    if (v > cfg->max_voltage_v) {
        v = cfg->max_voltage_v;
    } else if (v < 0.0f) {
        v = 0.0f;
    } else {
        /* 範囲内なので、そのまま使う */
    }
    return v;
}

bool vf_is_overcurrent(const VfConfig *cfg, float current_a)
{
    /* 「> しきい値」と書くと、比較が偽になる NaN を正常とみなしてしまう */
    return !(lib_absf(current_a) <= cfg->oc_threshold_a);
}

void oc_filter_reset(OcFilter *filter)
{
    filter->count = 0U;
}

bool oc_filter_update(OcFilter *filter, unsigned int trip_count, bool overcurrent)
{
    if (!overcurrent) {
        filter->count = 0U;
    } else if (filter->count < trip_count) {
        filter->count += 1U;
    } else {
        /* trip_count で飽和させ、呼び続けても桁あふれしないようにする */
    }
    return filter->count >= trip_count;
}

unsigned int oc_filter_get_count(const OcFilter *filter)
{
    return filter->count;
}

float vf_get_freq_hz(const VfController *vf)
{
    return vf->freq_hz;
}

float vf_get_target_hz(const VfController *vf)
{
    return vf->target_hz;
}
