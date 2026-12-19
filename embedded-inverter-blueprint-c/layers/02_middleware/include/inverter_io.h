/**
 * @file inverter_io.h
 * @brief [Middleware 層] インバータの入出力（計測・電圧指令・遮断）
 *
 * Application 層の代わりに HAL（hal_inverter.h）を呼ぶ、Middleware 層でただ 1 つの部品。
 * Application 層はこのヘッダだけを使い、HAL を直接参照しない（SPEC-ARCH-002）。
 *
 * HAL の構造体は前方宣言だけにする。hal_inverter.h を読み込まないので、Application 層から HAL の関数を
 * 呼ぶとコンパイルエラーになる。
 *
 * コンポーネントテストは tests/component/test_inverter_io.cpp を参照。
 */
#ifndef INVERTER_IO_H
#define INVERTER_IO_H

#include <stdbool.h>

#include "control_vec.h"

#ifdef __cplusplus
extern "C" {
#endif

struct HalInverter;
struct HalVectorInverter;

/** @brief V/f 制御の入出力（コピーしてよい。HAL の寿命は main が管理する） */
typedef struct InverterIo {
    const struct HalInverter *hal; /**< 使う HAL */
} InverterIo;

/** @brief V/f 制御の 1 制御周期分の計測値 */
typedef struct InverterInput {
    float current_a; /**< 出力電流 [A]（符号付き） */
    bool hw_tripped; /**< 前の計測の後に、ハードウェアがゲートを遮断したか */
} InverterInput;

/** @brief ベクトル制御の入出力（コピーしてよい。HAL の寿命は main が管理する） */
typedef struct VecInverterIo {
    const struct HalVectorInverter *hal; /**< 使う HAL */
} VecInverterIo;

/** @brief ベクトル制御の 1 制御周期分の計測値 */
typedef struct VecInverterInput {
    VecAbc current_a;     /**< 三相の電流 [A] */
    float mech_angle_rad; /**< 回転子の機械角 [rad]（0〜2π） */
    bool hw_tripped; /**< 前の計測の後に、ハードウェアがゲートを遮断したか */
} VecInverterInput;

/**
 * @brief V/f 制御の入出力に HAL をつなぐ（HAL の関数は呼ばない）
 * @param io  入出力
 * @param hal 使う HAL（呼び出し側が寿命を管理する）
 * @trace SPEC-ARCH-001
 */
void inverter_io_init(InverterIo *io, const struct HalInverter *hal);

/**
 * @brief 電流とハードウェア遮断を計測する（制御周期ごとに 1 回呼ぶ。遮断の記録は読むと消える）
 * @param io 入出力
 * @return 計測値
 * @trace SPEC-ARCH-001 SPEC-PROT-009
 */
InverterInput inverter_io_measure(const InverterIo *io);

/**
 * @brief 電圧と周波数を指令する（ゲートが遮断中なら再有効化する）
 * @param io        入出力
 * @param voltage_v 出力電圧指令 [V]
 * @param freq_hz   出力周波数指令 [Hz]
 * @trace SPEC-ARCH-001 SPEC-VF-004
 */
void inverter_io_output(const InverterIo *io, float voltage_v, float freq_hz);

/**
 * @brief ゲートを遮断し、出力を即座に停止する
 * @param io 入出力
 * @trace SPEC-ARCH-001 SPEC-PROT-003
 */
void inverter_io_shutdown(const InverterIo *io);

/**
 * @brief ベクトル制御の入出力に HAL をつなぐ（HAL の関数は呼ばない）
 * @param io  入出力
 * @param hal 使う HAL（呼び出し側が寿命を管理する）
 * @trace SPEC-ARCH-001
 */
void vec_inverter_io_init(VecInverterIo *io, const struct HalVectorInverter *hal);

/**
 * @brief 三相の電流・機械角・ハードウェア遮断を計測する（制御周期ごとに 1 回呼ぶ）
 * @param io 入出力
 * @return 計測値
 * @trace SPEC-ARCH-001 SPEC-VEC-010 SPEC-PROT-009
 */
VecInverterInput vec_inverter_io_measure(const VecInverterIo *io);

/**
 * @brief 三相の電圧を指令する（ゲートが遮断中なら再有効化する）
 * @param io        入出力
 * @param voltage_v 三相の電圧指令 [V]（中性点から見た相電圧）
 * @trace SPEC-ARCH-001 SPEC-VEC-010
 */
void vec_inverter_io_output(const VecInverterIo *io, const VecAbc *voltage_v);

/**
 * @brief ゲートを遮断し、出力を即座に停止する
 * @param io 入出力
 * @trace SPEC-ARCH-001 SPEC-PROT-003
 */
void vec_inverter_io_shutdown(const VecInverterIo *io);

#ifdef __cplusplus
}
#endif

#endif /* INVERTER_IO_H */
