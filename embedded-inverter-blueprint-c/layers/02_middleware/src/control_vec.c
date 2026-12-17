/**
 * @file control_vec.c
 * @brief [ミドルウェア層] ベクトル制御の座標変換と数学関数の実装
 *
 * Rust 版（crates/02_middleware/src/vector.rs）と同じ定数・同じ順序で計算する。
 * 式を変えるときは両方を同時に変え、just parity で CSV の一致を確かめる。
 */
#include "control_vec.h"

/** @brief 2π */
#define VEC_TWO_PI 6.2831855f
/** @brief π/2 */
#define VEC_HALF_PI 1.5707964f
/** @brief 1/√3 */
#define VEC_INV_SQRT3 0.57735026f
/** @brief √3/2 */
#define VEC_SQRT3_HALF 0.8660254f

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

float vec_sin(float x)
{
    float result = 0.0f;

    /* 範囲外と NaN は 0（比較が偽になる NaN もここで除く） */
    if (vec_absf(x) <= VEC_ANGLE_LIMIT_RAD) {
        float r = x;
        /* −π〜π に戻す（|x| ≤ 4π なら 2 回以内） */
        while (r > VEC_PI) {
            r -= VEC_TWO_PI;
        }
        while (r < -VEC_PI) {
            r += VEC_TWO_PI;
        }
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

float vec_cos(float x)
{
    float result = 0.0f;

    /* x が上限ちょうどのとき、x + π/2 が上限を超えて 0 になるのを防ぐため、先に判定する */
    if (vec_absf(x) <= VEC_ANGLE_LIMIT_RAD) {
        float r = x;
        while (r > VEC_PI) {
            r -= VEC_TWO_PI;
        }
        while (r < -VEC_PI) {
            r += VEC_TWO_PI;
        }
        result = vec_sin(r + VEC_HALF_PI);
    }
    return result;
}

VecSinCos vec_sincos(float theta)
{
    VecSinCos sc;
    sc.sin_v = vec_sin(theta);
    sc.cos_v = vec_cos(theta);
    return sc;
}

float vec_sqrt(float x)
{
    float g = 0.0f;

    if (x > 0.0f) {
        float next;
        /* √x 以上の値から始めると、ニュートン法の値は √x まで単調に減る。
         * 減らなくなったら止める（float の値は有限個なので、必ず止まる） */
        g = (x > 1.0f) ? x : 1.0f;
        next = 0.5f * (g + (x / g));
        while (next < g) {
            g = next;
            next = 0.5f * (g + (x / g));
        }
    }
    return g;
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
