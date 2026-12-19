/**
 * @file lib_math.h
 * @brief [Library] 共通の数学関数と定数（math.h を使わない）
 *
 * Application 層・Middleware 層・HAL 層から使う。どの層にも依存しない純粋な計算だけを置く（SPEC-ARCH-003）。
 * Rust 版（inv_library）と同じ定数・同じ順序で計算し、結果をビット単位で一致させる（SPEC-SIM-004）。
 *
 * コンポーネントテストは tests/component/test_library_math.cpp を参照。
 */
#ifndef LIB_MATH_H
#define LIB_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 円周率 π */
#define LIB_PI 3.1415927f
/** @brief 2π */
#define LIB_TWO_PI 6.2831855f
/** @brief π/2 */
#define LIB_HALF_PI 1.5707964f
/** @brief 1/√3 */
#define LIB_INV_SQRT3 0.57735026f
/** @brief √3/2 */
#define LIB_SQRT3_HALF 0.8660254f

/** @brief 受け付ける角度の絶対値の上限 [rad]（何回転したかを int に収めるため） */
#define LIB_ANGLE_LIMIT_RAD 1024.0f

/**
 * @brief 絶対値
 * @param x 値
 * @return |x|（NaN は NaN のまま）
 * @trace SPEC-VEC-004 SPEC-PROT-010
 */
float lib_absf(float x);

/**
 * @brief 角度を −π〜π に戻す
 *
 * 2π で割った商を 0 に向けて整数に切り捨て、その回数だけ 2π を引いてから（−2π〜2π になる）、
 * 外れた側に 2π を 1 回足すか引く。
 *
 * @param x 角度 [rad]（|x| ≤ LIB_ANGLE_LIMIT_RAD であること。NaN も渡さないこと）
 * @return −π〜π の角度 [rad]
 * @trace SPEC-VEC-004
 */
float lib_wrap_pi(float x);

/**
 * @brief 正弦を計算する（−π〜π に戻し、−π/2〜π/2 に折り返してから 11 次までの多項式で計算する）
 * @param x 角度 [rad]
 * @return sin x（−4π〜4π で誤差 1e-5 以下）。|x| が LIB_ANGLE_LIMIT_RAD を超えるときと NaN のときは 0
 * @trace SPEC-VEC-004
 */
float lib_sinf(float x);

/**
 * @brief 平方根を計算する
 *
 * 2 の偶数乗をかけて値 m を 1〜4 に移し（√x = s × √m。2 のべき乗をかけるので誤差は出ない）、
 * √m 以上の値 (m + 1) / 2 から始めてニュートン法を 5 回行う（相対誤差 25% → 3% → 5e-4 → 1e-7 → float の丸めの範囲）。
 *
 * @param x 値
 * @return √x（1.18e-38 以上で相対誤差 1e-6 以下。それより小さい非正規化数では精度が落ちる）。x が 0 以下のときと NaN のときは 0、無限大のときは無限大
 * @trace SPEC-VEC-004
 */
float lib_sqrtf(float x);

#ifdef __cplusplus
}
#endif

#endif /* LIB_MATH_H */
