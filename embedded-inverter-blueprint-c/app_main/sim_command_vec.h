/**
 * @file sim_command_vec.h
 * @brief sim_inv への指令を、ベクトル制御のソフトと仮想 PMSM に反映する
 *
 * 指令の形式と解析は sim_command.h と同じ。評価ボードのファームウェアはベクトル制御を使わないので、
 * この部品は PC の sim_inv だけに入れる（ファームウェアの大きさを変えないため）。
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_COMMAND_VEC_H
#define SIM_COMMAND_VEC_H

#include "app_vec.h"
#include "sim_command.h"
#include "sim_vec_inverter.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 指令をベクトル制御のソフトと仮想 PMSM に反映する（quit と load は何もしない。quit は呼び出し側で終える）
 * @param cmd  指令
 * @param app  ベクトル制御のアプリケーションコンテキスト（run / stop / reset）
 * @param pmsm 仮想 PMSM をつないだ模擬インバータ（torque）
 * @trace SPEC-SIM-007 SPEC-VEC-023
 */
void sim_command_apply_vec(const SimCommand *cmd, VecAppContext *app, SimVecInverter *pmsm);

#ifdef __cplusplus
}
#endif

#endif /* SIM_COMMAND_VEC_H */
