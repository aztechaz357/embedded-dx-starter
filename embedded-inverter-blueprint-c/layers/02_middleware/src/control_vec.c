/**
 * @file control_vec.c
 * @brief [ミドルウェア層] ベクトル制御（座標変換・電流制御・速度制御）と数学関数の実装
 *
 * Rust 版（crates/02_middleware/src/vector.rs）と同じ定数・同じ順序で計算する。
 * 式を変えるときは両方を同時に変え、just parity で CSV の一致を確かめる。
 *
 * MISRA C:2012 のルール 14.1（浮動小数の値で回すループの禁止）に従い、角度を戻す処理と平方根は
 * ループを使わずに、決まった手順で計算する。
 */
#include "control_vec.h"

/** @brief 2π */
#define VEC_TWO_PI 6.2831855f
/** @brief 1/(2π) */
#define VEC_INV_TWO_PI 0.15915494f
/** @brief π/2 */
#define VEC_HALF_PI 1.5707964f
/** @brief 1/√3 */
#define VEC_INV_SQRT3 0.57735026f
/** @brief √3/2 */
#define VEC_SQRT3_HALF 0.8660254f
/** @brief float の最大値（float.h を使わないため自分で書く） */
#define VEC_FLOAT_MAX 3.4028235e38f

/**
 * @brief 絶対値（math.h 非依存）
 * @param x 値
 * @return |x|
 */
static float vec_absf(float x)
{
    return (x < 0.0f) ? -x : x;
}

/**
 * @brief −π/2〜π/2 の角度の正弦を、11 次までのテイラー多項式で計算する
 *
 * 誤差は (π/2)^13 / 13! ≒ 6e-8 以下（float の丸めを除く）。
 *
 * @param r 角度 [rad]（−π/2〜π/2）
 * @return sin r
 */
static float vec_sin_poly(float r)
{
    const float r2 = r * r;
    float p = -2.5052108e-8f;     /* −1/11! */
    p = (p * r2) + 2.7557319e-6f; /* 1/9! */
    p = (p * r2) - 1.984127e-4f;  /* −1/7! */
    p = (p * r2) + 8.333334e-3f;  /* 1/5! */
    p = (p * r2) - 1.6666667e-1f; /* −1/3! */
    p = (p * r2) + 1.0f;
    return p * r;
}

/**
 * @brief 角度を −π〜π に戻す
 *
 * 2π で割った商を 0 に向けて整数に切り捨て、その回数だけ 2π を引いてから（−2π〜2π になる）、
 * 外れた側に 2π を 1 回足すか引く。
 *
 * @param x 角度 [rad]（|x| ≤ VEC_ANGLE_LIMIT_RAD であること。int に収まる商にするため）
 * @return −π〜π の角度 [rad]
 */
static float vec_wrap_pi(float x)
{
    const float turns = x * VEC_INV_TWO_PI;
    const int n = (int)turns;
    float r = x - ((float)n * VEC_TWO_PI);

    if (r > VEC_PI) {
        r -= VEC_TWO_PI;
    } else if (r < -VEC_PI) {
        r += VEC_TWO_PI;
    } else {
        /* すでに −π〜π にある */
    }
    return r;
}

/**
 * @brief 正弦を計算する（−π〜π に戻し、−π/2〜π/2 に折り返してから多項式で計算する）
 * @param x 角度 [rad]
 * @return sin x。|x| が VEC_ANGLE_LIMIT_RAD を超えるときと NaN のときは 0
 */
static float vec_sin(float x)
{
    float result = 0.0f;

    /* 範囲外と NaN は 0（比較が偽になる NaN もここで除く） */
    if (vec_absf(x) <= VEC_ANGLE_LIMIT_RAD) {
        float r = vec_wrap_pi(x);
        /* sin(π − r) = sin r で −π/2〜π/2 に折り返す */
        if (r > VEC_HALF_PI) {
            r = VEC_PI - r;
        } else if (r < -VEC_HALF_PI) {
            r = -VEC_PI - r;
        } else {
            /* すでに −π/2〜π/2 にある */
        }
        result = vec_sin_poly(r);
    }
    return result;
}

