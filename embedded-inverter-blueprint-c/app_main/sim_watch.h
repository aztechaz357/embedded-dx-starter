/**
 * @file sim_watch.h
 * @brief sim_inv の変数を名前で選び、制御周期ごとに出す指令（波形表示ツールから使う）
 *
 * | 指令                     | 返事                                                                        |
 * |--------------------------|-----------------------------------------------------------------------------|
 * | `vars`                   | `# var <名前> <単位>` を変数の数だけ、最後に `# end vars`                   |
 * | `watch <名前>,<名前>,…` | `# ok watch <名前>,<名前>,…` か `# error watch <理由>`                     |
 * | `watch off`              | `# ok watch off`                                                            |
 * | `period <ms>`            | `# ok period <ms>` か `# error period <理由>`（10 か 1。1 はベクトル制御だけ） |
 *
 * ベクトル制御の `vars` は、`# end vars` の前に、選べる間隔を `# period <ms>` で返す。
 *
 * 選んだ後は、CSV の行の次に `@<時刻 s>,<値>,<値>,…` を出す（値は選んだ順、小数点以下 4 桁）。
 * 間隔が 1 ms のときは、CSV の行の間にも出し、時刻を小数点以下 3 桁にする。
 * CSV の行と同じ時刻の、同じ計算の後の値である。0 か 1 の変数と、単位のない変数の単位は `-` とする。
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_WATCH_H
#define SIM_WATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "sim_target.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_WATCH_MAX 8 /**< 同時に選べる変数の数 */

/** @brief 選んだ変数（始めは count を 0 にする） */
typedef struct {
    size_t count;                /**< 選んだ数（0 なら `@` の行を出さない） */
    size_t index[SIM_WATCH_MAX]; /**< 変数の一覧の中の番号（選んだ順） */
    bool fast;                   /**< true: 1 ms ごと / false: 10 ms ごと */
} SimWatch;

/**
 * @brief 変数の指令（vars・watch・period）を 1 つ実行し、返事を書く
 * @param text      指令の行（SimCommand::text）
 * @param target    変数を読む先
 * @param[in,out] watch 選んだ変数（断ったときは変えない）
 * @param out       返事の書き込み先
 * @return true: 変数の指令だった / false: ほかの指令なので何もしなかった
 * @trace SPEC-PARAM-006 SPEC-PARAM-007 SPEC-PARAM-011
 */
bool sim_watch_execute(const char *text, const SimTarget *target, SimWatch *watch, FILE *out);

/**
 * @brief 選んだ変数の今の値を 1 行書く（選んでいなければ何も書かない）
 * @param watch  選んだ変数
 * @param target 変数を読む先
 * @param time_s 時刻 [s]
 * @param out    書き込み先
 * @trace SPEC-PARAM-007
 */
void sim_watch_print(const SimWatch *watch, const SimTarget *target, double time_s, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* SIM_WATCH_H */
