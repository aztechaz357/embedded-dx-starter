//! # inv_hal_nucleo_g474re — \[HAL 層\] NUCLEO-G474RE のボード
//!
//! クロック・ピン・UART・割り込みを初期化し、TIM1 と ADC1 を `inv_hal_stm32` につなぐ。
//! main（`firmware`）は、レジスタと CPU の周辺回路を、このクレートの関数だけで操作する（SPEC-ARCH-002）。
//!
//! 中身は feature `stm32g474` を付けたとき（STM32G474 向けのビルド）だけ入る。
#![no_std]

#[cfg(feature = "stm32g474")]
mod adc;
#[cfg(feature = "stm32g474")]
mod board;
#[cfg(feature = "stm32g474")]
mod tim1;
#[cfg(feature = "stm32g474")]
pub mod uart;

#[cfg(feature = "stm32g474")]
pub use board::{
    cycle_count, delay_us, halt, take, wait_for_interrupt, Board, Interrupts, Inverter,
    InverterParts, Led, CLOCK_HZ,
};
/// 割り込みの処理を定義する属性（`#[interrupt]`）と、割り込みの名前
#[cfg(feature = "stm32g474")]
pub use inv_hardware_stm32::mcu::stm32::interrupt;
#[cfg(feature = "stm32g474")]
pub use tim1::{clear_update as clear_pwm_update, CARRIER_HZ};
