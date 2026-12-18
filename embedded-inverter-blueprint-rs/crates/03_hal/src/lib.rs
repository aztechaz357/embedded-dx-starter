//! # inv_hal — \[HAL 層\] インバータのハードウェア抽象化
//!
//! Middleware 層の入出力（`inv_middleware::inverter_io`）はこの trait だけに依存し、HAL 層の具体的な実装
//! （PC 用の模擬インバータ `inv_hal_sim` / 実機 `inv_hal_stm32`）は main がつなぐ（依存性逆転, DIP）。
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
    /// 原因が続いている間は `true` を返し続ける。ハードウェアの遮断がない実装は、常に `false` を返す。
    ///
    /// Trace: SPEC-PROT-009
    fn poll_hw_trip(&mut self) -> bool;
}

/// ベクトル制御用のインバータのハードウェア抽象化インタフェース
///
/// 三相の電圧を相ごとに指令し、三相の電流と回転子の角度（位置センサ）を読む。
/// ゲートの遮断とハードウェア遮断の確認は [`HalInverter`] と同じ意味とする。
/// C 言語版の `HalVectorInverter` に相当し、値はベクトル制御の計算と同じ単精度（`f32`）で渡す。
///
/// Trace: SPEC-ARCH-001
pub trait HalVectorInverter {
    /// 三相の電圧指令を PWM に反映する（ゲートが遮断中なら再有効化する）
    ///
    /// * `vu_v`・`vv_v`・`vw_v` — U・V・W 相の電圧指令 \[V\]（中性点から見た相電圧）
    fn set_phase_voltages(&mut self, vu_v: f32, vv_v: f32, vw_v: f32);

    /// 三相の電流 \[A\] を `[U, V, W]` の順に計測する（モータに流れ込む向きを正とする）
    fn read_phase_currents(&self) -> [f32; 3];

    /// 回転子の機械角 \[rad\] を位置センサで計測する
    ///
    /// 0〜2π。U 相の巻線の向きと磁石の N 極の向きが一致したとき 0。
    fn read_rotor_angle_rad(&self) -> f32;

    /// ゲートを遮断し、出力を即座に停止する（[`HalInverter::gate_shutdown`] と同じ）
    fn gate_shutdown(&mut self);

    /// 前回の呼び出しの後に、ハードウェアがゲートを遮断したかを返し、その記録を消す（[`HalInverter::poll_hw_trip`] と同じ）
    fn poll_hw_trip(&mut self) -> bool;
}
