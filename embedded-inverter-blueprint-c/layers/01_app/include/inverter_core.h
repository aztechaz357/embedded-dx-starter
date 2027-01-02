/**
 * @file inverter_core.h
 * @brief [Application 層] 制御方式に共通の本体（状態遷移・保護・運転指令）
 *
 * V/f 制御（app_state）とベクトル制御（app_vec）は、状態（STOP / RUN / FAULT）・運転指令・過電流の連続の数・
 * ランプをこの本体に持たせる。制御方式ごとの処理は、計測と、電圧の計算と、入出力の呼び出しだけになる。
 *
 * 本体は入出力を呼ばない。ゲートを遮断する必要があることは、inv_core_protect() の戻り値と INV_STEP_SHUTDOWN で伝える。
 *
 * ### 1 周期の使い方
 * @mermaid
 * sequenceDiagram
 *     participant App as 制御方式（app_state・app_vec）
 *     participant Core as inverter_core
 *     App->>App: 計測し、過電流かを判定する
 *     App->>Core: inv_core_protect(過電流か, ハードウェア遮断か)
 *     Core-->>App: true なら、この周期に FAULT になった → ゲートを遮断する
 *     App->>Core: inv_core_step(dt)
 *     Core-->>App: IDLE / START / OUTPUT / SHUTDOWN
 *     App->>App: START・OUTPUT なら電圧を計算して指令する。SHUTDOWN ならゲートを遮断する
 * @endmermaid
 */
#ifndef INVERTER_CORE_H
#define INVERTER_CORE_H

#include <stdbool.h>

#include "control_vf.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief インバータ状態 */
typedef enum InvState {
    INV_STATE_STOP = 0, /**< 停止（ゲート遮断） */
    INV_STATE_RUN,      /**< 運転（加減速・定速・減速停止中） */
    INV_STATE_FAULT     /**< 異常停止（ゲート遮断、リセット待ち） */
} InvState;

/** @brief 1 周期の状態ごとの処理の結果（制御方式がこの周期に行うこと） */
typedef enum InvStep {
    INV_STEP_IDLE = 0, /**< 何もしない（STOP で運転指令がないか、FAULT） */
    INV_STEP_START, /**< この周期に RUN になった。前の運転の値を消してから、電圧を指令する */
    INV_STEP_OUTPUT,  /**< RUN を続ける。電圧を指令する */
    INV_STEP_SHUTDOWN /**< この周期に STOP になった。ゲートを遮断する */
} InvStep;

/** @brief 制御方式に共通の本体 */
typedef struct InverterCore {
    VfController ramp; /**< 周波数（速度）の目標のランプと、過電流の判定の設定値 */
    OcFilter oc_filter; /**< 過電流の連続 N 回判定器 */
    InvState state;     /**< 現在の状態 */
    bool run_cmd;       /**< 運転指令 */
} InverterCore;

/**
 * @brief 本体を初期化する（STOP 状態から開始）
 * @param core 本体
 * @param cfg  ランプと過電流の判定の設定値
 * @trace SPEC-CMD-001 SPEC-PROT-012
 */
void inv_core_init(InverterCore *core, const VfConfig *cfg);

/**
 * @brief 運転指令を与える（FAULT 中は無視）
 * @param core      本体
 * @param target_hz 目標周波数 [Hz]
 * @trace SPEC-CMD-002 SPEC-PROT-006
 */
void inv_core_start(InverterCore *core, float target_hz);

/**
 * @brief 停止指令を与える（減速して 0 Hz で STOP へ遷移）
 * @param core 本体
 * @trace SPEC-CMD-005 SPEC-VEC-014
 */
void inv_core_stop(InverterCore *core);

/**
 * @brief FAULT をリセットして STOP へ戻す（FAULT 以外では何もしない）
 * @param core 本体
 * @trace SPEC-PROT-008
 */
void inv_core_reset_fault(InverterCore *core);

/**
 * @brief 過電流（連続 N 回）とハードウェア遮断を判定する。N は VfConfig::oc_trip_count
 *
 * 全状態に優先するので、inv_core_step より先に呼ぶ。FAULT 中は判定を繰り返さず、false を返す。
 *
 * @param core        本体
 * @param overcurrent この周期の電流が過電流か
 * @param hw_tripped  前の計測の後に、ハードウェアがゲートを遮断したか
 * @return true: この周期に FAULT になった（呼び出し側がゲートを遮断する）
 * @trace SPEC-PROT-003 SPEC-PROT-004 SPEC-PROT-005 SPEC-PROT-007 SPEC-PROT-009 SPEC-PROT-011 SPEC-PROT-012
 */
bool inv_core_protect(InverterCore *core, bool overcurrent, bool hw_tripped);

/**
 * @brief 状態ごとの処理（STOP・RUN の遷移とランプ）を 1 回行う
 *
 * START と OUTPUT のとき、電圧を計算する周波数は vf_get_freq_hz(&core->ramp) で読む。
 *
 * @param core 本体
 * @param dt_s この関数を呼ぶ周期 [s]
 * @return この周期に制御方式が行うこと
 * @trace SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-004 SPEC-CMD-006 SPEC-PROT-007 SPEC-VEC-012 SPEC-VEC-014
 */
InvStep inv_core_step(InverterCore *core, float dt_s);

/**
 * @brief STOP かを返す（STOP のときだけ変えられる設定値の判定に使う）
 * @param core 本体
 * @return true: STOP
 * @trace SPEC-PARAM-003
 */
bool inv_core_is_stopped(const InverterCore *core);

/**
 * @brief 状態名を文字列で取得する（ログ/CSV 用）
 * @param state 状態
 * @return "STOP" / "RUN" / "FAULT" / "UNKNOWN"
 * @trace SPEC-CMD-008 SPEC-CMD-009
 */
const char *app_state_name(InvState state);

#ifdef __cplusplus
}
#endif

#endif /* INVERTER_CORE_H */
