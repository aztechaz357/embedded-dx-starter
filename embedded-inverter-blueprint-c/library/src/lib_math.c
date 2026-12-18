/**
 * @file lib_math.c
 * @brief [Library] 共通の数学関数の実装
 *
 * Rust 版（crates/library/src/lib.rs）と同じ定数・同じ順序で計算する。
 * 式を変えるときは両方を同時に変え、just parity で CSV の一致を確かめる。
 *
 * MISRA C:2012 のルール 14.1（浮動小数の値で回すループの禁止）に従い、角度を戻す処理と平方根は
 * ループを使わずに、決まった手順で計算する。
 */
#include "lib_math.h"

/** @brief 1/(2π) */
#define LIB_INV_TWO_PI 0.15915494f
/** @brief float の最大値（float.h を使わないため自分で書く） */
#define LIB_FLOAT_MAX 3.4028235e38f

float lib_absf(float x)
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
static float sin_poly(float r)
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

float lib_wrap_pi(float x)
{
    const float turns = x * LIB_INV_TWO_PI;
    const int n = (int)turns;
    float r = x - ((float)n * LIB_TWO_PI);

    if (r > LIB_PI) {
        r -= LIB_TWO_PI;
    } else if (r < -LIB_PI) {
        r += LIB_TWO_PI;
    } else {
        /* すでに −π〜π にある */
    }
    return r;
}

float lib_sinf(float x)
{
    float result = 0.0f;

    /* 範囲外と NaN は 0（比較が偽になる NaN もここで除く） */
    if (lib_absf(x) <= LIB_ANGLE_LIMIT_RAD) {
        float r = lib_wrap_pi(x);
        /* sin(π − r) = sin r で −π/2〜π/2 に折り返す */
        if (r > LIB_HALF_PI) {
            r = LIB_PI - r;
        } else if (r < -LIB_HALF_PI) {
            r = -LIB_PI - r;
        } else {
            /* すでに −π/2〜π/2 にある */
        }
        result = sin_poly(r);
    }
    return result;
}

float lib_sqrtf(float x)
{
    float result = 0.0f;

    if (x > LIB_FLOAT_MAX) {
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
