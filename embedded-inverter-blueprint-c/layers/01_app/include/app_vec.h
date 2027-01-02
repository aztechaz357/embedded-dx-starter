/**
 * @file app_vec.h
 * @brief [Application 層] ベクトル制御のインバータ（状態遷移・保護は V/f 制御と共通）
 *
 * 制御周期ごとに、三相の電流と回転子の角度を計測し、速度制御（PI）→ 電流制御（PI・非干渉化・電圧の円制限）
 * → 三相の電圧指令 の順に計算する。
 * 状態（STOP / RUN / FAULT）と遷移の条件、過電流の判定、速度の目標のランプは V/f 制御（app_state）と同じものを使う。
 *
 * Application 層は Middleware 層（control_vf・control_vec・inverter_io）と Library だけに依存する。
 *
 * ### 制御周期の処理
 * @mermaid
 * sequenceDiagram
 *     participant Main as main (100 µs 周期)
 *     participant App as Application 層 vec_app_tick
 *     participant VEC as Middleware 層 control_vec
 *     participant VF as Middleware 層 control_vf
 *     participant IO as Middleware 層 inverter_io（HAL を呼ぶ）
 *     Main->>App: vec_app_tick(dt)
 *     App->>IO: vec_inverter_io_measure()（三相の電流・機械角・ハードウェア遮断）
 *     App->>VEC: vec_update_speed → vec_sincos → vec_clarke → vec_park
 *     App->>VF: vf_is_overcurrent(各相の電流) → oc_filter_update
 *     alt 過電流が oc_trip_count 周期連続 またはハードウェア遮断 (最優先)
 *         App->>IO: vec_inverter_io_shutdown()
 *         Note over App: state = FAULT
 *     else RUN 状態
 *         App->>VF: vf_ramp_step(dt)（速度の目標）
 *         alt 停止指令かつ 0 Hz 到達
 *             App->>IO: vec_inverter_io_shutdown()
 *             Note over App: state = STOP
 *         else 運転継続
 *             App->>VEC: vec_speed_pi → vec_current_pi（id* = 0）
 *             App->>VEC: vec_inv_park → vec_inv_clarke
 *             App->>IO: vec_inverter_io_output(vu, vv, vw)
 *         end
 *     end
 * @endmermaid
 */
#ifndef APP_VEC_H
#define APP_VEC_H

#include <stdbool.h>

#include "app_state.h"
#include "control_vec.h"
#include "control_vf.h"
#include "inverter_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief ベクトル制御のアプリケーションコンテキスト */
typedef struct VecAppContext {
    VecInverterIo io; /**< 計測・電圧指令・遮断（Middleware 層） */
    VfController
        ramp; /**< 速度の目標のランプと過電流しきい値（V/f 制御と共通。v_per_hz は使わない） */
    VecController vec;  /**< 電流制御・速度制御 */
    OcFilter oc_filter; /**< 過電流の連続 N 回判定器（V/f 制御と共通） */
    InvState state;     /**< 現在の状態 */
    bool run_cmd;       /**< 運転指令 */
    float speed_hz;     /**< 直近に計測した回転速度（電気角の周波数）[Hz] */
    float elec_angle_rad; /**< 直近に計測した電気角（極対数 × 機械角。0〜2π に戻す前）[rad] */
    VecDq current_dq; /**< 直近に計測した dq 軸の電流 [A] */
    VecDq ref_dq;     /**< 直近の dq 軸の電流の目標 [A]（RUN 以外は 0） */
    VecDq voltage_dq; /**< 直近の dq 軸の電圧指令 [V]（RUN 以外は 0） */
    float current_a;  /**< 直近に計測した電流ベクトルの大きさ [A] */
    float voltage_v;  /**< 直近に出力した電圧ベクトルの大きさ [V] */
} VecAppContext;

/**
 * @brief アプリケーションを初期化する（STOP 状態から開始）
 * @param app      アプリケーションコンテキスト
 * @param io       注入する入出力（HAL をつないだもの。コピーされる）
 * @param ramp_cfg 速度の目標のランプ（accel_rate_hz_s）と過電流の判定（oc_threshold_a・oc_trip_count）
 * @param vec_cfg  電流制御・速度制御のパラメータ
 * @trace SPEC-CMD-001 SPEC-VEC-005 SPEC-PROT-012
 */
void vec_app_init(VecAppContext *app, const VecInverterIo *io, const VfConfig *ramp_cfg,
                  const VecConfig *vec_cfg);

/**
 * @brief 運転指令を与える（FAULT 中は無視）
 * @param app       アプリケーションコンテキスト
 * @param target_hz 速度の目標（電気角の周波数）[Hz]
 * @trace SPEC-CMD-002 SPEC-PROT-006 SPEC-VEC-012
 */
void vec_app_start(VecAppContext *app, float target_hz);

/**
 * @brief 停止指令を与える（速度の目標を 0 Hz まで下げてから STOP へ遷移）
 * @param app アプリケーションコンテキスト
 * @trace SPEC-CMD-005 SPEC-VEC-014
 */
void vec_app_stop(VecAppContext *app);

/**
 * @brief FAULT をリセットして STOP へ戻す（FAULT 以外では何もしない）
 * @param app アプリケーションコンテキスト
 * @trace SPEC-PROT-008
 */
void vec_app_reset_fault(VecAppContext *app);

