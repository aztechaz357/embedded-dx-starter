/**
 * @file control_task.h
 * @brief [Application 層] タイマ割り込みによる制御周期と、メイン処理との共有データの保護
 *
 * app_state の関数は排他をしない。制御周期を割り込みで回すときは、AppContext を直接触らず、
 * 必ずこのファイルの関数を通す。どの関数も、共有データを割り込み禁止区間の中だけで読み書きする。
 *
 * 割り込み禁止とカウンタはマイコンに依存するので、関数ポインタ（ControlPort）で注入する。
 *
 * @par 使い方
 * 1. control_task_init() を呼ぶ（割り込みを許可する前）
 * 2. 制御周期のタイマ割り込みで control_task_on_timer() を呼ぶ
 * 3. メイン処理から control_task_start() などで指令し、control_task_get_status() で状態を読む
 * 4. HAL の実装と共有データを持つほかの割り込み（PWM の更新割り込みなど）の処理も、
 *    同じ ControlPort の lock / unlock で囲む
 */
#ifndef CONTROL_TASK_H
#define CONTROL_TASK_H

#include <stdbool.h>

#include "app_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 割り込み禁止とカウンタ（マイコンごとに用意する）
 * @trace SPEC-TASK-004
 */
typedef struct ControlPort {
    unsigned int (*lock)(void); /**< 割り込みを禁止し、禁止する前の状態を返す */
    void (*unlock)(unsigned int saved); /**< lock が返した状態に戻す（必ず許可にするのではない） */
    unsigned int (*now)(void); /**< 増え続けるカウンタの値 [カウント]。32 ビットで一周すること */
} ControlPort;

/** @brief 制御周期の計測結果 [カウント]（ControlPort::now の単位） */
typedef struct ControlTiming {
    unsigned int interval_min; /**< 割り込みの間隔の最小 */
    unsigned int interval_max; /**< 割り込みの間隔の最大 */
    unsigned int deviation_max; /**< 設定した周期と間隔の差（絶対値）の最大 = ジッタ */
    unsigned int exec_max; /**< 割り込みの処理時間の最大 */
} ControlTiming;

/** @brief ある 1 つの制御周期の状態（値どうしは必ず同じ周期のもの） */
typedef struct ControlStatus {
    InvState state;        /**< 状態 */
    float freq_hz;         /**< 出力周波数 [Hz] */
    float voltage_v;       /**< 出力電圧指令 [V] */
    float current_a;       /**< 計測電流 [A] */
    float target_hz;       /**< 目標周波数 [Hz] */
    bool run_cmd;          /**< 運転指令があるか */
    unsigned int oc_count; /**< 過電流の判定が続いた回数 */
} ControlStatus;

/** @brief 制御周期の処理と、割り込みとメイン処理で共有するデータ（メンバーを直接触らないこと） */
typedef struct ControlTask {
    ControlPort port;          /**< 割り込み禁止とカウンタ */
    AppContext app;            /**< アプリケーション（共有データ） */
    float dt_s;                /**< 制御周期 [s] */
    unsigned int period_count; /**< 制御周期 [カウント] */
    unsigned int last_count;   /**< 前回の割り込みの時刻 [カウント] */
    bool has_last;             /**< last_count が有効か */
    bool has_interval;         /**< 間隔を 1 回以上計測したか */
    ControlTiming timing;      /**< 計測結果 */
} ControlTask;

/**
 * @brief 初期化する（STOP 状態から開始。制御周期の割り込みを許可する前に呼ぶ）
 * @param task         制御周期の処理
 * @param port         割り込み禁止とカウンタ（内容はコピーされる）
 * @param io           注入する入出力（HAL をつないだもの。コピーされる）
 * @param cfg          V/f 制御パラメータ
 * @param dt_s         制御周期 [s]
 * @param period_count 制御周期 [カウント]（ControlPort::now の単位。ジッタの基準にする）
 * @trace SPEC-TASK-001
 */
void control_task_init(ControlTask *task, const ControlPort *port, const InverterIo *io,
                       const VfConfig *cfg, float dt_s, unsigned int period_count);