/**
 * @brief 平方根を計算する
 *
 * 2 の偶数乗をかけて値 m を 1〜4 に移し（√x = s × √m。2 のべき乗をかけるので誤差は出ない）、
 * √m 以上の値 (m + 1) / 2 から始めてニュートン法を 5 回行う（相対誤差 25% → 3% → 5e-4 → 1e-7 → float の丸めの範囲）。
 *
 * @param x 値
 * @return √x。x が 0 以下のときと NaN のときは 0、無限大のときは無限大
 */
static float vec_sqrtf(float x)
{
    float result = 0.0f;

    if (x > VEC_FLOAT_MAX) {
        result = x; /* 無限大 */
    } else if (x > 0.0f) {
        float m = x;
        float s = 1.0f;
        float g;
        int i;
        /* 大きな値を 4 未満に移す（2^64 ・ 2^32 ・…・ 2^2 で割る） */
        if (m >= 1.8446744e19f) {
            m *= 5.421011e-20f;
            s *= 4294967296.0f;
        }
        if (m >= 4294967296.0f) {
            m *= 2.3283064e-10f;
            s *= 65536.0f;
        }
        if (m >= 65536.0f) {
            m *= 1.5258789e-5f;
            s *= 256.0f;
        }
        if (m >= 256.0f) {
            m *= 0.00390625f;
            s *= 16.0f;
        }
        if (m >= 16.0f) {
            m *= 0.0625f;
            s *= 4.0f;
        }
        if (m >= 4.0f) {
            m *= 0.25f;
            s *= 2.0f;
        }
        /* 小さな値を 1 以上に移す（2^64 ・ 2^32 ・…・ 2^2 をかけ、最後にもう一度 4 をかける） */
        if (m < 5.421011e-20f) {
            m *= 1.8446744e19f;
            s *= 2.3283064e-10f;
        }
        if (m < 2.3283064e-10f) {
            m *= 4294967296.0f;
            s *= 1.5258789e-5f;
        }
        if (m < 1.5258789e-5f) {
            m *= 65536.0f;
            s *= 0.00390625f;
        }
        if (m < 0.00390625f) {
            m *= 256.0f;
            s *= 0.0625f;
        }
        if (m < 0.0625f) {
            m *= 16.0f;
            s *= 0.25f;
        }
        if (m < 0.25f) {
            m *= 4.0f;
            s *= 0.5f;
        }
        if (m < 1.0f) {
            m *= 4.0f;
            s *= 0.5f;
        }
        g = 0.5f * (m + 1.0f);
        for (i = 0; i < 5; ++i) {
            g = 0.5f * (g + (m / g));
        }
        result = s * g;
    } else {
        /* 0 以下と NaN は 0 のまま */
    }
    return result;
}

VecSinCos vec_sincos(float theta)
{
    VecSinCos sc;

    sc.sin_v = vec_sin(theta);
    sc.cos_v = 0.0f;
    /* θ が上限ちょうどのとき、θ + π/2 が上限を超えて 0 になるのを防ぐため、先に −π〜π に戻す */
    if (vec_absf(theta) <= VEC_ANGLE_LIMIT_RAD) {
        sc.cos_v = vec_sin(vec_wrap_pi(theta) + VEC_HALF_PI);
    }
    return sc;
}

float vec_magnitude(const VecDq *v)
{
    return vec_sqrtf((v->d * v->d) + (v->q * v->q));
}

VecAlphaBeta vec_clarke(const VecAbc *abc)
{
    VecAlphaBeta ab;
    ab.alpha = ((2.0f * abc->u) - abc->v - abc->w) / 3.0f;
    ab.beta = (abc->v - abc->w) * VEC_INV_SQRT3;
    return ab;
}

VecAbc vec_inv_clarke(const VecAlphaBeta *ab)
{
    VecAbc abc;
    const float half_alpha = 0.5f * ab->alpha;
    const float beta_part = VEC_SQRT3_HALF * ab->beta;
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
    vec_clear_state(vec);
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
        /* 範囲外と NaN は 0 Hz（vec_wrap_pi の商を int に収めるため） */
        if (vec_absf(delta) <= VEC_ANGLE_LIMIT_RAD) {
            speed = vec_wrap_pi(delta) / (VEC_TWO_PI * dt_s);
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

    mag = vec_sqrtf((v.d * v.d) + (v.q * v.q));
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
