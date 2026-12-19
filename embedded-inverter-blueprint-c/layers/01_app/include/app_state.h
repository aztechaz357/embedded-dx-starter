/**
 * @file app_state.h
 * @brief [Application 層] インバータ状態遷移・制御ループ統括
 *
 * Application 層は Middleware 層（control_vf・inverter_io）と Library だけに依存する。
 * HAL 層と Hardware 層は参照できない（CMake で機械的に禁止。SPEC-ARCH-002）。
 *
 * ### 状態遷移図
 * @mermaid
 * stateDiagram-v2
 *     [*] --> STOP : app_init()
 *     STOP --> RUN : app_start() 運転指令
 *     RUN --> RUN : ランプ加減速 / V/f 出力
 *     RUN --> STOP : 停止指令後 周波数 0 Hz 到達 / gate_shutdown()
 *     STOP --> FAULT : 過電流が oc_trip_count 周期連続 またはハードウェア遮断 / gate_shutdown()
 *     RUN --> FAULT : 過電流が oc_trip_count 周期連続 またはハードウェア遮断（最優先）/ gate_shutdown()
 *     FAULT --> STOP : app_reset_fault()
 * @endmermaid
 */
#ifndef APP_STATE_H
#define APP_STATE_H

#include <stdbool.h>

#include "control_vf.h"
#include "inverter_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief インバータ状態 */
typedef enum InvState {
    INV_STATE_STOP = 0, /**< 停止（ゲート遮断） */
    INV_STATE_RUN,      /**< 運転（加減速・定速・減速停止中） */
    INV_STATE_FAULT     /**< 異常停止（ゲート遮断、リセット待ち） */
} InvState;

/** @brief アプリケーションコンテキスト */
typedef struct AppContext {
    InverterIo io;      /**< 計測・電圧指令・遮断（Middleware 層） */
    VfController vf;    /**< V/f 制御器 */
    OcFilter oc_filter; /**< 過電流の連続 N 回判定器 */
    InvState state;     /**< 現在の状態 */
    bool run_cmd;       /**< 運転指令 */
    float current_a;    /**< 直近の計測電流 [A] */
    float voltage_v;    /**< 直近の出力電圧指令 [V] */
} AppContext;

/**
 * @brief アプリケーションを初期化する（STOP 状態から開始）
 * @param app アプリケーションコンテキスト
 * @param io  注入する入出力（HAL をつないだもの。コピーされる）
 * @param cfg V/f 制御パラメータ
 * @trace SPEC-CMD-001 SPEC-PROT-012
 */
void app_init(AppContext *app, const InverterIo *io, const VfConfig *cfg);

/**
 * @brief 運転指令を与える（FAULT 中は無視）
 * @param app       アプリケーションコンテキスト
 * @param target_hz 目標周波数 [Hz]
 * @trace SPEC-CMD-002 SPEC-PROT-006
 */
void app_start(AppContext *app, float target_hz);

/**
 * @brief 停止指令を与える（減速して 0 Hz で STOP へ遷移）
 * @param app アプリケーションコンテキスト
 * @trace SPEC-CMD-005
 */
void app_stop(AppContext *app);

/**
 * @brief FAULT をリセットして STOP へ戻す（FAULT 以外では何もしない）
 * @param app アプリケーションコンテキスト
 * @trace SPEC-PROT-008
 */
void app_reset_fault(AppContext *app);

/**
 * @brief 制御パラメータを 1 つ変える。受け付けないときは、何も変えない
 *
 * 次の制御周期から使う。状態・運転指令・過電流の判定が続いた回数は変えない。
 * 別々のタスクや割り込みから使うときは、app_protect・app_control と排他する。
 *
 * @param app   アプリケーションコンテキスト
 * @param id    制御パラメータ
 * @param value 新しい値
 * @return 受け付けたら PARAM_OK、だめなら理由
 * @trace SPEC-PARAM-001 SPEC-PARAM-002 SPEC-PARAM-003
 */
ParamResult app_set_param(AppContext *app, VfParam id, float value);

/**
 * @brief 制御パラメータの今の値を返す
 * @param app アプリケーションコンテキスト
 * @param id  制御パラメータ
 * @return 今の値（知らない番号なら 0）
 * @trace SPEC-PARAM-001
 */
float app_get_param(const AppContext *app, VfParam id);

/**
 * @brief 制御パラメータを変えてよい範囲と条件を返す
 * @param app アプリケーションコンテキスト
 * @param id  制御パラメータ
 * @return 範囲と条件
 * @trace SPEC-PARAM-002 SPEC-PARAM-003
 */
ParamRange app_get_param_range(const AppContext *app, VfParam id);

