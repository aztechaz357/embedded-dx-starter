/**
 * @file firmware/inverter_app.h
 * @brief NUCLEO-G474RE のファームウェアの本体（組み立て・制御周期・指令・記録）
 *
 * リアルタイム OS を使わない firmware/main.c と、TOPPERS/ASP3 を使う rtos/app が同じものを使う。
 * 違うのは、ここの関数を「いつ、どの優先度で呼ぶか」だけである。
 *
 * | 関数 | 呼ぶところ |
 * |---|---|
 * | inverter_app_init | 起動時に 1 回（割り込みを始める前） |
 * | inverter_app_on_pwm_update | PWM の更新割り込み |
 * | inverter_app_on_control_period | 制御周期ごと |
 * | inverter_app_execute | 指令を 1 行受け取ったとき（UART に送らないので、すぐ終わる） |
 * | inverter_app_report・inverter_app_send_reply | 優先度のいちばん低い処理（UART に送り終わるまで待つ） |
 */
#ifndef INVERTER_APP_H
#define INVERTER_APP_H

#define INVERTER_CONTROL_HZ 100U /**< 制御周期の周波数 [Hz]（0.01 s） */
#define INVERTER_LINE_SIZE  128U /**< UART の 1 行の最大の長さ [byte] */
#define INVERTER_REASON_LEN 96U /**< 指令を実行しなかった理由の最大の長さ [byte] */

/** @brief 指令への返事の種類 */
typedef enum InverterReplyKind {
    INVERTER_REPLY_NONE,   /**< 返事はない */
    INVERTER_REPLY_TIMING, /**< 制御周期の計測結果 */
    INVERTER_REPLY_ERROR   /**< 指令を実行しなかった理由 */
} InverterReplyKind;

/** @brief 指令への返事（実行するところと、UART に送るところを分けるために使う） */
typedef struct InverterReply {
    InverterReplyKind kind;           /**< 種類 */
    char reason[INVERTER_REASON_LEN]; /**< 理由（INVERTER_REPLY_ERROR のときだけ使う） */
} InverterReply;

/**
 * @brief 組み立てて CSV の見出しを送る（実機インバータの初期化に失敗したら、ゲートを遮断したまま戻らない）
 * @trace SPEC-FW-001 SPEC-FW-004
 */
void inverter_app_init(void);

/** @brief PWM の更新割り込みの処理 */
void inverter_app_on_pwm_update(void);

/** @brief 制御周期 1 回分の処理 @trace SPEC-FW-001 */
void inverter_app_on_control_period(void);

/** @brief CPU の異常のときの処理（PWM の出力を止める。戻らない） @trace SPEC-FW-004 */
void inverter_app_on_cpu_fault(void);

/** @brief 新しい制御周期が終わっていれば、CSV を 1 行送り、状態を LED に出す @trace SPEC-FW-002 */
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
