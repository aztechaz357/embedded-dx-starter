/**
 * @file control_vec.c
 * @brief [Middleware 層] ベクトル制御（座標変換・電流制御・速度制御）の実装
 *
 * Rust 版（crates/02_middleware/src/vector.rs）と同じ定数・同じ順序で計算する。
 * 式を変えるときは両方を同時に変え、just parity で CSV の一致を確かめる。
 * 正弦・平方根などは共通ライブラリ（lib_math）を使う。
 */
#include "control_vec.h"

#include "lib_math.h"

VecSinCos vec_sincos(float theta)
{
    VecSinCos sc;

    sc.sin_v = lib_sinf(theta);
    sc.cos_v = 0.0f;
    /* θ が上限ちょうどのとき、θ + π/2 が上限を超えて 0 になるのを防ぐため、先に −π〜π に戻す */
    if (lib_absf(theta) <= LIB_ANGLE_LIMIT_RAD) {
        sc.cos_v = lib_sinf(lib_wrap_pi(theta) + LIB_HALF_PI);
    }
    return sc;
}

float vec_magnitude(const VecDq *v)
{
    return lib_sqrtf((v->d * v->d) + (v->q * v->q));
}

VecAlphaBeta vec_clarke(const VecAbc *abc)
{
    VecAlphaBeta ab;
    ab.alpha = ((2.0f * abc->u) - abc->v - abc->w) / 3.0f;
    ab.beta = (abc->v - abc->w) * LIB_INV_SQRT3;
    return ab;
}

VecAbc vec_inv_clarke(const VecAlphaBeta *ab)
{
    VecAbc abc;
    const float half_alpha = 0.5f * ab->alpha;
    const float beta_part = LIB_SQRT3_HALF * ab->beta;
    abc.u = ab->alpha;
    abc.v = -half_alpha + beta_part;
    abc.w = -half_alpha - beta_part;
    return abc;
}

VecDq vec_park(const VecAlphaBeta *ab, const VecSinCos *sc)
{
    VecDq dq;
    dq.d = (ab->alpha * sc->cos_v) + (ab->beta * sc->sin_v);
    dq.q = (ab->beta * sc->cos_v) - (ab->alpha * sc->sin_v);
    return dq;
}

VecAlphaBeta vec_inv_park(const VecDq *dq, const VecSinCos *sc)
{
    VecAlphaBeta ab;
    ab.alpha = (dq->d * sc->cos_v) - (dq->q * sc->sin_v);
    ab.beta = (dq->d * sc->sin_v) + (dq->q * sc->cos_v);
    return ab;
}

/**
 * @brief 積分項・速度・前の角度・電圧の制限の記録を消す（vec_init と vec_reset で共用）
 * @param vec 制御器
 */
static void vec_clear_state(VecController *vec)
{
    vec->id_integral_v = 0.0f;
    vec->iq_integral_v = 0.0f;
    vec->speed_integral_a = 0.0f;
    vec->prev_angle_rad = 0.0f;
    vec->has_prev_angle = false;
    vec->speed_hz = 0.0f;
    vec->voltage_limited = false;
}

void vec_init(VecController *vec, const VecConfig *cfg)
{
    vec->cfg = *cfg;
    vec->base = *cfg;
    vec_clear_state(vec);
}

ParamRange vec_get_param_range(const VecController *vec, VecParam id)
{
    ParamRange range = {0.0f, 0.0f, false, false};

    switch (id) {
    case VEC_PARAM_CURRENT_KP:
        range.min = VEC_MIN_CURRENT_KP;
        range.max = VEC_MAX_CURRENT_KP;
        break;
    case VEC_PARAM_CURRENT_KI:
        range.max = VEC_MAX_CURRENT_KI;
        break;
    case VEC_PARAM_SPEED_KP:
        range.max = VEC_MAX_SPEED_KP;
        break;
    case VEC_PARAM_SPEED_KI:
        range.max = VEC_MAX_SPEED_KI;
        break;
    case VEC_PARAM_IQ_MAX:
        range.min = VEC_MIN_IQ_MAX_A;
        range.max = vec->base.iq_max_a;
        range.stop_only = true;
        break;
    case VEC_PARAM_MAX_VOLTAGE:
        range.min = VEC_MIN_MAX_VOLTAGE_V;
        range.max = vec->base.max_voltage_v;
        range.stop_only = true;
        break;
    default:
        /* 知らない番号は、何も受け付けない */
        range.min = 1.0f;
        range.stop_only = true;
        break;
    }
    return range;
}

