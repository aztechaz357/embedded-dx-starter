/**
 * @file control_vec.h
 * @brief [ミドルウェア層] ベクトル制御の座標変換（Clarke / Park と逆変換）と、その計算に使う数学関数
 *
 * 他層に一切依存しない純粋ロジック（ハードウェア・標準ライブラリ非依存。SPEC-ARCH-003）。
 * 正弦・余弦・平方根は math.h を使わずに計算する。
 *
 * - 変換は振幅を保つ形とする（三相の振幅と、αβ 軸・dq 軸のベクトルの大きさが等しい）。
 * - 角度 θ は電気角 [rad] で、U 相の巻線の向きから回転の向きに測る。
 * - Rust 版（inv_middleware::vector）と同じ単精度・同じ順序で計算し、シミュレーションの CSV を一致させる（SPEC-SIM-004）。
 *
 * 単体テストは tests/test_middleware_vec.cpp を参照。
 */
#ifndef CONTROL_VEC_H
#define CONTROL_VEC_H

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 円周率 π */
#define VEC_PI 3.1415927f

/** @brief vec_sin / vec_cos が受け付ける角度の絶対値の上限 [rad]（これを超える角度と NaN では 0 を返す） */
#define VEC_ANGLE_LIMIT_RAD 1024.0f

/** @brief 三相の量（U・V・W 相） */
typedef struct VecAbc {
    float u; /**< U 相 */
    float v; /**< V 相 */
    float w; /**< W 相 */
} VecAbc;

/** @brief 静止座標の αβ 軸の量（α 軸は U 相の巻線の向き） */
typedef struct VecAlphaBeta {
    float alpha; /**< α 軸 */
    float beta;  /**< β 軸 */
} VecAlphaBeta;

/** @brief 回転子に固定した dq 軸の量（d 軸は磁石の磁束の向き） */
typedef struct VecDq {
    float d; /**< d 軸 */
    float q; /**< q 軸 */
} VecDq;

/** @brief 1 つの角度の正弦と余弦（Park 変換と逆変換で使い回す） */
typedef struct VecSinCos {
    float sin_v; /**< sin θ */
    float cos_v; /**< cos θ */
} VecSinCos;

/**
 * @brief 正弦を計算する
 *
 * 角度を −π〜π に戻し、さらに −π/2〜π/2 に折り返してから、11 次までの多項式で計算する。
 * |x| ≤ 4π での誤差は 1e-5 以下。
 *
 * @param x 角度 [rad]
 * @return sin x。|x| が VEC_ANGLE_LIMIT_RAD を超えるときと NaN のときは 0
 * @trace SPEC-VEC-004
 */
float vec_sin(float x);

/**
 * @brief 余弦を計算する（cos x = sin(x + π/2)）
 * @param x 角度 [rad]
 * @return cos x。|x| が VEC_ANGLE_LIMIT_RAD を超えるときと NaN のときは 0
 * @trace SPEC-VEC-004
 */
float vec_cos(float x);

/**
 * @brief 正弦と余弦をまとめて計算する
 * @param theta 角度 [rad]
 * @return sin θ と cos θ
 * @trace SPEC-VEC-004
 */
VecSinCos vec_sincos(float theta);

/**
 * @brief 平方根を計算する（ニュートン法。値が減らなくなるまで繰り返す）
 * @param x 値
 * @return √x。x が 0 以下のときと NaN のときは 0
 * @trace SPEC-VEC-004
 */
float vec_sqrt(float x);

/**
 * @brief 三相の量を αβ 軸の量に変換する（Clarke 変換）
 *
 * α = (2u − v − w) / 3、β = (v − w) / √3
 *
 * @param abc 三相の量
 * @return αβ 軸の量
 * @trace SPEC-VEC-001
 */
VecAlphaBeta vec_clarke(const VecAbc *abc);

/**
 * @brief αβ 軸の量を三相の量に戻す（Clarke 変換の逆）
 *
 * u = α、v = −α/2 + (√3/2)β、w = −α/2 − (√3/2)β
 *
 * @param ab αβ 軸の量
 * @return 三相の量
 * @trace SPEC-VEC-003
 */
VecAbc vec_inv_clarke(const VecAlphaBeta *ab);

/**
 * @brief αβ 軸の量を dq 軸の量に変換する（Park 変換）
 *
 * d = α cos θ + β sin θ、q = −α sin θ + β cos θ
 *
 * @param ab αβ 軸の量
 * @param sc 回転子の電気角 θ の正弦と余弦（vec_sincos）
 * @return dq 軸の量
 * @trace SPEC-VEC-002
 */
VecDq vec_park(const VecAlphaBeta *ab, const VecSinCos *sc);

/**
 * @brief dq 軸の量を αβ 軸の量に戻す（Park 変換の逆）
 *
 * α = d cos θ − q sin θ、β = d sin θ + q cos θ
 *
 * @param dq dq 軸の量
 * @param sc 回転子の電気角 θ の正弦と余弦（vec_sincos）
 * @return αβ 軸の量
 * @trace SPEC-VEC-003
 */
VecAlphaBeta vec_inv_park(const VecDq *dq, const VecSinCos *sc);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_VEC_H */