/**
 * @brief 電流を計測し、過電流（連続 N 回）とハードウェア遮断を判定する。異常なら FAULT にしてゲートを遮断する
 *
 * N は VfConfig::oc_trip_count。電圧は指令しない。app_control より短い間隔で呼んでよい。
 * 別々のタスクから呼ぶときは、app_protect と app_control のそれぞれ全体を排他する。app_control の途中で
 * app_protect が割り込むと、遮断したゲートを app_control の続きが有効に戻してしまうため。
 *
 * @param app アプリケーションコンテキスト
 * @trace SPEC-PROT-001 SPEC-PROT-003 SPEC-PROT-005 SPEC-PROT-009 SPEC-PROT-011 SPEC-PROT-012
 */
void app_protect(AppContext *app);

/**
 * @brief 状態ごとの処理（STOP・RUN の遷移 → ランプ → 電圧の指令）を 1 回行う。FAULT の間は何もしない
 * @param app  アプリケーションコンテキスト
 * @param dt_s app_control を呼ぶ周期 [s]
 * @trace SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-004 SPEC-PROT-007
 */
void app_control(AppContext *app, float dt_s);

/**
 * @brief 制御周期ごとの処理（app_protect と app_control を順に呼ぶ。電流計測 → 過電流（連続 N 回）とハードウェア遮断の判定 → 状態別処理）
 * @param app  アプリケーションコンテキスト
 * @param dt_s 制御周期 [s]
 *
 * ### シーケンス図
 * @mermaid
 * sequenceDiagram
 *     participant Main as main (10ms周期)
 *     participant App as Application 層 app_tick
 *     participant VF as Middleware 層 control_vf
 *     participant IO as Middleware 層 inverter_io
 *     participant HAL as HAL (main が選んだ実装)
 *     Main->>App: app_tick(dt)
 *     App->>IO: inverter_io_measure()
 *     IO->>HAL: read_current_a() / poll_hw_trip()
 *     IO-->>App: current_a, hw_tripped
 *     App->>VF: vf_is_overcurrent(current_a)
 *     App->>VF: oc_filter_update(過電流か)
 *     VF-->>App: oc_tripped（oc_trip_count 周期連続で true）
 *     alt oc_tripped またはハードウェア遮断 (最優先)
 *         App->>VF: oc_filter_reset()
 *         App->>IO: inverter_io_shutdown() → HAL gate_shutdown()
 *         Note over App: state = FAULT
 *     else RUN 状態
 *         App->>VF: vf_ramp_step(dt)
 *         VF-->>App: freq_hz
 *         alt 停止指令かつ 0 Hz 到達
 *             App->>IO: inverter_io_shutdown() → HAL gate_shutdown()
 *             Note over App: state = STOP
 *         else 運転継続
 *             App->>VF: vf_calc_voltage(freq_hz)
 *             VF-->>App: voltage_v
 *             App->>IO: inverter_io_output(voltage_v, freq_hz) → HAL set_pwm_voltage()
 *         end
 *     end
 * @endmermaid
 * @trace SPEC-CMD-002 SPEC-CMD-003 SPEC-CMD-004 SPEC-PROT-001 SPEC-PROT-003 SPEC-PROT-004 SPEC-PROT-005 SPEC-PROT-007 SPEC-PROT-009 SPEC-PROT-011 SPEC-PROT-012
 */
void app_tick(AppContext *app, float dt_s);

/**
 * @brief 現在の状態を取得する @param app コンテキスト @return 状態
 * @trace SPEC-CMD-007
 */
InvState app_get_state(const AppContext *app);

/**
 * @brief 出力周波数を取得する @param app コンテキスト @return 周波数 [Hz]
 * @trace SPEC-CMD-007
 */
float app_get_freq_hz(const AppContext *app);

/**
 * @brief 出力電圧指令を取得する @param app コンテキスト @return 電圧 [V]
 * @trace SPEC-CMD-007
 */
float app_get_voltage_v(const AppContext *app);

/**
 * @brief 直近の計測電流を取得する @param app コンテキスト @return 電流 [A]
 * @trace SPEC-CMD-007
 */
float app_get_current_a(const AppContext *app);

/**
 * @brief 目標周波数を取得する @param app コンテキスト @return 目標周波数 [Hz]
 * @trace SPEC-PARAM-006
 */
float app_get_target_hz(const AppContext *app);

/**
 * @brief 運転指令があるかを取得する @param app コンテキスト @return true: 運転指令がある
 * @trace SPEC-PARAM-006
 */
bool app_get_run_cmd(const AppContext *app);

/**
 * @brief 過電流の判定が続いた回数を取得する @param app コンテキスト @return 回数
 * @trace SPEC-PARAM-006
 */
unsigned int app_get_oc_count(const AppContext *app);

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

#endif /* APP_STATE_H */