float vec_get_param(const VecController *vec, VecParam id)
{
    float value;

    switch (id) {
    case VEC_PARAM_CURRENT_KP:
        value = vec->cfg.current_kp;
        break;
    case VEC_PARAM_CURRENT_KI:
        value = vec->cfg.current_ki;
        break;
    case VEC_PARAM_SPEED_KP:
        value = vec->cfg.speed_kp;
        break;
    case VEC_PARAM_SPEED_KI:
        value = vec->cfg.speed_ki;
        break;
    case VEC_PARAM_IQ_MAX:
        value = vec->cfg.iq_max_a;
        break;
    case VEC_PARAM_MAX_VOLTAGE:
        value = vec->cfg.max_voltage_v;
        break;
    default:
        value = 0.0f;
        break;
    }
    return value;
}

ParamResult vec_set_param(VecController *vec, VecParam id, float value, bool stopped)
{
    const ParamRange range = vec_get_param_range(vec, id);
    const ParamResult result = param_check(&range, value, stopped);

    if (result == PARAM_OK) {
        switch (id) {
        case VEC_PARAM_CURRENT_KP:
            vec->cfg.current_kp = value;
            break;
        case VEC_PARAM_CURRENT_KI:
            vec->cfg.current_ki = value;
            break;
        case VEC_PARAM_SPEED_KP:
            vec->cfg.speed_kp = value;
            break;
        case VEC_PARAM_SPEED_KI:
            vec->cfg.speed_ki = value;
            break;
        case VEC_PARAM_IQ_MAX:
            vec->cfg.iq_max_a = value;
            break;
        case VEC_PARAM_MAX_VOLTAGE:
        default: /* 知らない番号は param_check で断っている */
            vec->cfg.max_voltage_v = value;
            break;
        }
    }
    return result;
}

void vec_reset(VecController *vec)
{
    vec_clear_state(vec);
}

float vec_update_speed(VecController *vec, float mech_angle, float dt_s)
{
    const float angle = vec->cfg.pole_pairs * mech_angle;
    float speed = 0.0f;

    if (vec->has_prev_angle) {
        const float delta = angle - vec->prev_angle_rad;
        /* 範囲外と NaN は 0 Hz（lib_wrap_pi の商を int に収めるため） */
        if (lib_absf(delta) <= LIB_ANGLE_LIMIT_RAD) {
            speed = lib_wrap_pi(delta) / (LIB_TWO_PI * dt_s);
        }
    }
    vec->has_prev_angle = true;
    vec->prev_angle_rad = angle;
    vec->speed_hz = speed;
    return speed;
}

float vec_speed_pi(VecController *vec, float speed_ref_hz, float speed_hz, float dt_s)
{
    const float err = speed_ref_hz - speed_hz;
    const float limit = vec->cfg.iq_max_a;
    float iq_ref = (vec->cfg.speed_kp * err) + vec->speed_integral_a;

    if (iq_ref > limit) {
        iq_ref = limit;
    } else if (iq_ref < -limit) {
        iq_ref = -limit;
    } else {
        vec->speed_integral_a += vec->cfg.speed_ki * err * dt_s;
    }
    return iq_ref;
}

VecDq vec_current_pi(VecController *vec, const VecDq *ref, const VecDq *meas, float omega_e,
                     float dt_s)
{
    const float err_d = ref->d - meas->d;
    const float err_q = ref->q - meas->q;
    const float l_h = vec->cfg.l_h;
    const float vmax = vec->cfg.max_voltage_v;
    VecDq v;
    float mag;

    v.d = ((vec->cfg.current_kp * err_d) + vec->id_integral_v) - (omega_e * l_h * meas->q);
    v.q = ((vec->cfg.current_kp * err_q) + vec->iq_integral_v) +
          (omega_e * ((l_h * meas->d) + vec->cfg.flux_wb));

    mag = lib_sqrtf((v.d * v.d) + (v.q * v.q));
    if (mag > vmax) {
        const float scale = vmax / mag;
        v.d *= scale;
        v.q *= scale;
        vec->voltage_limited = true;
    } else {
        vec->id_integral_v += vec->cfg.current_ki * err_d * dt_s;
        vec->iq_integral_v += vec->cfg.current_ki * err_q * dt_s;
        vec->voltage_limited = false;
    }
    return v;
}
