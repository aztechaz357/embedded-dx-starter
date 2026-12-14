/**
 * @file sim_input.h
 * @brief 実時間モードで標準入力から指令の行を受け取る（制御周期を止めない）
 *
 * 別のスレッドが標準入力を 1 行ずつ読み、行の待ち行列に入れる。制御周期の始めに
 * sim_input_poll() で届いた行を取り出す。読む側（制御周期）は待たされない。
 *
 * - 標準入力が閉じられたら（EOF）、読むのをやめる。シミュレーションは続ける
 * - SIM_INPUT_LINE 以上の長い行と、待ち行列が一杯のときに届いた行は捨て、標準エラーに出す
 * - スレッドは C の標準入出力（stdin の FILE）を使わず、OS の読み込みを直接使う
 *   （終了時に stdin のロックを持ったまま止まるのを避けるため）
 *
 * Windows は Win32 のスレッド、それ以外は POSIX スレッドを使う。
 */
#ifndef SIM_INPUT_H
#define SIM_INPUT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_INPUT_LINE  128 /**< 1 行の最大の長さ [byte]（終端を含む） */
#define SIM_INPUT_QUEUE 64  /**< 待ち行列に入る行の数 */

/**
 * @brief 標準入力を読むスレッドを始める
 * @return true: 始められた / false: スレッドを作れなかった（指令は受け取れない）
 * @trace SPEC-SIM-007
 */
bool sim_input_begin(void);

/**
 * @brief 届いた行を 1 つ取り出す（待たない）
 * @param[out] line 取り出した行（改行を含まない、終端付き）
 * @param size     line の大きさ [byte]（SIM_INPUT_LINE 以上にする）
 * @return true: 取り出した / false: 届いた行がない
 * @trace SPEC-SIM-007
 */
bool sim_input_poll(char *line, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* SIM_INPUT_H */
