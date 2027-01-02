/**
 * @file sim_command.h
 * @brief sim_inv への指令（運転・停止・異常リセット・負荷・終了）の解析と反映
 *
 * 指令は 1 行 1 指令のテキスト（Rust 版と同じ形式）:
 *
 * | 指令            | 意味                                         |
 * |-----------------|----------------------------------------------|
 * | `run <Hz>`      | 目標周波数を指定して運転（FAULT 中は無視）   |
 * | `stop`          | 減速して停止                                 |
 * | `reset`         | FAULT をリセットして STOP へ（FAULT 以外は何もしない） |
 * | `load <Ω>`      | シミュレーションの負荷抵抗を変える（V/f 制御） |
 * | `torque <N·m>`  | 仮想 PMSM の負荷トルクを変える（ベクトル制御） |
 * | `quit`          | シミュレーションを終える                     |
 *
 * 設定値の指令（`params`・`set <名前> <値>`）と変数の指令（`vars`・`watch <名前>,…`・`period <ms>`）は、行をそのまま
 * SimCommand::text に入れて返す。中身の解析と実行は sim_debug.h・sim_watch.h で行い、ファームウェアでは使えない。
 *
 * 前後の空白と行末の CR は無視する。空の行は指令なしとして読み飛ばす。
 * 選んだ制御方式のモータにない量を変える指令（V/f 制御の torque、ベクトル制御の load）は、反映するときに無視する。
 *
 * 時刻付きの指令ファイル（`--commands`）は、1 行に `<時刻 s> <指令>` を書く（例: `0.10 run 50`）。
 * `#` で始まる行と空の行は読み飛ばす。時刻は前の行と同じか後でなければならない。
 * 指令は、時刻 ÷ 制御周期を四捨五入した番号の周期の始めに反映する。
 *
 * 層の外（app_main）の部品なので、標準ライブラリを使ってよい。
 */
#ifndef SIM_COMMAND_H
#define SIM_COMMAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "app_state.h"
#include "sim_inverter.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_CMD_LINE 128 /**< 1 行の大きさの上限 [byte]（終端を含む。超えたら形式違い） */
#ifndef SIM_CMD_WATCH_LINE
/**
 * @brief 信号を選ぶ指令（watch）の、1 行の大きさの上限 [byte]（終端を含む）
 *
 * PC では、すべての信号を 1 行で選べるように 512 にする（CMakeLists.txt）。ファームウェアではスタックを増やさないように、
 * ほかの指令と同じ大きさのままにする。
 */
#define SIM_CMD_WATCH_LINE SIM_CMD_LINE
#endif
#define SIM_CMD_MAX_FREQ_HZ   400.0  /**< run で指定できる最大の周波数 [Hz] */
#define SIM_CMD_MIN_LOAD_OHM  0.1    /**< load で指定できる最小の抵抗 [Ω] */
#define SIM_CMD_MAX_LOAD_OHM  1000.0 /**< load で指定できる最大の抵抗 [Ω] */
#define SIM_CMD_MAX_TORQUE_NM 10.0 /**< torque で指定できる最大の負荷トルク [N·m] */

/** @brief 指令の種類 */
typedef enum {
    SIM_CMD_RUN = 0, /**< 運転（value: 目標周波数 [Hz]） */
    SIM_CMD_STOP,    /**< 停止 */
    SIM_CMD_RESET,   /**< 異常リセット */
    SIM_CMD_LOAD,    /**< 負荷抵抗の変更（value: 抵抗 [Ω]） */
    SIM_CMD_QUIT,    /**< 終了 */
    SIM_CMD_DEBUG,   /**< 設定値と変数の指令（text: 行の全体） */
    SIM_CMD_TORQUE   /**< 負荷トルクの変更（value: トルク [N·m]） */
} SimCmdKind;

/** @brief 指令 1 つ */
typedef struct {
    SimCmdKind kind; /**< 種類 */
    double value; /**< 値（run: 周波数 [Hz]、load: 抵抗 [Ω]、torque: トルク [N·m]、ほかは 0） */
    char text[SIM_CMD_WATCH_LINE]; /**< 行の全体（SIM_CMD_DEBUG のとき。ほかは空の文字列） */
} SimCommand;

