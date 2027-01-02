/**
 * @file sim_watch.h
 * @brief sim_inv の信号（ディジタル・アナログ・変数）を名前で選び、制御周期ごとに出す指令（波形表示ツールから使う）
 *
 * | 指令                     | 返事                                                                        |
 * |--------------------------|-----------------------------------------------------------------------------|
 * | `vars`                   | `# var <名前> <単位> <種類>` を信号の数だけ、`# max <同時に選べる数>`、最後に `# end vars` |
 * | `watch <名前>,<名前>,…` | `# ok watch <名前>,<名前>,…` か `# error watch <理由>`                     |
 * | `watch off`              | `# ok watch off`                                                            |
 * | `period <ms>`            | `# ok period <ms>` か `# error period <理由>`（10 か 1。1 はベクトル制御だけ） |
 *
 * 種類は `digital`・`analog`・`variable`（monitor.h の MonitorKind）。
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
#include <stdio.h>

#include "monitor.h"
#include "sim_target.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 選んだ信号と、出す間隔（sim_watch_init で始める） */
typedef struct {
    Monitor monitor; /**< 信号の一覧と、選んだ信号 */
    bool has_fast;   /**< 1 ms ごとを選べるか（ベクトル制御だけ） */
    bool fast;       /**< true: 1 ms ごと / false: 10 ms ごと */
} SimWatch;

/**
 * @brief 制御方式に合う信号の一覧を Monitor に登録する（何も選ばず、10 ms ごとから始める）
 * @param watch  選んだ信号
 * @param target 値を読む先（watch を使う間、残しておくこと。SimTarget::control は先に決めておくこと）
 * @trace SPEC-PARAM-006 SPEC-PARAM-009
 */
void sim_watch_init(SimWatch *watch, const SimTarget *target);

/**
 * @brief 変数の指令（vars・watch・period）を 1 つ実行し、返事を書く
 * @param text      指令の行（SimCommand::text）
 * @param[in,out] watch 選んだ信号（断ったときは変えない）
 * @param out       返事の書き込み先
 * @return true: 変数の指令だった / false: ほかの指令なので何もしなかった
 * @trace SPEC-PARAM-006 SPEC-PARAM-007 SPEC-PARAM-011
 */
bool sim_watch_execute(const char *text, SimWatch *watch, FILE *out);

/**
 * @brief 選んだ信号の今の値を 1 行書く（選んでいなければ何も書かない）
 * @param watch  選んだ信号
 * @param time_s 時刻 [s]
 * @param out    書き込み先
 * @trace SPEC-PARAM-007
 */
void sim_watch_print(const SimWatch *watch, double time_s, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* SIM_WATCH_H */
