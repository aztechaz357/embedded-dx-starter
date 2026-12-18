//! # inv_hardware_stm32 — \[Hardware 層\] STM32G474 のレジスタへの入口
//!
//! - `mcu`: `stm32g4xx-hal`（レジスタの定義と、クロック・ピンの設定）
//! - `cortex_m`: CPU の周辺回路（割り込みコントローラ・SysTick・サイクルカウンタ）
//!
//! この 2 つのクレートに依存するのは、このクレートだけにする。HAL 層はここを通してレジスタを操作し、
//! それより上の層と main は使わない（SPEC-ARCH-002）。C 言語版の `stm32_registers.h` に当たる。
#![no_std]

#[cfg(feature = "stm32g474")]
pub use cortex_m;
#[cfg(feature = "stm32g474")]
pub use stm32g4xx_hal as mcu;
