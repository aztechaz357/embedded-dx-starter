/**
 * @file firmware/inverter_app.h
 * @brief NUCLEO-G474RE のファームウェアの本体（組み立て・制御周期・指令・記録）
 *
 * リアルタイム OS を使わない firmware/main.c と、TOPPERS/ASP3 を使う rtos/app が同じものを使う。
 * 違うのは、ここの関数を「いつ、どの優先度で呼ぶか」と、過電流と判定する回数だけである。
 *
 * INVERTER_TUNE を定義してビルドすると、設定値を変える指令と変数を選ぶ指令（inverter_tune.h）も受け付ける
 * 調整用のファームウェアになる。定義しなければ、これらの指令は断る。ASP3 を使う調整用は INVERTER_CAPTURE も定義し、
 * 1 ms ごとの電流をためて送る（inverter_capture.h）。
 *
 * | 関数 | 呼ぶところ |
 * |---|---|
 * | inverter_app_init | 起動時に 1 回（割り込みを始める前） |
 * | inverter_app_on_pwm_update | PWM の更新割り込み |
 * | inverter_app_on_control_period | 制御周期ごと（リアルタイム OS を使わない版） |
 * | inverter_app_on_protect・inverter_app_on_output・inverter_app_on_record | 1 ms・5 ms・10 ms ごと（ASP3 を使う版） |
 * | inverter_app_on_capture | 1 ms ごとの保護の判定の後（INVERTER_CAPTURE を定義したとき） |
 * | inverter_app_execute | 指令を 1 行受け取ったとき（UART に送らないので、すぐ終わる） |
 * | inverter_app_report・inverter_app_send_reply | 優先度のいちばん低い処理（UART に送り終わるまで待つ） |
 */
#ifndef INVERTER_APP_H
#define INVERTER_APP_H

#include <stddef.h>
#include <stdint.h>

#define INVERTER_RECORD_HZ  100U /**< 記録の周波数 [Hz]（0.01 s） */
#define INVERTER_CONTROL_HZ 100U /**< OS を使わない版の、制御周期の周波数 [Hz] */
#define INVERTER_LINE_SIZE  128U /**< UART の 1 行の最大の長さ [byte] */
#define INVERTER_REASON_LEN 160U /**< 指令への返事の文の最大の長さ [byte] */
#define INVERTER_WATCH_MAX  4U /**< 同時に選べる変数の数（UART で送れる量から決めた） */

/** @brief 指令への返事の種類 */
typedef enum InverterReplyKind {
    INVERTER_REPLY_NONE,   /**< 返事はない */
    INVERTER_REPLY_TIMING, /**< 制御周期の計測結果 */
    INVERTER_REPLY_ERROR,  /**< 指令を実行しなかった理由 */
    INVERTER_REPLY_TEXT,   /**< 決まった 1 行の文（調整用だけ） */
    INVERTER_REPLY_PARAMS, /**< 設定値の一覧（調整用だけ） */
    INVERTER_REPLY_VARS,   /**< 変数の一覧（調整用だけ） */
    INVERTER_REPLY_WATCH   /**< 変数の選択を受け付けた（調整用だけ） */
} InverterReplyKind;

/** @brief 選んだ変数 */
typedef struct InverterWatch {
    size_t count;                     /**< 選んだ数（0 なら値の行を送らない） */
    size_t index[INVERTER_WATCH_MAX]; /**< 変数の一覧の中の番号（選んだ順） */
} InverterWatch;

/** @brief 指令への返事（実行するところと、UART に送るところを分けるために使う） */
typedef struct InverterReply {
    InverterReplyKind kind;           /**< 種類 */
    char reason[INVERTER_REASON_LEN]; /**< 理由か、返事の文 */
    InverterWatch watch; /**< 選んだ変数（INVERTER_REPLY_WATCH のときだけ使う） */
} InverterReply;

/**
 * @brief 組み立てて CSV の見出しを送る（実機インバータの初期化に失敗したら、ゲートを遮断したまま戻らない）
 * @param control_hz    出力の処理を呼ぶ周波数 [Hz]
 * @param oc_trip_count 過電流でトリップするのに要る、判定が連続した回数
 * @trace SPEC-FW-001 SPEC-FW-004
 */
void inverter_app_init(unsigned int control_hz, unsigned int oc_trip_count);

/** @brief PWM の更新割り込みの処理 */
void inverter_app_on_pwm_update(void);

/** @brief 制御周期 1 回分の処理（判定・出力・記録のすべて） @trace SPEC-FW-001 */
void inverter_app_on_control_period(void);

/** @brief 電流の計測と保護の判定 @trace SPEC-FW-008 */
void inverter_app_on_protect(void);

/** @brief 状態の切り替えと、電圧の計算と指令 @trace SPEC-FW-009 */
void inverter_app_on_output(void);

/** @brief 今の状態を、記録の 1 行分として残す（inverter_app_report が送る） @trace SPEC-FW-002 */
void inverter_app_on_record(void);

/** @brief 今の電流を、1 ms ごとの記録に残す @param now_ms 今の時刻 [ms]（記録の行と同じ 0 秒から数える） @trace SPEC-FW-016 */
void inverter_app_on_capture(uint32_t now_ms);

/** @brief CPU の異常のときの処理（PWM の出力を止める。戻らない） @trace SPEC-FW-004 */
void inverter_app_on_cpu_fault(void);

/** @brief 新しい記録があれば、CSV を 1 行送り、状態を LED に出す @trace SPEC-FW-002 */
void inverter_app_report(void);

/**
 * @brief UART で受け取った 1 行を指令として実行する
 * @param line       1 行
 * @param[out] reply 返事（inverter_app_send_reply で送る）
 * @trace SPEC-FW-002 SPEC-FW-003
 */
void inverter_app_execute(const char *line, InverterReply *reply);

/** @brief 指令への返事を UART に送る @param reply 返事 */
void inverter_app_send_reply(const InverterReply *reply);

#endif /* INVERTER_APP_H */