/** @brief sim_command_parse の結果 */
typedef enum {
    SIM_CMD_PARSE_OK = 0, /**< 指令として読めた */
    SIM_CMD_PARSE_EMPTY,  /**< 空の行（指令なし） */
    SIM_CMD_PARSE_ERROR   /**< 形式が違う（err に理由を入れる） */
} SimCmdParseResult;

/**
 * @brief 1 行を指令として読む
 *
 * run の周波数は 0 より大きく SIM_CMD_MAX_FREQ_HZ 以下、load の抵抗は
 * SIM_CMD_MIN_LOAD_OHM 以上 SIM_CMD_MAX_LOAD_OHM 以下、torque のトルクは 0 以上 SIM_CMD_MAX_TORQUE_NM 以下の
 * 有限の数とする。
 *
 * @param line     1 行（改行はあってもなくてもよい）
 * @param[out] out 読んだ指令（SIM_CMD_PARSE_OK のとき）
 * @param[out] err 形式が違う理由（SIM_CMD_PARSE_ERROR のとき）。NULL 可
 * @param errlen   err の大きさ [byte]
 * @return 解析結果
 * @trace SPEC-SIM-007 SPEC-SIM-008
 */
SimCmdParseResult sim_command_parse(const char *line, SimCommand *out, char *err, size_t errlen);

/**
 * @brief 指令を V/f 制御のソフトとシミュレーションに反映する
 *
 * quit・torque と、設定値の指令は何もしない（呼び出し側で扱う）。
 * @param cmd   指令
 * @param app   アプリケーションコンテキスト（run / stop / reset）
 * @param motor 模擬インバータ（load）
 * @return true: 反映した / false: load の抵抗が大きすぎて、模擬モータの計算が発散するので反映しなかった
 * @trace SPEC-SIM-007 SPEC-PARAM-005
 */
bool sim_command_apply(const SimCommand *cmd, AppContext *app, SimInverter *motor);

/** @brief 時刻付きの指令（反映する周期の番号と指令） */
typedef struct {
    long step;      /**< 反映する制御周期の番号（時刻 0 s が 0 番） */
    SimCommand cmd; /**< 指令 */
} SimTimedCommand;

/** @brief 時刻付きの指令の列（周期の番号の順） */
typedef struct {
    SimTimedCommand
        *items; /**< 指令（sim_script_load が確保する。固定の列なら静的な配列でもよい） */
    size_t count; /**< 指令の数 */
    size_t next;  /**< 次に反映する指令の位置 */
    bool owned;   /**< true: items を sim_script_free で解放する */
} SimScript;

/**
 * @brief 時刻付きの指令ファイルを読む
 * @param fp       読むファイル
 * @param dt_s     制御周期 [s]（時刻を周期の番号にする）
 * @param[out] out 読んだ指令の列（成功したときだけ。sim_script_free で解放する）
 * @param[out] err 失敗の理由（行の番号を含む）。NULL 可
 * @param errlen   err の大きさ [byte]
 * @return true: すべての行を読めた / false: 形式の違う行がある、または時刻が戻っている
 * @trace SPEC-SIM-008
 */
bool sim_script_load(FILE *fp, double dt_s, SimScript *out, char *err, size_t errlen);

/**
 * @brief 指令の列のうち、この周期に反映するものを 1 つ取り出す
 * @param script 指令の列
 * @param step   今の制御周期の番号
 * @return この周期の指令（なければ NULL）。同じ周期の指令が複数あれば、呼ぶたびに書いた順に返す
 * @trace SPEC-SIM-007 SPEC-SIM-008
 */
const SimCommand *sim_script_next(SimScript *script, long step);

/**
 * @brief sim_script_load が確保した領域を解放する
 * @param script 指令の列
 */
void sim_script_free(SimScript *script);

#ifdef __cplusplus
}
#endif

#endif /* SIM_COMMAND_H */