/**
 * @brief 制御周期ごとの処理（計測 → 過電流とハードウェア遮断の判定 → 状態別処理）
 *
 * - 三相の電流と機械角は、状態によらず毎周期計測し、速度と dq 軸の電流を求める
 * - 三相のどれか 1 つでも過電流（絶対値がしきい値を超える、または NaN）である周期が oc_trip_count 回続いたら FAULT にする
 * - STOP から RUN に移るときは、前の運転の積分項を消す（vec_reset）
 * - RUN では、速度の目標を V/f 制御と同じランプで変え、0 Hz に達したら STOP にする。
 *   それ以外は q 軸電流の目標を速度制御で、d 軸電流の目標を 0 A として、電圧を三相で指令する
 *
 * @param app  アプリケーションコンテキスト
 * @param dt_s 制御周期 [s]
 * @trace SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-004 SPEC-PROT-001 SPEC-PROT-003 SPEC-PROT-004 SPEC-PROT-005 SPEC-PROT-007 SPEC-PROT-009 SPEC-PROT-011 SPEC-PROT-012 SPEC-VEC-009 SPEC-VEC-010 SPEC-VEC-016
 */
void vec_app_tick(VecAppContext *app, float dt_s);

/**
 * @brief 現在の状態を取得する @param app コンテキスト @return 状態
 * @trace SPEC-CMD-007
 */
InvState vec_app_get_state(const VecAppContext *app);

/**
 * @brief 速度の目標（ランプの出力）を取得する @param app コンテキスト @return 電気角の周波数 [Hz]
 * @trace SPEC-CMD-007 SPEC-VEC-017
 */
float vec_app_get_freq_hz(const VecAppContext *app);

/**
 * @brief 直近に計測した回転速度を取得する @param app コンテキスト @return 電気角の周波数 [Hz]
 * @trace SPEC-VEC-017
 */
float vec_app_get_speed_hz(const VecAppContext *app);

/**
 * @brief 直近に出力した電圧ベクトルの大きさを取得する @param app コンテキスト @return 電圧 [V]
 * @trace SPEC-CMD-007 SPEC-VEC-017
 */
float vec_app_get_voltage_v(const VecAppContext *app);

/**
 * @brief 直近に計測した電流ベクトルの大きさを取得する @param app コンテキスト @return 電流 [A]
 * @trace SPEC-CMD-007 SPEC-VEC-017
 */
float vec_app_get_current_a(const VecAppContext *app);

/**
 * @brief 直近に計測した dq 軸の電流を取得する @param app コンテキスト @return dq 軸の電流 [A]
 * @trace SPEC-VEC-017
 */
VecDq vec_app_get_current_dq(const VecAppContext *app);

/**
 * @brief 直近の dq 軸の電流の目標を取得する @param app コンテキスト @return 電流の目標 [A]（RUN 以外は 0）
 * @trace SPEC-PARAM-009
 */
VecDq vec_app_get_current_ref_dq(const VecAppContext *app);

/**
 * @brief 直近の dq 軸の電圧指令を取得する @param app コンテキスト @return 電圧指令 [V]（RUN 以外は 0）
 * @trace SPEC-PARAM-009
 */
VecDq vec_app_get_voltage_dq(const VecAppContext *app);

/**
 * @brief 直近に計測した電気角を取得する（座標変換と速度の計算に使った角度）
 * @param app コンテキスト
 * @return 電気角 [rad]（0〜2π に戻した値。計算できる範囲を超えるときと NaN のときは 0）
 * @trace SPEC-PARAM-009
 */
float vec_app_get_elec_angle_rad(const VecAppContext *app);

/**
 * @brief 運転指令があるかを取得する @param app コンテキスト @return true: 運転指令がある
 * @trace SPEC-PARAM-009
 */
bool vec_app_get_run_cmd(const VecAppContext *app);

/**
 * @brief 過電流の判定が続いた回数を取得する @param app コンテキスト @return 回数
 * @trace SPEC-PARAM-009
 */
unsigned int vec_app_get_oc_count(const VecAppContext *app);

/**
 * @brief ベクトル制御器を読み取り専用で返す（積分項・電圧の制限の計測と、ゲインの読み出しに使う）
 * @param app コンテキスト
 * @return ベクトル制御器（vec_get_param に渡せる）
 * @trace SPEC-PARAM-008 SPEC-PARAM-009
 */
const VecController *vec_app_get_controller(const VecAppContext *app);

/**
 * @brief 速度の目標のランプと過電流の判定の値を、読み取り専用で返す
 * @param app コンテキスト
 * @return ランプの制御器（vf_get_param・vf_get_param_range に渡せる）
 * @trace SPEC-PARAM-008 SPEC-PARAM-009
 */
const VfController *vec_app_get_ramp(const VecAppContext *app);

/**
 * @brief ゲインと上限の値を変えてよい範囲と条件を返す
 * @param app コンテキスト
 * @param id  パラメータ
 * @return 範囲と条件
 * @trace SPEC-PARAM-008
 */
ParamRange vec_app_get_param_range(const VecAppContext *app, VecParam id);

/**
 * @brief ゲインと上限の値を 1 つ変える（STOP のときだけの値は、RUN と FAULT の間は断る）
 * @param app   コンテキスト
 * @param id    パラメータ
 * @param value 新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-008
 */
ParamResult vec_app_set_param(VecAppContext *app, VecParam id, float value);

/**
 * @brief 速度の目標のランプと過電流の判定の値を 1 つ変える（V/f 制御と同じ検査をする）
 * @param app   コンテキスト
 * @param id    パラメータ（VF_PARAM_ACCEL_RATE・VF_PARAM_OC_THRESHOLD・VF_PARAM_OC_TRIP_COUNT）
 * @param value 新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-003 SPEC-PARAM-008
 */
ParamResult vec_app_set_ramp_param(VecAppContext *app, VfParam id, float value);

#ifdef __cplusplus
}
#endif

#endif /* APP_VEC_H */
