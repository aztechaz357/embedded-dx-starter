/**
 * @file stm32_registers.h
 * @brief [Hardware 層] STM32G474 のレジスタの定義（ST 公式の CMSIS ヘッダ）への入口
 *
 * CMSIS のヘッダ（stm32g4xx.h）を読み込むのは、このファイルだけにする。
 * HAL 層はこのヘッダを通してレジスタを操作し、それより上の層と main は使わない（SPEC-ARCH-002）。
 */
#ifndef STM32_REGISTERS_H
#define STM32_REGISTERS_H

#include "stm32g4xx.h"

#endif /* STM32_REGISTERS_H */
