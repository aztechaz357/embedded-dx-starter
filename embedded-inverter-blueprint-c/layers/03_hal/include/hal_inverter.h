/**
 * @file hal_inverter.h
 * @brief [HAL 層] インバータ・ハードウェア抽象化インタフェース（ヘッダのみ）
 *
 * Middleware 層の入出力（inverter_io）はこのインタフェースだけに依存し、HAL 層の具体的な実装
 * （PC 用の模擬インバータ / 実機の PWM など）は main がつなぐ（DIP）。
 *
 * - 標準ライブラリ非依存（`stdbool.h` のみ使用可）
 * - C++ (GoogleTest) から読み込めるよう `extern "C"` ガード付き
 */
#ifndef HAL_INVERTER_H
#define HAL_INVERTER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief インバータ HAL（関数ポインタテーブル + コンテキスト）
 *
 * 各関数の第1引数には必ず @ref HalInverter::ctx が渡される。
 * @trace SPEC-ARCH-001
 */
typedef struct HalInverter {
    /**
     * @brief 出力電圧指令を PWM に反映する（ゲートが遮断中なら再有効化する）
     * @param ctx       HAL の実装に固有のコンテキスト
     * @param voltage_v 出力電圧指令 [V]
     * @param freq_hz   出力周波数指令 [Hz]
     */
    void (*set_pwm_voltage)(void *ctx, float voltage_v, float freq_hz);

    /**
     * @brief 出力電流を計測する
     * @param ctx HAL の実装に固有のコンテキスト
     * @return 出力電流 [A]（符号付き）
     */
    float (*read_current_a)(void *ctx);

    /**
     * @brief ゲートを遮断し、出力を即座に停止する
     * @param ctx HAL の実装に固有のコンテキスト
     */
    void (*gate_shutdown)(void *ctx);

    /**
     * @brief ハードウェアが（ソフトウェアを介さずに）ゲートを遮断したか確かめ、記録を消す
     *
     * 遮断の原因が続いている間は、記録は消えず、何度呼んでも true を返す。
     * ハードウェアの遮断がない実装は、常に false を返す。
     *
     * @param ctx HAL の実装に固有のコンテキスト
     * @return 前に呼んでから遮断が働いていれば true
     */
    bool (*poll_hw_trip)(void *ctx);

    /** @brief HAL の実装に固有のコンテキスト（各関数に渡される） */
    void *ctx;
} HalInverter;

/**
 * @brief ベクトル制御用のインバータ HAL（関数ポインタテーブル + コンテキスト）
 *
 * 三相の電圧を相ごとに指令し、三相の電流と回転子の角度（位置センサ）を読む。
 * ゲートの遮断とハードウェア遮断の確認は HalInverter と同じ意味とする。
 * 各関数の第1引数には必ず @ref HalVectorInverter::ctx が渡される。
 * @trace SPEC-ARCH-001
 */
typedef struct HalVectorInverter {
    /**
     * @brief 三相の電圧指令を PWM に反映する（ゲートが遮断中なら再有効化する）
     * @param ctx  HAL の実装に固有のコンテキスト
     * @param vu_v U 相の電圧指令 [V]（中性点から見た相電圧）
     * @param vv_v V 相の電圧指令 [V]
     * @param vw_v W 相の電圧指令 [V]
     */
    void (*set_phase_voltages)(void *ctx, float vu_v, float vv_v, float vw_v);

    /**
     * @brief 三相の電流を計測する（モータに流れ込む向きを正とする）
     * @param ctx       HAL の実装に固有のコンテキスト
     * @param[out] iu_a U 相の電流 [A]
     * @param[out] iv_a V 相の電流 [A]
     * @param[out] iw_a W 相の電流 [A]
     */
    void (*read_phase_currents)(void *ctx, float *iu_a, float *iv_a, float *iw_a);

    /**
     * @brief 回転子の機械角を位置センサで計測する
     * @param ctx HAL の実装に固有のコンテキスト
     * @return 機械角 [rad]（0〜2π。U 相の巻線の向きと磁石の N 極の向きが一致したとき 0）
     */
    float (*read_rotor_angle_rad)(void *ctx);

    /**
     * @brief ゲートを遮断し、出力を即座に停止する（HalInverter::gate_shutdown と同じ）
     * @param ctx HAL の実装に固有のコンテキスト
     */
    void (*gate_shutdown)(void *ctx);

    /**
     * @brief ハードウェアがゲートを遮断したか確かめ、記録を消す（HalInverter::poll_hw_trip と同じ）
     * @param ctx HAL の実装に固有のコンテキスト
     * @return 前に呼んでから遮断が働いていれば true
     */
    bool (*poll_hw_trip)(void *ctx);

    /** @brief HAL の実装に固有のコンテキスト（各関数に渡される） */
    void *ctx;
} HalVectorInverter;

#ifdef __cplusplus
}
#endif

#endif /* HAL_INVERTER_H */
