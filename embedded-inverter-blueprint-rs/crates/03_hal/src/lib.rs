//! # inv_hal — \[HAL 層\] インバータのハードウェア抽象化
//!
//! 上位層（[`inv_app`](../inv_app/index.html)）はこの trait だけに依存し、具体的なドライバ
//! （PC 用模擬モータ / 実機 PWM ドライバ等）は `app_main` で注入される（依存性逆転, DIP）。
//!
//! - `#![no_std]`・外部依存ゼロ（trait 定義のみ）
//! - C 言語版の `HalInverter`（関数ポインタ + `void *ctx`）に相当する。
//!   Rust 版ではジェネリクスによる **静的ディスパッチ** になり、`ctx` の型安全性もコンパイラが保証する。
//!
//! Trace: SPEC-ARCH-003（`no_std`）
#![cfg_attr(not(test), no_std)]

/// インバータのハードウェア抽象化インタフェース
///
/// Trace: SPEC-ARCH-001
pub trait HalInverter {
    /// 出力電圧指令を PWM に反映する（ゲートが遮断中なら再有効化する）
    ///
    /// * `voltage_v` — 出力電圧指令 \[V\]
    fn set_pwm_voltage(&mut self, voltage_v: f64);

    /// 出力電流を計測する（符号付き） \[A\]
    fn read_current_a(&self) -> f64;

    /// ゲートを遮断し、出力を即座に停止する
    fn gate_shutdown(&mut self);

    /// 前回の呼び出しの後に、ハードウェアがゲートを遮断したかを返し、その記録を消す
    ///
    /// 原因が続いている間は `true` を返し続ける。ハードウェアの遮断がないドライバは、常に `false` を返す。
    ///
    /// Trace: SPEC-PROT-009
    fn poll_hw_trip(&mut self) -> bool;
}