/**
 * @brief タイマ割り込みの処理（間隔を計測し、制御周期の処理を 1 回行う）
 *
 * @mermaid
 * sequenceDiagram
 *     participant TIM as タイマ割り込み
 *     participant Task as control_task_on_timer
 *     participant App as app_tick
 *     TIM->>Task: 制御周期ごと
 *     Task->>Task: now() で入った時刻を記録
 *     Note over Task,App: lock() 割り込み禁止
 *     Task->>Task: 前回からの間隔とジッタを更新
 *     Task->>App: app_tick(dt_s)
 *     Task->>Task: now() で処理時間を更新
 *     Note over Task,App: unlock() 元の状態に戻す
 * @endmermaid
 *
 * @param task 制御周期の処理
 * @trace SPEC-TASK-001 SPEC-TASK-002 SPEC-TASK-003
 */
void control_task_on_timer(ControlTask *task);

/**
 * @brief 保護の判定だけを 1 回行う（app_protect を参照）。出力の処理より短い周期のタスクから呼ぶ
 * @param task 制御周期の処理
 * @trace SPEC-FW-008 SPEC-FW-010 SPEC-TASK-003
 */
void control_task_on_protect(ControlTask *task);

/**
 * @brief 出力の処理だけを 1 回行い、間隔と処理時間を計測する（app_control を参照）
 *
 * control_task_on_protect と組にして使い、control_task_on_timer とは一緒に使わない。
 * control_task_init の dt_s と period_count には、この関数を呼ぶ周期を渡す。
 *
 * @param task 制御周期の処理
 * @trace SPEC-FW-009 SPEC-FW-010 SPEC-TASK-002 SPEC-TASK-003
 */
void control_task_on_control(ControlTask *task);

/**
 * @brief 運転指令を与える（app_start を参照）
 * @param task      制御周期の処理
 * @param target_hz 目標周波数 [Hz]
 * @trace SPEC-TASK-003
 */
void control_task_start(ControlTask *task, float target_hz);

/**
 * @brief 停止指令を与える（app_stop を参照）
 * @param task 制御周期の処理
 * @trace SPEC-TASK-003
 */
void control_task_stop(ControlTask *task);

/**
 * @brief FAULT をリセットする（app_reset_fault を参照）
 * @param task 制御周期の処理
 * @trace SPEC-TASK-003
 */
void control_task_reset_fault(ControlTask *task);

/**
 * @brief 制御パラメータを 1 つ変える（app_set_param を参照）
 *
 * 検査と反映を同じ割り込み禁止区間で行うので、STOP かを調べてから反映するまでの間に、RUN に変わることはない。
 *
 * @param task  制御周期の処理
 * @param id    制御パラメータ
 * @param value 新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由（何も変えない）
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003 SPEC-TASK-003
 */
ParamResult control_task_set_param(ControlTask *task, VfParam id, float value);

/**
 * @brief 制御パラメータの今の値を読む（app_get_param を参照）
 * @param task 制御周期の処理
 * @param id   制御パラメータ
 * @return 今の値
 * @trace SPEC-PARAM-001 SPEC-TASK-003
 */
float control_task_get_param(const ControlTask *task, VfParam id);

/**
 * @brief 制御パラメータを変えてよい範囲と条件を読む（app_get_param_range を参照）
 * @param task 制御周期の処理
 * @param id   制御パラメータ
 * @return 範囲と条件
 * @trace SPEC-PARAM-002 SPEC-PARAM-003 SPEC-TASK-003
 */
ParamRange control_task_get_param_range(const ControlTask *task, VfParam id);

/**
 * @brief 状態をまとめて読む
 * @param task 制御周期の処理
 * @return 同じ制御周期の状態と変数
 * @trace SPEC-TASK-003
 */
ControlStatus control_task_get_status(const ControlTask *task);

/**
 * @brief 制御周期の計測結果を読む
 * @param task   制御周期の処理
 * @param timing [out] 計測結果（false のときは変更しない）
 * @return 割り込みの間隔を 1 回以上計測していれば true
 * @trace SPEC-TASK-002 SPEC-TASK-003
 */
bool control_task_get_timing(const ControlTask *task, ControlTiming *timing);

/**
 * @brief 制御周期の計測をやり直す（次の割り込みから数え始める）
 * @param task 制御周期の処理
 * @trace SPEC-TASK-002 SPEC-TASK-003
 */
void control_task_reset_timing(ControlTask *task);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_TASK_H */
