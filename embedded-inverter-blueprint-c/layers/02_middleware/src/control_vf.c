/**
 * @file control_vf.c
 * @brief [Middleware 層] V/f 一定制御・加減速ランプ・過電流保護（連続 N 回の判定器を含む）の実装
 */
#include "control_vf.h"

#include "lib_math.h"

void vf_init(VfController *vf, const VfConfig *cfg)
{
    vf->cfg = *cfg;
    vf_reset(vf);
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
