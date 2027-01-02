/**
 * @file firmware/inverter_tune.h
 * @brief 調整用のファームウェアだけが受け付ける、設定値と変数の指令
 *
 * 形式と、断る理由の文は、PC のシミュレータ（app_main/sim_debug.h・sim_watch.h）と同じにする。違うのは次の点:
 *
 * - 模擬モータの定数と負荷はない（モータは仮想評価ボードの側にある）
 * - 三相のデューティ比と、出力の位相がある
 * - 同時に選べる変数は INVERTER_WATCH_MAX 個まで。`vars` の返事の終わりに `# max <数>` で知らせる
 * - 変数を送る間隔は 10 ms だけ
 *
 * 指令の実行（inverter_tune_execute）は返事を作るだけで、UART には送らない。送るのは inverter_app.c が行う。
 * マイコンに依存しないので、PC のテスト（tests/integration/test_inverter_tune.cpp）でシミュレータと比べる。
 */
#ifndef INVERTER_TUNE_H
#define INVERTER_TUNE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "control_task.h"
#include "inverter_app.h"
#include "stm32_pwm_calc.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 記録の 1 行分の、すべての変数の元になる値（同じ割り込み禁止区間で読む） */
typedef struct InverterSignals {
    ControlStatus status; /**< 制御の状態 */
    Stm32Measure measure; /**< 実機インバータの値 */
} InverterSignals;

/**
 * @brief 設定値か変数の指令を 1 つ実行し、返事を作る
 * @param text       指令の行
 * @param task       設定値を反映する先
 * @param tick       次に記録する行の番号（変えた値を使い始める時刻として返す）
 * @param[out] reply 返事
 * @trace SPEC-FW-012 SPEC-FW-013 SPEC-FW-014
 */
void inverter_tune_execute(const char *text, ControlTask *task, uint32_t tick,
                           InverterReply *reply);

/**
 * @brief 一覧の返事を 1 行作る（改行を含む）
 * @param kind      INVERTER_REPLY_PARAMS か INVERTER_REPLY_VARS
 * @param task      設定値を読む先
 * @param index     行の番号（0 から）
 * @param[out] line 行
 * @param size      line の大きさ [byte]
 * @return true: 作った / false: もう行がない
 * @trace SPEC-FW-012 SPEC-FW-014
 */
bool inverter_tune_list_line(InverterReplyKind kind, const ControlTask *task, size_t index,
                             char *line, size_t size);

/**
 * @brief 選んだ変数の値の行を作る（改行を含む）
 * @param watch     選んだ変数（1 個以上）
 * @param tick      記録の行の番号
 * @param signals   その行の値
 * @param[out] line 行
 * @param size      line の大きさ [byte]
 * @trace SPEC-FW-014
 */
void inverter_tune_row(const InverterWatch *watch, uint32_t tick, const InverterSignals *signals,
                       char *line, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* INVERTER_TUNE_H */
