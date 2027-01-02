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
 * `control_mode`（0: V/f 制御、1: ベクトル制御）を変えると、一覧の中身も、変えた先の制御方式のものになる。
 * 指令を送らなければ、出力は今までと 1 バイトも変わらない。
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_DEBUG_H
#define SIM_DEBUG_H

#include <stdio.h>

#include "sim_target.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_MIN_INDUCTANCE_H 0.05 /**< 模擬モータのインダクタンスの最小 [H] */
#define SIM_MAX_INDUCTANCE_H 5.0  /**< 模擬モータのインダクタンスの最大 [H] */
#define SIM_PMSM_RANGE       4.0f /**< 仮想 PMSM の定数は、標準の値の 1/4〜4 倍まで変えられる */

/**
 * @brief 設定値の指令を 1 つ実行し、返事を書く
 * @param text   指令の行（SimCommand::text）
 * @param[in,out] target 反映する先（control_mode を変えると、SimTarget::control が変わる）
 * @param time_s 今の制御周期の時刻 [s]
 * @param out    返事の書き込み先
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-PARAM-004 SPEC-PARAM-005
 * @trace SPEC-PARAM-013
 */
void sim_debug_execute(const char *text, SimTarget *target, double time_s, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* SIM_DEBUG_H */
