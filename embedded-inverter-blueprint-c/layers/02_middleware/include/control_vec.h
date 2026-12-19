/**
 * @file control_vec.h
 * @brief [Middleware 層] ベクトル制御（座標変換・電流制御・速度制御）
 *
 * 共通ライブラリ（lib_math）だけを使う純粋ロジック（ハードウェア・標準ライブラリ非依存。SPEC-ARCH-003）。
 *
 * - 変換は振幅を保つ形とする（三相の振幅と、αβ 軸・dq 軸のベクトルの大きさが等しい）。
 * - 角度 θ は電気角 [rad] で、U 相の巻線の向きから回転の向きに測る。
 * - Rust 版（inv_middleware::vector）と同じ単精度・同じ順序で計算し、シミュレーションの CSV を一致させる（SPEC-SIM-004）。
 *
 * コンポーネントテストは tests/component/test_middleware_vec.cpp を参照。
 */
#ifndef CONTROL_VEC_H
#define CONTROL_VEC_H

#include <stdbool.h>

#include "control_param.h"

#ifdef __cplusplus
extern "C" {
#endif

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
 * @brief 正弦と余弦をまとめて計算する
 *
 * 角度を −π〜π に戻し、さらに −π/2〜π/2 に折り返してから、11 次までの多項式で計算する
 * （余弦は cos θ = sin(θ + π/2)）。−4π〜4π での誤差は 1e-5 以下。
 *
 * @param theta 角度 [rad]
 * @return sin θ と cos θ。|θ| が LIB_ANGLE_LIMIT_RAD を超えるときと NaN のときは、どちらも 0
 * @trace SPEC-VEC-004
 */
VecSinCos vec_sincos(float theta);

/**
 * @brief dq 軸のベクトルの大きさ √(d² + q²) を計算する
 *
 * 平方根は、2 の偶数乗をかけて値を 1〜4 に移してから、ニュートン法を 5 回行って求める（繰り返しの回数は一定）。
 *
 * @param v dq 軸の量
 * @return ベクトルの大きさ。d・q のどちらかが NaN のときは 0、2 乗の和が float の範囲を超えるときは無限大
 * @trace SPEC-VEC-004
 */
float vec_magnitude(const VecDq *v);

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

/** @brief ベクトル制御のパラメータ */
typedef struct VecConfig {
    float current_kp; /**< 電流制御の比例ゲイン [V/A] */
    float current_ki; /**< 電流制御の積分ゲイン [V/(A·s)] */
    float speed_kp; /**< 速度制御の比例ゲイン [A/Hz]（速度は電気角の周波数） */
    float speed_ki;      /**< 速度制御の積分ゲイン [A/(Hz·s)] */
    float iq_max_a;      /**< q 軸電流の目標の上限 [A]（正の値） */
    float max_voltage_v; /**< 電圧ベクトルの大きさの上限 [V]（正の値） */
    float l_h; /**< モータの d 軸・q 軸のインダクタンス [H]（非干渉化に使う） */
    float flux_wb;    /**< 磁石による鎖交磁束 [Wb]（非干渉化に使う） */
    float pole_pairs; /**< 極対数（電気角 = 極対数 × 機械角） */
} VecConfig;

/** @brief 動作中に変えられるベクトル制御のパラメータ */
typedef enum VecParam {
    VEC_PARAM_CURRENT_KP = 0, /**< VecConfig::current_kp */
    VEC_PARAM_CURRENT_KI,     /**< VecConfig::current_ki */
    VEC_PARAM_SPEED_KP,       /**< VecConfig::speed_kp */
    VEC_PARAM_SPEED_KI,       /**< VecConfig::speed_ki */
    VEC_PARAM_IQ_MAX,         /**< VecConfig::iq_max_a */
    VEC_PARAM_MAX_VOLTAGE     /**< VecConfig::max_voltage_v */
} VecParam;

#define VEC_MIN_CURRENT_KP    0.5f  /**< 電流制御の比例ゲインの最小 [V/A] */
#define VEC_MAX_CURRENT_KP    20.0f /**< 電流制御の比例ゲインの最大 [V/A] */
#define VEC_MAX_CURRENT_KI    3000.0f /**< 電流制御の積分ゲインの最大 [V/(A·s)]（最小は 0） */
#define VEC_MAX_SPEED_KP      5.0f /**< 速度制御の比例ゲインの最大 [A/Hz]（最小は 0） */
#define VEC_MAX_SPEED_KI      50.0f /**< 速度制御の積分ゲインの最大 [A/(Hz·s)]（最小は 0） */
#define VEC_MIN_IQ_MAX_A      0.5f  /**< q 軸電流の目標の上限の最小 [A] */
#define VEC_MIN_MAX_VOLTAGE_V 10.0f /**< 電圧ベクトルの上限の最小 [V] */

/** @brief ベクトル制御器の状態 */
typedef struct VecController {
    VecConfig cfg;  /**< パラメータ（vec_set_param で変えられる） */
    VecConfig base; /**< 初期化のときのパラメータ（上限の値は、これより大きくできない） */
    float id_integral_v;    /**< d 軸の電流制御の積分項 [V] */
    float iq_integral_v;    /**< q 軸の電流制御の積分項 [V] */
    float speed_integral_a; /**< 速度制御の積分項 [A] */
    float prev_angle_rad;   /**< 前の周期の電気角 [rad] */
    bool has_prev_angle;    /**< prev_angle_rad が有効か（リセット直後は false） */
    float speed_hz;         /**< 直近に求めた回転速度（電気角の周波数）[Hz] */
    bool voltage_limited;   /**< 直近の vec_current_pi で電圧を上限の円に収めたか */
} VecController;

/**
 * @brief 制御器を初期化する（積分項・速度を 0 にし、前の角度を消す）
 * @param vec 制御器
 * @param cfg パラメータ（コピーされる）
 * @trace SPEC-VEC-005
 */
void vec_init(VecController *vec, const VecConfig *cfg);

/**
 * @brief パラメータを変えてよい範囲と条件を返す
 *
 * ゲインはいつでも変えられる。q 軸電流の目標の上限と電圧の上限は STOP のときだけ変えられ、最大は初期化のときの値とする。
 *
 * @param vec 制御器
 * @param id  パラメータ（知らない番号なら、何も受け付けない範囲を返す）
 * @return 範囲と条件
 * @trace SPEC-PARAM-008
 */
ParamRange vec_get_param_range(const VecController *vec, VecParam id);

/**
 * @brief パラメータの今の値を返す
 * @param vec 制御器
 * @param id  パラメータ
 * @return 今の値（知らない番号なら 0）
 * @trace SPEC-PARAM-008
 */
float vec_get_param(const VecController *vec, VecParam id);

/**
 * @brief パラメータを 1 つ変える。受け付けないときは、何も変えない
 *
 * 積分項は電圧・電流の単位で持っているので、積分ゲインを変えても、変えた瞬間の出力は変わらない。
 *
 * @param vec     制御器
 * @param id      パラメータ
 * @param value   新しい値
 * @param stopped STOP か
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-008
 */
ParamResult vec_set_param(VecController *vec, VecParam id, float value, bool stopped);

/**
 * @brief 積分項・速度・前の角度を消す（パラメータは保持）
 * @param vec 制御器
 * @trace SPEC-VEC-005
 */
void vec_reset(VecController *vec);

/**
 * @brief 回転子の機械角から回転速度（電気角の周波数）を求める
 *
 * 電気角 = 極対数 × 機械角 とし、前の周期からの変化を −π〜π に戻してから、変化 ÷ (2π × 制御周期) とする。
 * リセット後の最初の呼び出しは、前の角度がないので 0 Hz とする。
 * 変化の絶対値が LIB_ANGLE_LIMIT_RAD を超えるとき（角度が NaN のときを含む）も 0 Hz とする。
 *
 * @param vec        制御器
 * @param mech_angle 回転子の機械角 [rad]（0〜2π）
 * @param dt_s       制御周期 [s]
 * @return 回転速度 [Hz]（正は U → V → W の向き）
 * @trace SPEC-VEC-011
 */
float vec_update_speed(VecController *vec, float mech_angle, float dt_s);

/**
 * @brief 速度制御（PI）で q 軸電流の目標を求める
 *
 * 目標 = speed_kp × 誤差 + 積分項 を ±iq_max_a に制限する。制限しなかった周期だけ、
 * 積分項に speed_ki × 誤差 × 制御周期 を足す。
 *
 * @param vec          制御器
 * @param speed_ref_hz 速度の目標 [Hz]
 * @param speed_hz     計測した速度 [Hz]
 * @param dt_s         制御周期 [s]
 * @return q 軸電流の目標 [A]
 * @trace SPEC-VEC-013
 */
float vec_speed_pi(VecController *vec, float speed_ref_hz, float speed_hz, float dt_s);

/**
 * @brief 電流制御（PI）と非干渉化で dq 軸の電圧を求め、大きさを上限の円に収める
 *
 * - d 軸: 電圧 = current_kp × 誤差 + 積分項 − ω × L × q 軸電流
 * - q 軸: 電圧 = current_kp × 誤差 + 積分項 + ω × (L × d 軸電流 + 鎖交磁束)
 * - 大きさが max_voltage_v を超えるときは、向きを保ったまま max_voltage_v にし、積分項を更新しない
 * - 超えないときは、積分項に current_ki × 誤差 × 制御周期 を足す
 *
 * @param vec     制御器
 * @param ref     電流の目標 [A]
 * @param meas    計測した電流 [A]
 * @param omega_e 電気角速度 [rad/s]
 * @param dt_s    制御周期 [s]
 * @return dq 軸の電圧 [V]（制限したかは voltage_limited に記録する）
 * @trace SPEC-VEC-005 SPEC-VEC-006 SPEC-VEC-007 SPEC-VEC-008
 */
VecDq vec_current_pi(VecController *vec, const VecDq *ref, const VecDq *meas, float omega_e,
                     float dt_s);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_VEC_H */
