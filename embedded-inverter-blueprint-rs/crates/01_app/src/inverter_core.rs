//! 制御方式に共通の本体（状態遷移・保護・運転指令）
//!
//! V/f 制御（[`InverterApp`](crate::InverterApp)）とベクトル制御（[`VectorApp`](crate::vector::VectorApp)）は、
//! 状態（`Stop` / `Run` / `Fault`）・運転指令・過電流の連続の数・ランプをこの本体に持たせる。
//! 制御方式ごとの処理は、計測と、電圧の計算と、入出力の呼び出しだけになる。
//!
//! 本体は入出力を呼ばない。ゲートを遮断する必要があることは、[`InverterCore::protect`] の戻り値と
//! [`RunStep::Shutdown`] で伝える。
//!
//! ```mermaid
//! sequenceDiagram
//!     participant App as 制御方式の tick
//!     participant Core as InverterCore
//!     App->>App: 計測し、過電流かを判定する
//!     App->>Core: protect(過電流か, ハードウェア遮断か)
//!     Core-->>App: true なら、この周期に Fault になった → ゲートを遮断する
//!     App->>Core: step(dt_s)
//!     Core-->>App: Idle / Start(Hz) / Output(Hz) / Shutdown
//!     App->>App: Start・Output なら電圧を計算して指令する。Shutdown ならゲートを遮断する
//! ```

use inv_middleware::{ControlVf, OcFilter};

use crate::InverterState;

/// 周波数（ベクトル制御では速度）の目標のランプ
///
/// V/f 制御は倍精度、ベクトル制御は C 言語版と結果を一致させるため単精度で計算するので、値の型を選べるようにする。
pub trait Ramp {
    /// 周波数と時間の型（`f64` か `f32`）。既定値は 0
    type Value: Copy + PartialOrd + Default;

    /// 最終の目標 \[Hz\] を設定する
    fn set_target(&mut self, target_hz: Self::Value);

    /// 1 周期分だけ目標に近づけ、今の値 \[Hz\] を返す
    fn step(&mut self, dt_s: Self::Value) -> Self::Value;

    /// 今の値と目標を 0 Hz にする
    fn reset(&mut self);
}

impl Ramp for ControlVf {
    type Value = f64;

    fn set_target(&mut self, target_hz: f64) {
        Self::set_target(self, target_hz);
    }

    fn step(&mut self, dt_s: f64) -> f64 {
        self.ramp_step(dt_s)
    }

    fn reset(&mut self) {
        Self::reset(self);
    }
}

/// 1 周期の状態ごとの処理の結果（制御方式がこの周期に行うこと）
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RunStep<V> {
    /// 何もしない（`Stop` で運転指令がないか、`Fault`）
    Idle,
    /// この周期に `Run` になった。前の運転の値を消してから、この周波数 \[Hz\] の電圧を指令する
    Start(V),
    /// `Run` を続ける。この周波数 \[Hz\] の電圧を指令する
    Output(V),
    /// この周期に `Stop` になった。ゲートを遮断する
    Shutdown,
}

/// 制御方式に共通の本体
#[derive(Debug)]
pub struct InverterCore<R: Ramp> {
    /// 周波数（速度）の目標のランプ
    pub ramp: R,
    /// 過電流の連続 N 回判定器
    pub oc_filter: OcFilter,
    /// 現在の状態
    state: InverterState,
    /// 運転指令中か（`start` で true、`stop` で false）
    run_cmd: bool,
}

impl<R: Ramp> InverterCore<R> {
    /// `Stop` 状態で生成する
    ///
    /// Trace: SPEC-CMD-001, SPEC-PROT-012
    pub const fn new(ramp: R) -> Self {
        Self {
            ramp,
            oc_filter: OcFilter::new(),
            state: InverterState::Stop,
            run_cmd: false,
        }
    }

    /// 運転指令を与える（`Fault` 中は無視）
    ///
    /// Trace: SPEC-CMD-002, SPEC-PROT-006
    pub fn start(&mut self, target_hz: R::Value) {
        if self.state == InverterState::Fault {
            return;
        }
        self.run_cmd = true;
        self.ramp.set_target(target_hz);
    }

    /// 停止指令を与える（減速して 0 Hz で `Stop` へ遷移）
    ///
    /// Trace: SPEC-CMD-005, SPEC-VEC-014
    pub fn stop(&mut self) {
        self.run_cmd = false;
        self.ramp.set_target(R::Value::default());
    }

    /// `Fault` をリセットして `Stop` へ戻す（`Fault` 以外では何もしない）
    ///
    /// Trace: SPEC-PROT-008
    pub fn reset_fault(&mut self) {
        if self.state != InverterState::Fault {
            return;
        }
        self.ramp.reset();
        self.run_cmd = false;
        self.state = InverterState::Stop;
    }

