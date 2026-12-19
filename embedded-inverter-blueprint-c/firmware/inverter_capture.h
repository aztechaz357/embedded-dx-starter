/**
 * @file firmware/inverter_capture.h
 * @brief 1 ms ごとの電流をためて、FAULT の前後か、指令した時刻の前後を後から送る（ASP3 を使う調整用だけ）
 *
 * UART は 1 ms ごとに送り続けられるほど速くないので、メモリにためておき、止めてから少しずつ送る。
 * 読むだけで、保護の判定・しきい値・出力は変えない。マイコンに依存しないので、PC でテストする。
 *
 * | 関数 | 呼ぶところ |
 * |---|---|
 * | inverter_capture_record | 1 ms ごとの保護の判定の後（割り込み禁止区間の中） |
 * | inverter_capture_request | 指令を受けたとき（割り込み禁止区間の中） |
 * | inverter_capture_is_ready・inverter_capture_finish | UART に送る処理（割り込み禁止区間の中） |
 * | inverter_capture_line | UART に送る処理（送っている間はためないので、排他はいらない） |
 * | inverter_capture_parse・inverter_capture_reply | 指令を受けたとき（共有データを使わない） |
 */
#ifndef INVERTER_CAPTURE_H
#define INVERTER_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "control_task.h"

#ifdef __cplusplus
extern "C" {
#endif

#define INVERTER_CAPTURE_ROWS  500U /**< ためる行の数（1 ms ごとに 1 行） */
#define INVERTER_CAPTURE_AFTER 100U /**< きっかけの行から後の行の数 */

/** @brief 記録の状態 */
typedef enum InverterCaptureState {
    INVERTER_CAPTURE_STOPPED,   /**< ためていない */
    INVERTER_CAPTURE_WAITING,   /**< ためながら、きっかけを待っている */
    INVERTER_CAPTURE_AFTERMATH, /**< きっかけの後の行をためている */
    INVERTER_CAPTURE_SENDING    /**< ためるのを止めて、送っている */
} InverterCaptureState;

/** @brief 指令の種類 */
typedef enum InverterCaptureRequest {
    INVERTER_CAPTURE_ON,     /**< 記録を始める */
    INVERTER_CAPTURE_OFF,    /**< 記録をやめる */
    INVERTER_CAPTURE_NOW,    /**< 今の前後を送る */
    INVERTER_CAPTURE_INVALID /**< 読めない指令 */
} InverterCaptureRequest;

/** @brief 指令の結果 */
typedef enum InverterCaptureResult {
    INVERTER_CAPTURE_OK,        /**< 受け付けた */
    INVERTER_CAPTURE_NOT_ON,    /**< 記録を始めていない */
    INVERTER_CAPTURE_BUSY,      /**< 前の記録が終わっていない */
    INVERTER_CAPTURE_BAD_FORMAT /**< 指令が読めない */
} InverterCaptureResult;

/** @brief ためる 1 行（4 byte） */
typedef struct InverterCaptureRow {
    int16_t current_ca; /**< 電流 [0.01 A]（INT16_MAX なら、測れなかった） */
    uint8_t oc_count;   /**< 過電流の判定が続いた回数 */
    uint8_t elapsed_ms; /**< 1 つ前の行からの時間 [ms] */
} InverterCaptureRow;

/** @brief 記録（すべて 0 なら、ためていない状態） */
typedef struct InverterCapture {
    InverterCaptureRow rows[INVERTER_CAPTURE_ROWS]; /**< ためた行（いっぱいなら古い順に上書き） */
    InverterCaptureState state;                     /**< 状態 */
    size_t next;                                    /**< 次に書く位置 */
    size_t count;                                   /**< ためた行の数 */
    size_t remaining;    /**< きっかけの後にためる、残りの行の数 */
    uint32_t last_ms;    /**< 最後にためた行の時刻 [ms] */
    uint32_t trigger_ms; /**< きっかけの時刻 [ms] */
    uint32_t line_ms;    /**< 次に送る行の時刻 [ms] */
    size_t sent;         /**< 送った行の数（見出しを含む） */
    bool by_fault;       /**< きっかけが FAULT か（false なら指令） */
    bool enabled;        /**< 送り終わったら、次の記録を始めるか */
    bool now_requested;  /**< 次の行を、指令によるきっかけにするか */
    bool was_fault;      /**< 前回が FAULT だったか */
} InverterCapture;

/**
 * @brief 1 行ためる。FAULT になったら、その前後を残して止める
 * @param capture 記録
 * @param now_ms  今の時刻 [ms]
 * @param status  今の状態
 * @trace SPEC-FW-016
 */
void inverter_capture_record(InverterCapture *capture, uint32_t now_ms,
                             const ControlStatus *status);

/** @brief 指令を読む @param text "capture" より後ろの文字列 @return 指令の種類 */
InverterCaptureRequest inverter_capture_parse(const char *text);

/**
 * @brief 指令を実行する
 * @param capture 記録
 * @param request 指令の種類
 * @return 結果
 * @trace SPEC-FW-016
 */
InverterCaptureResult inverter_capture_request(InverterCapture *capture,
                                               InverterCaptureRequest request);

/**
 * @brief 指令への返事の文を作る（改行は含まない）
 * @param request  指令の種類
 * @param result   結果
 * @param[out] out 返事
 * @param size     out の大きさ [byte]
 */
void inverter_capture_reply(InverterCaptureRequest request, InverterCaptureResult result, char *out,
                            size_t size);

/** @brief 送る記録があるか @param capture 記録 @return あれば true */
bool inverter_capture_is_ready(const InverterCapture *capture);

/**
 * @brief 次に送る 1 行を作る（改行を含む）。見出し・ためた行・終わりの行の順になる
 * @param capture   記録
 * @param[out] line 行
 * @param size      line の大きさ [byte]
 * @return true: まだ続きがある / false: これが終わりの行（inverter_capture_finish を呼ぶ）
 * @trace SPEC-FW-016
 */
bool inverter_capture_line(InverterCapture *capture, char *line, size_t size);

/** @brief 送り終わったので、次の記録を始める（やめる指令があれば止める） @param capture 記録 */
void inverter_capture_finish(InverterCapture *capture);

#ifdef __cplusplus
}
#endif

#endif /* INVERTER_CAPTURE_H */
