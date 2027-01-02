/**
 * @file monitor.h
 * @brief Monitor オブジェクト: 観測できる信号の一覧と、名前で選んだ信号を持つ
 *
 * 信号（ディジタル信号・アナログ信号・変数）を MonitorSignal の一覧として登録し、名前で選んだものだけを読む。
 * 何を登録するか、値をどこへ送るかは、使う側（sim_watch.c）が決める。ここでは文字を出さない。
 *
 * | 種類 | 内容 | 例 |
 * |---|---|---|
 * | MONITOR_DIGITAL  | 0 か 1 の信号 | ゲート・運転指令・異常 |
 * | MONITOR_ANALOG   | 連続して変わる物理量 | 相電流・相電圧・回転速度・トルク |
 * | MONITOR_VARIABLE | ソフトウェアが計算に使う値 | 目標・積分項・判定の回数 |
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef MONITOR_H
#define MONITOR_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MONITOR_MAX 32 /**< 同時に選べる信号の数の上限 */

/** @brief 信号の種類 */
typedef enum {
    MONITOR_DIGITAL = 0, /**< ディジタル信号（0 か 1） */
    MONITOR_ANALOG,      /**< アナログ信号（連続して変わる物理量） */
    MONITOR_VARIABLE     /**< 変数（ソフトウェアが計算に使う値） */
} MonitorKind;

/** @brief 観測できる信号 1 つ */
typedef struct {
    const char *name;                   /**< 名前（選ぶときに使う） */
    const char *unit;                   /**< 単位（なければ "-"） */
    MonitorKind kind;                   /**< 種類 */
    double (*read)(const void *source); /**< 今の値を読む関数 */
} MonitorSignal;

/** @brief Monitor オブジェクト（メンバーを直接変えないこと） */
typedef struct {
    const MonitorSignal *signals; /**< 信号の一覧 */
    size_t signal_count;          /**< 一覧の信号の数 */
    const void *source;           /**< 値を読む先（MonitorSignal::read に渡す） */
    size_t limit;                 /**< 同時に選べる数 */
    size_t count;                 /**< 選んだ数 */
    size_t index[MONITOR_MAX];    /**< 一覧の中の番号（選んだ順） */
} Monitor;

/** @brief monitor_select の結果 */
typedef enum {
    MONITOR_OK = 0,    /**< 選んだ */
    MONITOR_UNKNOWN,   /**< 知らない名前がある */
    MONITOR_DUPLICATE, /**< 同じ名前が 2 回ある */
    MONITOR_TOO_MANY   /**< 同時に選べる数を超えた */
} MonitorResult;

/**
 * @brief 信号の一覧を登録する（何も選んでいない状態から始める）
 * @param m            Monitor オブジェクト
 * @param signals      信号の一覧（m を使う間、残しておくこと）
 * @param signal_count 一覧の信号の数
 * @param source       値を読む先（m を使う間、残しておくこと）
 * @param limit        同時に選べる数（MONITOR_MAX を超えたら MONITOR_MAX にする）
 * @trace SPEC-PARAM-006
 */
void monitor_init(Monitor *m, const MonitorSignal *signals, size_t signal_count, const void *source,
                  size_t limit);

/**
 * @brief 名前の一覧（コンマ区切り、空白なし）で信号を選ぶ。断ったときは、前の選択のまま
 * @param m            Monitor オブジェクト
 * @param names        名前の一覧
 * @param[out] bad     断った名前の先頭（names の中を指す）
 * @param[out] bad_len 断った名前の長さ
 * @return 結果
 * @trace SPEC-PARAM-007
 */
MonitorResult monitor_select(Monitor *m, const char *names, const char **bad, size_t *bad_len);

/** @brief 選択をやめる @param m Monitor オブジェクト @trace SPEC-PARAM-007 */
void monitor_clear(Monitor *m);

/**
 * @brief 選んだ信号の今の値を読む
 * @param m Monitor オブジェクト
 * @param k 何番目に選んだ信号か（0 以上、Monitor::count 未満）
 * @return 今の値
 * @trace SPEC-PARAM-007
 */
double monitor_read(const Monitor *m, size_t k);

/**
 * @brief 種類の、指令の返事に書く名前
 * @param kind 種類
 * @return "digital"・"analog"・"variable"
 * @trace SPEC-PARAM-006
 */
const char *monitor_kind_name(MonitorKind kind);

#ifdef __cplusplus
}
#endif

#endif /* MONITOR_H */