    /// 過電流（連続 N 回）とハードウェア遮断を判定する。`true` なら、この周期に `Fault` になったので、ゲートを遮断する
    ///
    /// 全状態に優先するので、[`step`](Self::step) より先に呼ぶ。`Fault` 中は判定を繰り返さず、`false` を返す。
    ///
    /// Trace: SPEC-PROT-003, SPEC-PROT-004, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-009, SPEC-PROT-011, SPEC-PROT-012
    #[must_use]
    pub fn protect(&mut self, overcurrent: bool, hw_tripped: bool) -> bool {
        if self.state == InverterState::Fault {
            return false;
        }
        // 過電流が OC_TRIP_COUNT 周期続いたときだけトリップし、ノイズでの誤トリップを防ぐ
        let oc_tripped = self.oc_filter.update(overcurrent);
        if !(hw_tripped || oc_tripped) {
            return false;
        }
        self.state = InverterState::Fault;
        self.run_cmd = false;
        self.ramp.reset();
        self.oc_filter.reset();
        true
    }

    /// 状態ごとの処理（`Stop`・`Run` の遷移とランプ）を 1 回行い、この周期に行うことを返す
    ///
    /// Trace: SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-CMD-006, SPEC-PROT-007, SPEC-VEC-012, SPEC-VEC-014
    #[must_use]
    pub fn step(&mut self, dt_s: R::Value) -> RunStep<R::Value> {
        match self.state {
            InverterState::Stop if self.run_cmd => {
                self.state = InverterState::Run;
                RunStep::Start(self.ramp.step(dt_s))
            }
            InverterState::Run => {
                let freq_hz = self.ramp.step(dt_s);
                if !self.run_cmd && freq_hz <= R::Value::default() {
                    self.state = InverterState::Stop;
                    RunStep::Shutdown
                } else {
                    RunStep::Output(freq_hz)
                }
            }
            // Fault ではゲート遮断を維持し、reset_fault() を待つ
            InverterState::Stop | InverterState::Fault => RunStep::Idle,
        }
    }

    /// 現在の状態
    ///
    /// Trace: SPEC-CMD-007
    pub const fn state(&self) -> InverterState {
        self.state
    }

    /// `Stop` か（`Stop` のときだけ変えられる設定値の判定に使う）
    ///
    /// Trace: SPEC-PARAM-003
    pub fn is_stopped(&self) -> bool {
        self.state == InverterState::Stop
    }

    /// 運転指令中か
    ///
    /// Trace: SPEC-PARAM-006
    pub const fn run_cmd(&self) -> bool {
        self.run_cmd
    }
}

#[cfg(test)]
mod tests {
    //! 制御方式に共通の本体のコンポーネントテスト（UT-CORE-01〜05。C 言語版の `test_inverter_core.cpp` と同じケース）
    //!
    //! - テスト構成: 入出力も制御方式もつながず、`InverterCore` だけを動かす
    //! - 共通の前提: 加減速レート 50 Hz/s、周期 `DT` = 0.01 s（1 周期のランプ幅 = 0.5 Hz）、
    //!   過電流でトリップする連続の周期数 = `OC_TRIP_COUNT` = 3、開始時は `Stop`

    use super::*;
    use inv_middleware::ControlConfig;

    /// テストの制御周期 \[s\]
    const DT: f64 = 0.01;

    /// テスト対象を作る
    fn core() -> InverterCore<ControlVf> {
        InverterCore::new(ControlVf::new(ControlConfig {
            v_per_hz: 4.0,
            max_voltage_v: 200.0,
            accel_rate_hz_s: 50.0,
            oc_threshold_a: 15.0,
        }))
    }

    /// UT-CORE-01 運転の始まり・継続・停止で、制御方式が行うことを 1 周期ごとに返す
    ///
    /// - **目的**: 制御方式が、戻り値だけで電圧の指令とゲートの遮断を決められることを確認する。
    /// - **技法**: 状態遷移テスト（Stop → Run → Stop）
    /// - **手順**:
    ///   1. 指令なしで 1 周期進める
    ///   2. 運転指令 1 Hz を与え、2 周期進める
    ///   3. 停止指令を与え、3 周期進める
    /// - **期待値**:
    ///   - 手順 1: `Idle`
    ///   - 手順 2: `Start(0.5)`、`Output(1.0)`
    ///   - 手順 3: `Output(0.5)`、`Shutdown`（状態は `Stop`）、`Idle`
    /// - **Verifies**: SPEC-CMD-002, SPEC-CMD-003, SPEC-CMD-004, SPEC-CMD-005, SPEC-CMD-006
    #[test]
    fn step_tells_what_to_do_each_cycle() {
        let mut c = core();
        assert_eq!(c.step(DT), RunStep::Idle);
        c.start(1.0);
        assert!(c.run_cmd());
        assert_eq!(c.step(DT), RunStep::Start(0.5));
        assert_eq!(c.state(), InverterState::Run);
        assert_eq!(c.step(DT), RunStep::Output(1.0));
        c.stop();
        assert_eq!(c.step(DT), RunStep::Output(0.5));
        assert_eq!(c.step(DT), RunStep::Shutdown);
        assert!(c.is_stopped());
        assert_eq!(c.step(DT), RunStep::Idle);
    }

