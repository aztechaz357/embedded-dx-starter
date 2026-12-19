/**
 * @file sim_options.h
 * @brief sim_inv の起動オプション（実時間モード・実行時間）の解析
 *
 * - オプションなし: 標準シナリオ（0〜2.5 s）を一気に計算して CSV を出す（今までどおり）
 * - `--realtime`: 制御周期ごとに実時間に合わせて 1 行ずつ出力し、行ごとに flush する
 * - `--duration <秒>`: 実行時間。実時間モードの 0 は止められるまで続ける
 * - `--commands <ファイル>`: 標準シナリオの代わりに、時刻付きの指令ファイル（sim_command.h）を使う
 * - `--manual`: 実時間モードで標準シナリオを使わず、標準入力の指令だけで動かす
 * - `--control vf|vector`: 制御方式（既定は vf。vector は仮想 PMSM をベクトル制御で動かす）
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_OPTIONS_H
#define SIM_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_DT_S               0.01 /**< 制御周期 [s] */
#define SIM_DEFAULT_DURATION_S 2.5 /**< 既定の実行時間 [s]（標準シナリオの長さ） */
#define SIM_UNLIMITED_STEPS    (-1L) /**< sim_options_last_step: 終わりなし */
#define SIM_VEC_SUBSTEPS       100 /**< ベクトル制御で CSV の 1 行（10 ms）あたりに計算する回数 */
#define SIM_VEC_DT_S           (SIM_DT_S / SIM_VEC_SUBSTEPS) /**< ベクトル制御の制御周期 [s]（100 µs） */

/** @brief 計算で決まる範囲の端に足す余裕（端の値が、丸めの誤差で範囲の外にならないようにする） */
#define SIM_PARAM_TOLERANCE 1.00001

/** @brief 制御方式 */
typedef enum {
    SIM_CONTROL_VF = 0, /**< V/f 制御（RL 一次遅れの模擬モータ） */
    SIM_CONTROL_VECTOR  /**< ベクトル制御（仮想 PMSM） */
} SimControl;

/** @brief 起動オプション */
typedef struct {
    bool realtime;     /**< true: 実時間モード（--realtime） */
    double duration_s; /**< 実行時間 [s]。実時間モードの 0 は終わりなし */
    const char *commands_path; /**< 時刻付きの指令ファイル（--commands）。NULL は標準シナリオ */
    bool manual; /**< true: 標準シナリオを使わない（--manual、実時間モードのみ） */
    SimControl control; /**< 制御方式（--control。既定は SIM_CONTROL_VF） */
} SimOptions;

/** @brief sim_parse_options の結果 */
typedef enum {
    SIM_OPT_OK = 0, /**< 解析できた（実行する） */
    SIM_OPT_HELP,   /**< --help が指定された（使い方を出して終了する） */
    SIM_OPT_ERROR   /**< 不正なオプション（err に理由を入れる） */
} SimOptResult;

/**
 * @brief 起動オプションを解析する
 *
 * `--duration` は `--duration 1.5` と `--duration=1.5` のどちらでも書ける。
 * `--duration` は `--realtime` か `--commands` と一緒にだけ使える（オプションなしの出力を変えないため）。
 * `--commands` も `--commands <ファイル>` と `--commands=<ファイル>` のどちらでも書ける。
 * `--manual` は `--realtime` と一緒にだけ使え、`--commands` とは一緒に使えない。
 * `--control` も `--control vector` と `--control=vector` のどちらでも書ける。
 *
 * @param argc    main の argc
 * @param argv    main の argv（argv[0] はプログラム名として読み飛ばす）
 * @param[out] out 解析結果（SIM_OPT_OK 以外のときも既定値で初期化する）
 * @param[out] err エラーの理由（SIM_OPT_ERROR のとき）。NULL 可
 * @param errlen  err の大きさ [byte]
 * @return 解析結果
 * @trace SPEC-SIM-005 SPEC-SIM-006 SPEC-SIM-007 SPEC-SIM-008 SPEC-VEC-015
 */
SimOptResult sim_parse_options(int argc, const char *const argv[], SimOptions *out, char *err,
                               size_t errlen);

/**
 * @brief 最後に出力する制御周期の番号を返す
 *
 * 時刻 0 s の周期を 0 番とし、実行時間 ÷ 制御周期を四捨五入した番号まで出力する
 * （既定の 2.5 s なら 250 番 = 251 行）。
 *
 * @param opt 起動オプション
 * @return 最後の周期の番号。実時間モードで実行時間 0 のときは SIM_UNLIMITED_STEPS
 * @trace SPEC-SIM-006
 */
long sim_options_last_step(const SimOptions *opt);

/**
 * @brief 使い方の文字列
 * @return 複数行の使い方（改行で終わる）
 */
const char *sim_options_usage(void);

#ifdef __cplusplus
}
#endif

#endif /* SIM_OPTIONS_H */
