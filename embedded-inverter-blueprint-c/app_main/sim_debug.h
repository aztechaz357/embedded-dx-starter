/**
 * @file sim_debug.h
 * @brief sim_inv の設定値を、動作中に見る・変える指令（波形表示ツールから使う）
 *
 * 指令は 1 行 1 つ。返事は `#` で始まる行で、標準出力の CSV の行の間に出す:
 *
 * | 指令                | 返事                                                                              |
 * |---------------------|-----------------------------------------------------------------------------------|
 * | `params`            | `# param <名前> <今の値> <最小> <最大> <単位> <any か stop>` を値の数だけ、最後に `# end params` |
 * | `set <名前> <値>`   | `# ok set <名前> <新しい値> <反映した時刻 s>` か `# error set <名前> <理由>`        |
 *
 * `any` はいつでも、`stop` は STOP のときだけ変えられる。範囲は、ほかの値によって変わるものがある
 * （負荷抵抗の最大はインダクタンスで決まる）ので、変えた後にもう一度 `params` で確かめる。
 * 指令を送らなければ、出力は今までと 1 バイトも変わらない。
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_DEBUG_H
#define SIM_DEBUG_H

#include <stdio.h>

#include "app_state.h"
#include "app_vec.h"
#include "sim_inverter.h"
#include "sim_options.h"
#include "sim_vec_inverter.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_MIN_INDUCTANCE_H 0.05 /**< 模擬モータのインダクタンスの最小 [H] */
#define SIM_MAX_INDUCTANCE_H 5.0  /**< 模擬モータのインダクタンスの最大 [H] */

/** @brief 制御方式ごとの、指令を反映する先 */
typedef struct {
    SimControl control;   /**< 制御方式 */
    AppContext *app;      /**< V/f 制御のソフト（SIM_CONTROL_VF のとき） */
    SimInverter *motor;   /**< RL 一次遅れの模擬モータ（SIM_CONTROL_VF のとき） */
    VecAppContext *vapp;  /**< ベクトル制御のソフト（SIM_CONTROL_VECTOR のとき） */
    SimVecInverter *pmsm; /**< 仮想 PMSM（SIM_CONTROL_VECTOR のとき） */
} SimTarget;

/**
 * @brief 設定値の指令を 1 つ実行し、返事を書く
 * @param text   指令の行（SimCommand::text）
 * @param target 反映する先
 * @param time_s 今の制御周期の時刻 [s]
 * @param out    返事の書き込み先
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-PARAM-004 SPEC-PARAM-005
 */
void sim_debug_execute(const char *text, const SimTarget *target, double time_s, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* SIM_DEBUG_H */