    /// UT-CORE-02 運転指令があれば、目標が 0 Hz でも停止しない
    ///
    /// - **目的**: 停止の条件が「運転指令がなく、かつ 0 Hz 以下」の両方であることを確認する。
    /// - **技法**: デシジョンテーブル（運転指令あり・0 Hz）
    /// - **手順**:
    ///   1. 運転指令 0 Hz を与え、2 周期進める
    /// - **期待値**:
    ///   - `Start(0.0)`、`Output(0.0)`。状態は `Run` のまま
    /// - **Verifies**: SPEC-CMD-006
    #[test]
    fn zero_target_with_command_keeps_running() {
        let mut c = core();
        c.start(0.0);
        assert_eq!(c.step(DT), RunStep::Start(0.0));
        assert_eq!(c.step(DT), RunStep::Output(0.0));
        assert_eq!(c.state(), InverterState::Run);
    }

    /// UT-CORE-03 過電流が N 回続いた周期に 1 回だけ、遮断を求める
    ///
    /// - **目的**: 制御方式によらず、同じ条件で保護が働くことを確認する。
    /// - **技法**: 境界値分析（連続 N − 1 回と N 回）・状態遷移テスト（Run → Fault → Fault）
    /// - **前提**: 運転指令 50 Hz で 2 周期運転（1.0 Hz）
    /// - **手順**:
    ///   1. 過電流で 2 回、正常で 1 回、過電流で 2 回判定する
    ///   2. もう 1 回、過電流で判定する
    ///   3. `Fault` のまま、過電流とハードウェア遮断で判定し、1 周期進める
    /// - **期待値**:
    ///   - 手順 1: すべて `false`
    ///   - 手順 2: `true`。状態は `Fault`、運転指令なし、周波数と目標は 0 Hz、過電流の連続の数は 0
    ///   - 手順 3: `false`、`Idle`
    /// - **Verifies**: SPEC-PROT-003, SPEC-PROT-005, SPEC-PROT-007, SPEC-PROT-011, SPEC-PROT-012
    #[test]
    #[allow(clippy::float_cmp)]
    fn protect_trips_once_after_n_consecutive() {
        let mut c = core();
        c.start(50.0);
        let _ = c.step(DT);
        let _ = c.step(DT);
        for overcurrent in [true, true, false, true, true] {
            assert!(!c.protect(overcurrent, false));
        }
        assert!(c.protect(true, false));
        assert_eq!(c.state(), InverterState::Fault);
        assert!(!c.run_cmd());
        assert_eq!(c.ramp.freq_hz(), 0.0);
        assert_eq!(c.ramp.target_hz(), 0.0);
        assert_eq!(c.oc_filter.count(), 0);
        assert!(!c.protect(true, true));
        assert_eq!(c.step(DT), RunStep::Idle);
    }

    /// UT-CORE-04 ハードウェア遮断は、`Stop` でも 1 回で `Fault` にする
    ///
    /// - **目的**: ハードウェアの遮断は連続の数を待たないことを確認する。
    /// - **技法**: 状態遷移テスト（Stop → Fault）
    /// - **手順**:
    ///   1. `Stop` で、過電流なし・ハードウェア遮断ありで判定する
    /// - **期待値**:
    ///   - `true`。状態は `Fault`
    /// - **Verifies**: SPEC-PROT-009
    #[test]
    fn hardware_trip_faults_immediately() {
        let mut c = core();
        assert!(c.protect(false, true));
        assert_eq!(c.state(), InverterState::Fault);
    }

    /// UT-CORE-05 `Fault` 中は運転指令を無視し、リセットで `Stop` に戻る
    ///
    /// - **目的**: 異常の後に、リセットなしで運転を再開しないことを確認する。
    /// - **技法**: 状態遷移テスト（無効遷移と Fault → Stop）
    /// - **手順**:
    ///   1. 運転中（50 Hz、1 周期）に異常リセットする
    ///   2. ハードウェア遮断で `Fault` にし、運転指令を与える
    ///   3. 異常リセットし、1 周期進める
    /// - **期待値**:
    ///   - 手順 1: `Run` のまま、運転指令も残る
    ///   - 手順 2: `Fault` のまま、運転指令なし
    ///   - 手順 3: `Stop`、`Idle`
    /// - **Verifies**: SPEC-PROT-006, SPEC-PROT-008
    #[test]
    fn fault_ignores_start_until_reset() {
        let mut c = core();
        c.start(50.0);
        let _ = c.step(DT);
        c.reset_fault();
        assert_eq!(c.state(), InverterState::Run);
        assert!(c.run_cmd());
        assert!(c.protect(false, true));
        c.start(50.0);
        assert_eq!(c.state(), InverterState::Fault);
        assert!(!c.run_cmd());
        c.reset_fault();
        assert!(c.is_stopped());
        assert_eq!(c.step(DT), RunStep::Idle);
    }
}
